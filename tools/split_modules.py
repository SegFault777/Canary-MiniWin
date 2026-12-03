#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""split_modules.py -- turns "implementation-heavy .h files included in one big translation unit" into real modules (1.1-alpha-15).

Until alpha-14 src/init/main.c included every header in a fixed order and the whole kernel was ONE translation unit: every function and
variable was `static` in a header. This tool takes a BATCH of such headers and splits each one into

    X.h   only what other code needs to SEE: types, macros, small `static inline` helpers, and an `extern` declaration for every function and
          variable of the module that is used from somewhere else (nothing is exported that nobody else uses)
    X.c   the definitions, with `static` kept on whatever is private to the module; compiled on its own (build.sh compiles src/**/*.c)

It uses libclang (pip install libclang) to parse the real translation unit, so it knows exactly which declarations exist, where they start and end,
and who uses them. Headers of a batch must be split in dependency order: a header may only be split once everything it uses is split (or is part of
the same batch) -- `--order` prints that order. Headers that are not in the batch keep working: main.c still includes them.

    tools/split_modules.py --order                       the bottom-up order of the headers (and the two cycles)
    tools/split_modules.py A.h B.h ...                   dry run: what would move, what would be exported
    tools/split_modules.py --apply A.h B.h ...           write A.c, B.c, and the new A.h, B.h
Options: --inline-lines N  a `static inline` function of at most N lines stays in the header (default 10).
"""
import argparse, bisect, collections, json, os, re, sys

import clang.cindex as ci

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)
ARGS = ['-m32', '-ffreestanding', '-fno-stack-protector', '-fno-pic', '-fno-builtin', '-std=gnu11', '-Isrc', '-Igenerated/include', '-Iinclude', '-I.',
        '-Wno-everything']
MAIN = 'src/init/main.c'


def rel(f):
    return os.path.relpath(os.path.abspath(f.name), ROOT) if f else None


def inproj(r):
    return bool(r) and (r.startswith('src/') or r.startswith('generated/') or r.startswith('include/') or r.startswith('sdk/include/'))


BASIC = {'u8', 'u16', 'u32', 'i32'}
TYPES_H = 'include/kernel/types.h'


def inc_path(f):                       # how a file is named in an #include
    if f.startswith('src/ui/themes/'):     # the theme is picked by -DMW_THEME_FILE inside ui/theme.h: never name the one the parse happened to resolve (classic)
        return 'ui/theme.h'
    for pre in ('src/', 'generated/include/', 'include/'):
        if f.startswith(pre):
            return f[len(pre):]
    return f


def parse():
    idx = ci.Index.create()
    tu = idx.parse(MAIN, args=ARGS, options=ci.TranslationUnit.PARSE_DETAILED_PROCESSING_RECORD)
    errs = [d for d in tu.diagnostics if d.severity >= 3]
    if errs:
        for d in errs[:10]:
            print('clang:', d, file=sys.stderr)
        sys.exit('the translation unit does not parse cleanly')
    return tu


class Item:
    def __init__(self, c, file, data):
        self.c, self.file, self.kind, self.name = c, file, c.kind.name, c.spelling
        self.start, self.end = c.extent.start.offset, c.extent.end.offset
        self.static = c.storage_class.name == 'STATIC'
        self.moved = False
        self.exported = False
        self.forced = False
        self.strip_static = False
        self.cstart = self.start                       # start including a directly-attached comment block
        self.core_end = self.end
        # include a trailing ';'
        j = self.end
        while j < len(data) and data[j:j + 1] in b' \t':
            j += 1
        if j < len(data) and data[j:j + 1] == b';':
            self.end = j + 1
        self.core_end = self.end
        j = self.end
        while j < len(data) and data[j:j + 1] in b' \t':
            j += 1
        if data[j:j + 2] == b'/*':
            k = data.find(b'*/', j)
            if k >= 0 and b'\n' not in data[j:k]:
                self.end = k + 2
        elif data[j:j + 2] == b'//':
            k = data.find(b'\n', j)
            self.end = k if k >= 0 else len(data)
        # attach the comment block right above (no blank line in between)
        i = self.start
        while True:
            k = data.rfind(b'\n', 0, i - 1) if i > 0 else -1
            line_start = k + 1
            line = data[line_start:i].strip() if i > line_start else b''
            # look at the previous line
            prev_end = i - 1 if i > 0 and data[i - 1:i] == b'\n' else None
            if prev_end is None:
                break
            ps = data.rfind(b'\n', 0, prev_end) + 1
            pl = data[ps:prev_end].strip()
            if pl.endswith(b'*/') or pl.startswith(b'//'):
                # walk up to the start of the comment
                j2 = ps
                if pl.startswith(b'//'):
                    while True:
                        pps = data.rfind(b'\n', 0, j2 - 1) + 1 if j2 > 0 else 0
                        ppl = data[pps:j2 - 1].strip() if j2 > 0 else b''
                        if ppl.startswith(b'//'):
                            j2 = pps
                        else:
                            break
                else:
                    m = data.rfind(b'/*', 0, prev_end)
                    if m < 0:
                        break
                    j2 = data.rfind(b'\n', 0, m) + 1
                    if data[j2:m].strip():            # the comment starts after other text on its line: not ours
                        break
                self.cstart = j2
                i = j2
                if self.cstart <= 0:
                    break
            else:
                break
        self.proto = (self.kind == 'FUNCTION_DECL' and not c.is_definition())
        self.is_def = (self.kind == 'FUNCTION_DECL' and c.is_definition())
        toks = [t.spelling for t in c.get_tokens()]
        self.inline = 'inline' in toks[:toks.index(self.name) if self.name in toks else len(toks)]
        self.nlines = data[self.start:self.end].count(b'\n') + 1
        # where the DECLARATION part ends (before the function body / the initializer): what an extern declaration or prototype repeats
        self.decl_end = self.core_end
        if self.is_def:
            for ch in c.get_children():
                if ch.kind.name == 'COMPOUND_STMT':
                    self.decl_end = ch.extent.start.offset
                    break
        elif self.kind == 'VAR_DECL':
            depth = 0
            for k in range(self.start, self.core_end):
                cch = data[k:k + 1]
                if cch in b'([{':
                    depth += 1
                elif cch in b')]}':
                    depth -= 1
                elif cch == b'=' and depth == 0 and data[k + 1:k + 2] != b'=':
                    self.decl_end = k
                    break


def cond_stack(data):
    """For every byte offset: the chain of (opening line, current-branch line or None) of the enclosing #if blocks. Returned as a function."""
    spans = []                       # (start, end, chain)
    stack = []                       # frames: [open_line, branch_line, start_of_region]
    pos = 0
    changes = []                     # (offset, chain snapshot)
    changes.append((0, ()))
    for m in re.finditer(rb'^[ \t]*#[ \t]*(if|ifdef|ifndef|elif|else|endif)\b[^\n]*', data, re.M):
        d, line = m.group(1), m.group(0).strip()
        if d in (b'if', b'ifdef', b'ifndef'):
            guard = False
            if d == b'ifndef' and not stack and len(changes) == 1:
                nm = line.split()[-1]
                if re.match(rb'[ \t]*#[ \t]*define[ \t]+' + re.escape(nm) + rb'\b', data[m.end():].lstrip(b' \t\r\n')):
                    guard = True
            stack.append([line, None, guard])
        elif d in (b'elif', b'else') and stack:
            stack[-1][1] = line
        elif d == b'endif' and stack:
            stack.pop()
        changes.append((m.end(), tuple((fr[0], fr[1]) for fr in stack if not fr[2])))
    offs = [c[0] for c in changes]

    def at(o):
        i = bisect.bisect_right(offs, o) - 1
        return changes[i][1]
    return at


def normalize(files):
    """`static int a = 1, b;` -> `static int a = 1;` + `static int b;` (the splitter moves and exports declarations one by one)."""
    tu = parse()
    groups = collections.defaultdict(list)             # (file, start) -> [cursor]
    for c in tu.cursor.get_children():
        f = rel(c.location.file) if c.location.file else None
        if inproj(f) and c.kind.name == 'VAR_DECL' and (not files or f in files):
            groups[(f, c.extent.start.offset)].append(c)
    per_file = collections.defaultdict(list)
    for (f, s), cs in groups.items():
        if len(cs) > 1:
            per_file[f].append((s, cs))
    n = 0
    for f, lst in per_file.items():
        data = open(f, 'rb').read()
        edits = []
        for s, cs in lst:
            cs.sort(key=lambda c: c.extent.end.offset)
            first = cs[0]
            name_off = first.location.offset
            # the declarator of the first variable starts at the pointer stars / qualifiers right before its name
            k = name_off
            while k > s and data[k - 1:k] in b' \t*':
                k -= 1
            spec = data[s:k].rstrip()
            # keep the stars that belong to the first declarator
            prefix1 = data[k:name_off].strip()
            indent = b''
            ls = data.rfind(b'\n', 0, s) + 1
            if not data[ls:s].strip():
                indent = data[ls:s]
            parts = []
            prev_end = None
            for i, c in enumerate(cs):
                e = c.extent.end.offset
                if i == 0:
                    decl = data[k:e].strip()
                else:
                    cm = data.find(b',', prev_end)
                    decl = data[cm + 1:e].strip()
                prev_end = e
                parts.append(indent + spec + b' ' + decl + b';' if i else spec + b' ' + decl + b';')
            end = cs[-1].extent.end.offset
            while end < len(data) and data[end:end + 1] in b' \t':
                end += 1
            if data[end:end + 1] == b';':
                end += 1
            edits.append((s, end, b'\n'.join(parts)))
            n += len(cs)
        out = bytearray(data)
        for s, e, r in sorted(edits, reverse=True):
            out[s:e] = r
        open(f, 'wb').write(out)
    print('normalized %d declarators in %d files' % (n, len(per_file)))
    # variables whose type is an anonymous struct/union written inside the declaration get a name, so that an extern declaration can repeat it
    tu = parse()
    anon = collections.defaultdict(list)
    for c in tu.cursor.get_children():
        f = rel(c.location.file) if c.location.file else None
        if inproj(f) and c.kind.name == 'VAR_DECL' and (not files or f in files):
            data = open(f, 'rb').read()
            txt = data[c.extent.start.offset:c.extent.end.offset]
            m = re.match(rb'((?:static|const|volatile)\s+)*(struct|union)\s*\{', txt)
            if m:
                anon[f].append((c, m))
    k = 0
    for f, lst in anon.items():
        data = open(f, 'rb').read()
        edits = []
        for c, m in lst:
            s = c.extent.start.offset
            txt = data[s:c.extent.end.offset]
            i = txt.index(b'{'); depth = 0
            for j in range(i, len(txt)):
                if txt[j:j + 1] == b'{':
                    depth += 1
                elif txt[j:j + 1] == b'}':
                    depth -= 1
                    if depth == 0:
                        break
            body = txt[i:j + 1]
            kind = m.group(2)
            tname = c.spelling.encode() + b'_s'
            quals = txt[:m.start(2)].replace(b'static', b'').strip()
            storage = b'static ' if b'static' in txt[:m.start(2)] else b''
            rest = txt[j + 1:].strip()
            new = b'typedef ' + kind + b' ' + body + b' ' + tname + b';\n' + storage + ((quals + b' ') if quals else b'') + tname + b' ' + rest
            edits.append((s, c.extent.end.offset, new))
            k += 1
        out = bytearray(data)
        for s, e, r in sorted(edits, reverse=True):
            out[s:e] = r
        open(f, 'wb').write(out)
    print('named %d anonymous struct variables' % k)


def split(batch, apply, inline_lines):
    tu = parse()
    batch = [os.path.normpath(b) for b in batch]
    data = {}
    for b in batch:
        data[b] = open(b, 'rb').read()
    # ---- items: the top-level declarations of every file of the batch ----
    items = collections.defaultdict(list)        # file -> [Item], in source order
    allfiles = collections.defaultdict(list)     # every project file -> [(start, end)] of its top-level items (to find the unit of a reference)
    for c in tu.cursor.get_children():
        f = rel(c.location.file)
        if not inproj(f):
            continue
        if f in batch:
            if c.kind.name in ('FUNCTION_DECL', 'VAR_DECL', 'UNEXPOSED_DECL', 'TYPEDEF_DECL', 'STRUCT_DECL', 'UNION_DECL', 'ENUM_DECL', 'STATIC_ASSERT'):
                items[f].append(Item(c, f, data[f]))
        else:
            allfiles[f].append((c.extent.start.offset, c.extent.end.offset))
    cond = {b: cond_stack(data[b]) for b in batch}

    # ---- which items move to the .c ----
    byname = {}
    for f in batch:
        for it in items[f]:
            if it.kind == 'FUNCTION_DECL':
                if it.is_def:
                    it.moved = not (it.static and it.inline and it.nlines <= inline_lines)
                else:
                    it.moved = None                    # decided below (follows its definition)
            elif it.kind == 'VAR_DECL':
                ty = it.c.type
                simple_const = it.static and ty.is_const_qualified() and ty.kind.name not in ('CONSTANTARRAY', 'INCOMPLETEARRAY', 'RECORD', 'TYPEDEF') \
                    and 'struct' not in ty.spelling
                if ty.kind.name == 'TYPEDEF':
                    can = ty.get_canonical()
                    simple_const = it.static and ty.is_const_qualified() and can.kind.name not in ('CONSTANTARRAY', 'RECORD')
                it.moved = not simple_const and (it.static or True)
                if simple_const:
                    it.moved = False
            elif it.kind == 'UNEXPOSED_DECL':
                it.moved = True                        # file-scope asm
            else:
                it.moved = False
            if it.moved and it.kind in ('FUNCTION_DECL', 'VAR_DECL') and it.name:
                byname[(f, it.name)] = it
    for f in batch:
        for it in items[f]:
            if it.moved is None:                       # a prototype: it moves iff its definition does (and is in this batch)
                d = it.c.get_definition()
                df = rel(d.location.file) if d else None
                it.strip_static = False
                if df == f:
                    it.moved = bool(any(x.name == it.name and x.is_def and x.moved for x in items[df]))      # a private forward declaration moves with its definition
                elif df in batch:
                    it.moved = False                           # declared here, defined in another header of the batch: the definition gets exported
                    it.strip_static = True
                    for x in items[df]:
                        if x.name == it.name and x.is_def and x.moved:
                            x.forced = True
                else:
                    it.moved = False
                it.proto_of = df
    # macro bodies mention other macros / globals: whoever uses the macro needs the headers of those too
    decl_file = {}                                  # macro name -> file (only macros: names of functions, variables and types used inside a macro are real references at the place the macro is USED)
    macro_body = {}
    for c in tu.cursor.get_children():
        f = rel(c.location.file) if c.location.file else None
        if not inproj(f):
            continue
        if c.kind.name == 'MACRO_DEFINITION':
            decl_file.setdefault(c.spelling, f)
            macro_body[c.spelling] = [t.spelling for t in list(c.get_tokens())[1:]]
    macro_files_memo = {}

    def macro_files(name, seen=None):
        if name in macro_files_memo:
            return macro_files_memo[name]
        seen = seen if seen is not None else set()
        if name in seen:
            return set()
        seen.add(name)
        out = set()
        for t in macro_body.get(name, ()):
            if t in decl_file and t != name:
                out.add(decl_file[t])
                if t in macro_body:
                    out |= macro_files(t, seen)
        macro_files_memo[name] = out
        return out
    movedmap = {}
    for (f, n), it in byname.items():
        movedmap.setdefault(n, []).append(it)

    # ---- who uses what: the unit of every reference ----
    def unit_of(f, off):
        if f in batch:
            for it in items[f]:
                if it.cstart <= off < it.end:
                    return (f, 'c') if it.moved else (f, 'h')
            return (f, 'h')
        return (f, 'file')
    uses = collections.defaultdict(set)          # moved item -> set of units that use it
    needs = collections.defaultdict(set)         # unit -> set of project files whose entities it refers to
    sys.setrecursionlimit(100000)
    events = []                                  # (file, offset, referenced file): every reference, to see later which ones sit inside a declaration

    def walk(c):
        f = rel(c.location.file) if c.location.file else None
        ref = c.referenced if c.kind.is_reference() or c.kind.name in ('DECL_REF_EXPR', 'CALL_EXPR', 'MEMBER_REF_EXPR', 'TYPE_REF', 'MACRO_INSTANTIATION') else None
        if ref is not None and inproj(f):
            d = ref
            if d.kind.name in ('FUNCTION_DECL', 'VAR_DECL'):
                dd = d.get_definition()
                if dd is not None:
                    d = dd
            rf = rel(d.location.file) if d.location.file else None
            if d.kind.name == 'TYPEDEF_DECL' and d.spelling in BASIC:
                rf = TYPES_H
            if inproj(rf) and not (c.kind.name in ('FUNCTION_DECL', 'VAR_DECL') and c == ref):
                u = unit_of(f, c.location.offset)
                events.append((f, c.location.offset, rf))
                if os.environ.get('SPLIT_WHY') and f == os.environ['SPLIT_WHY'] and rf != f:
                    print('why:', c.kind.name, c.spelling, '->', rf, 'unit', u, 'line', c.location.line)
                if rf != f or u != (rf, 'c') and (rf in batch):
                    needs[u].add(rf)
                if d.kind.name == 'MACRO_DEFINITION' and u[1] != 'h':
                    # the headers a macro BODY mentions are needed where the macro is expanded (.c files and other
                    # files), never by a header of the batch itself: that is how dom.h ended up including layout.h
                    for mf in macro_files(d.spelling):
                        if mf != f and inproj(mf):
                            needs[u].add(mf)
                            if os.environ.get('SPLIT_WHY') and f == os.environ['SPLIT_WHY']:
                                print('why(macro):', d.spelling, 'used at line', c.location.line, '->', mf)
                if rf in batch and d.kind.name in ('FUNCTION_DECL', 'VAR_DECL'):
                    key = (rf, d.spelling)
                    it = byname.get(key)
                    if it is not None and u != (rf, 'c'):
                        uses[key].add(u)
        for ch in c.get_children():
            walk(ch)
    for c in tu.cursor.get_children():
        f = rel(c.location.file) if c.location.file else None
        if inproj(f):
            walk(c)
    for key, it in byname.items():
        it.exported = bool(uses.get(key)) or it.forced
    for (f, off, rf) in events:                  # a type or macro in the signature / dimensions of an exported declaration is needed by the header too
        if f in batch:
            for it in items[f]:
                if it.moved and it.exported and it.cstart <= off < it.decl_end:
                    if rf != f and inproj(rf):
                        needs[(f, 'h')].add(rf)
                    break

    # ---- report ----
    rep = []
    for f in batch:
        mv = [it for it in items[f] if it.moved]
        ex = [it for it in mv if it.exported]
        rep.append((f, len(items[f]), len(mv), len(ex)))
    print('%-46s %6s %6s %8s' % ('header', 'items', 'moved', 'exported'))
    for r in rep:
        print('%-46s %6d %6d %8d' % r)
    for f in batch:
        for it in items[f]:
            if it.kind == 'VAR_DECL' and it.moved and it.exported:
                txt = data[f][it.start:it.end]
                if re.search(rb'(struct|union|enum)\s*(\w+\s*)?\{', txt.split(b'=')[0]):
                    print('!! needs a named type before it can be exported:', f, it.name)
    if not apply:
        return

    # ---- an exported function must not stay `static` in a forward declaration elsewhere (an earlier batch, or a header outside this one) ----
    exported_names = {it.name for f in batch for it in items[f] if it.moved and it.exported and it.kind == 'FUNCTION_DECL'}
    other_edits = collections.defaultdict(list)
    for c in tu.cursor.get_children():
        if c.kind.name == 'FUNCTION_DECL' and not c.is_definition() and c.spelling in exported_names and c.storage_class.name == 'STATIC':
            f = rel(c.location.file) if c.location.file else None
            if inproj(f) and f not in batch:
                other_edits[f].append((c.extent.start.offset, c.extent.end.offset))
    if apply:
        for f, lst in other_edits.items():
            d = bytearray(open(f, 'rb').read())
            for s, e in sorted(lst, reverse=True):
                d[s:e] = re.sub(rb'^static\b\s*', b'', bytes(d[s:e]))
            open(f, 'wb').write(d)
    # ---- write the files ----
    for f in batch:
        text = data[f]
        its = items[f]
        # who needs which header
        h_needs = {inc_path(x) for x in needs.get((f, 'h'), set()) if x != f and x != MAIN}
        c_needs = {inc_path(x) for x in needs.get((f, 'c'), set()) if x != f and x != MAIN}
        # the .h: moved items become declarations (or vanish)
        edits = []
        cparts = []
        for it in its:
            if it.strip_static and not it.moved:
                edits.append((it.start, it.core_end, re.sub(rb'^static\b\s*', b'', text[it.start:it.core_end])))
                continue
            if not it.moved:
                continue
            body = text[it.cstart:it.end]
            ch = cond[f](it.start)
            wrap_open = b''.join(a + b'\n' + ((b + b'\n') if b else b'') for a, b in ch)
            wrap_close = b'#endif\n' * len(ch)
            src_txt = text[it.start:it.core_end]
            trailer = text[it.core_end:it.end]
            comment = text[it.cstart:it.start]
            decl = None
            cdef = src_txt
            if it.exported:
                if it.kind == 'FUNCTION_DECL':
                    head = src_txt
                    if it.is_def:
                        head = src_txt[:src_txt.index(b'{')] if b'{' in src_txt else src_txt
                    head = re.sub(rb'\bstatic\b\s*', b'', head).rstrip()
                    head = re.sub(rb'\binline\b\s*', b'', head)
                    decl = head.rstrip(b' \t\n;') + b';'
                    # `static` / `inline` may sit behind an attribute (`__attribute__((noinline)) static int f(...)`): strip them anywhere in the head
                    cut_at = src_txt.index(b'{') if (it.is_def and b'{' in src_txt) else len(src_txt)
                    chead = re.sub(rb'\bstatic\b[ \t]*', b'', src_txt[:cut_at])
                    chead = re.sub(rb'\binline\b[ \t]*', b'', chead)
                    cdef = chead + src_txt[cut_at:]
                elif it.kind == 'VAR_DECL':
                    toks = src_txt
                    # cut at the top-level '=' (the initializer)
                    depth, cut = 0, None
                    for k, ch_ in enumerate(toks):
                        cch = toks[k:k + 1]
                        if cch in b'([{':
                            depth += 1
                        elif cch in b')]}':
                            depth -= 1
                        elif cch == b'=' and depth == 0 and toks[k + 1:k + 2] != b'=':
                            cut = k
                            break
                    head = toks[:cut] if cut is not None else toks.rstrip(b' \t\n;')
                    head = re.sub(rb'\bstatic\b\s*', b'', head).rstrip()
                    t = it.c.type
                    if t.kind.name in ('INCOMPLETEARRAY',) or (t.kind.name == 'CONSTANTARRAY' and re.search(rb'\[\s*\]', head)):
                        n = t.get_array_size() if t.kind.name == 'CONSTANTARRAY' else -1
                        if n >= 0:
                            head = re.sub(rb'\[\s*\]', b'[%d]' % n, head, count=1)
                    decl = b'extern ' + head.strip(b' \t\n;') + b';'
                    cdef = re.sub(rb'^(\s*)static\b\s*', rb'\1', src_txt)
            if it.kind == 'FUNCTION_DECL' and it.proto and not it.exported:
                cdef = src_txt                       # a private forward declaration stays a (static) one in the .c
                if any(x.name == it.name and x.is_def and x.moved and x.exported for x in its):
                    # ...unless its definition is exported: then the forward declaration must not say `static` either
                    cdef = re.sub(rb'\bstatic\b[ \t]*', b'', cdef, count=1)
                    cdef = re.sub(rb'\binline\b[ \t]*', b'', cdef, count=1)
            cparts.append(wrap_open + comment + cdef + (b'' if cdef.rstrip().endswith((b'}', b';')) or it.kind == 'UNEXPOSED_DECL' else b';') + trailer + b'\n\n' + wrap_close)
            edits.append((it.cstart, it.end, (comment + decl) if decl else b''))
        if not cparts and not edits:
            continue
        new = bytearray(text)
        for s, e, rpl in sorted(edits, reverse=True):
            new[s:e] = rpl
        # add the includes the header itself needs
        hdr = re.sub(rb'\n{3,}', b'\n\n', bytes(new))
        base = inc_path(f)
        add = sorted(i for i in h_needs if i != base and ('"%s"' % i).encode() not in hdr)
        if add:
            m = re.search(rb'^#define\s+\w+[^\n]*\n', hdr, re.M)
            ins = b''.join(b'#include "%s"\n' % i.encode() for i in add)
            pos = m.end() if m else 0
            hdr = hdr[:pos] + ins + hdr[pos:]
        cinc = sorted(i for i in c_needs if i != base)
        cfile = b'/* SPDX-License-Identifier: GPL-3.0-only */\n/* %s -- the definitions of %s (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */\n' % (
            os.path.basename(f[:-2] + '.c').encode(), base.encode())
        cfile += b'#include "%s"\n' % base.encode()
        for i in cinc:
            cfile += b'#include "%s"\n' % i.encode()
        cfile += b'\n' + b''.join(cparts)
        if apply:
            open(f, 'wb').write(hdr)
            if cparts:
                open(f[:-2] + '.c', 'wb').write(cfile)
    print('applied.')


def order():
    sys.setrecursionlimit(100000)
    tu = parse()
    edges = collections.defaultdict(set)

    def walk(c):
        f = rel(c.location.file) if c.location.file else None
        if inproj(f) and (c.kind.is_reference() or c.kind.name in ('DECL_REF_EXPR', 'CALL_EXPR', 'MEMBER_REF_EXPR', 'TYPE_REF', 'MACRO_INSTANTIATION')):
            r = c.referenced
            if r is not None and r.kind.name == 'FUNCTION_DECL' and r.get_definition() is not None:
                r = r.get_definition()                      # a call through a forward declaration depends on the DEFINITION's file
            if r is not None:
                rf = rel(r.location.file) if r.location.file else None
                if inproj(rf) and rf != f:
                    edges[f].add(rf)
        for ch in c.get_children():
            walk(ch)
    for c in tu.cursor.get_children():
        walk(c)
    nodes = set(edges) | {x for v in edges.values() for x in v}
    idx, low, st, on, sccs, n = {}, {}, [], set(), [], [0]

    def sc(v):
        idx[v] = low[v] = n[0]; n[0] += 1; st.append(v); on.add(v)
        for w in edges.get(v, ()):
            if w not in idx:
                sc(w); low[v] = min(low[v], low[w])
            elif w in on:
                low[v] = min(low[v], idx[w])
        if low[v] == idx[v]:
            comp = []
            while True:
                w = st.pop(); on.discard(w); comp.append(w)
                if w == v:
                    break
            sccs.append(sorted(comp))
    for v in sorted(nodes):
        if v not in idx:
            sc(v)
    for comp in sccs:
        print(('CYCLE ' if len(comp) > 1 else '') + ' '.join(comp))


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('files', nargs='*')
    ap.add_argument('--apply', action='store_true')
    ap.add_argument('--order', action='store_true')
    ap.add_argument('--normalize', action='store_true')
    ap.add_argument('--inline-lines', type=int, default=10)
    a = ap.parse_args()
    if a.order:
        order()
    elif a.normalize:
        normalize(set(os.path.normpath(x) for x in a.files))
    else:
        split(a.files, a.apply, a.inline_lines)
