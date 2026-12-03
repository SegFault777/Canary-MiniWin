/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef JS_H
#define JS_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmisleading-indentation"

/* ============================================================
 * js.h -- MiniWeb's JavaScript engine. Yes, an actual one. In a kernel. On purpose. Don't look at me like that.
 *
 *   lexer -> recursive-descent parser -> AST in a fixed arena -> tree-walking evaluator.
 *
 * WHAT YOU GET: var/let/const, functions, arrows, closures, template strings, objects, arrays, try/catch/finally,
 * switch, for/for-in/for-of/while/do, ?:, ??, ?., spread-free call syntax, Math/JSON/Object/Array/String helpers,
 * timers, and a mark-sweep GC that does not give a single shit about your feelings.
 *
 * WHAT YOU DON'T GET (the honest part, because lying in a comment is how kernels die):
 *   - NUMBERS ARE 32-BIT INTEGERS. This kernel has never initialised the FPU, links no libgcc, and I refuse to
 *     bet the whole OS on a CR0 bit I can't see. So 7/2 is 3, 1.5 is 1, and NaN / +-Infinity are sentinel values.
 *   - no classes, no prototypes, no regex literals, no destructuring, no generators, no async/await, no modules.
 *   - strings are UTF-8, and length/charAt/slice count CODE POINTS (so Hangul behaves). Everything else is ASCII-ish.
 *
 * MEMORY: one lazy kmalloc'd block per table, never touched until a page actually has a <script>. A runaway script
 * hits a step limit and gets shot in the head. Out of memory throws instead of corrupting something. Both uncatchable.
 *
 * GC: mark-sweep with a CONSERVATIVE scan of the C stack (so the evaluator can hold values in C locals like a normal
 * human) followed by sliding compaction of the strings/slots. It only runs at safe points (loop iterations and
 * call entry). Rule for native code: never keep a raw pointer into js_cp/js_hp across anything that can call JS.
 * ============================================================ */

#ifndef JS_ALLOC
#define JS_ALLOC(n) kmalloc(n)
#define JS_FREE(p)  kfree(p)
#endif
#ifndef JS_LOG
#define JS_LOG(s) serial_puts(s)
#endif

#define JS_MAX_AST   8192
#define JS_MAX_OBJ   3072
#define JS_MAX_STR   4096
#define JS_HEAP_JV   32768
#define JS_HEAP_CH   (128u * 1024u)
#define JS_SCRATCH   8192
#define JS_MAX_DEPTH 60
#define JS_STEPS     3000000
#define JS_MAXARGS   12
#define JS_NAN   ((int)0x80000000)
#define JS_PINF  ((int)0x7FFFFFFF)
#define JS_NINF  ((int)0x80000001)

typedef struct { u32 t; int v; } jv;
enum { JT_UNDEF, JT_NULL, JT_BOOL, JT_NUM, JT_STR, JT_OBJ, JT_NAT };
enum { JK_FREE, JK_OBJ, JK_ARR, JK_FUNC, JK_ENV, JK_ELEM };
typedef struct { u8 kind, mark; u16 flags; u32 poff, pn, pcap, a, b; } jobj;
typedef struct { u32 off, len, hash; u8 mark, ascii, pin, used; } jstr;
typedef struct { u8 t, f; u16 line; int a, b, c, d; u32 next; } jnode;

  
extern jobj  *js_objs;  
extern jnode *js_ast;   
    
    
extern char  *js_tmp;

extern int js_ready;

extern u32    js_genv;

extern int    js_thr;

extern jv     js_this_global;

#define JV(tt, vv) ((jv){ (tt), (vv) })
static const jv JS_UNDEF = { JT_UNDEF, 0 };
#define JS_NULL JV(JT_NULL, 0)
#define JS_BOOL(b) JV(JT_BOOL, (b) ? 1 : 0)
#define JS_NUM(n) JV(JT_NUM, (n))
#define JS_STRV(i) JV(JT_STR, (int)(i))
#define JS_OBJV(i) JV(JT_OBJ, (int)(i))

u32 js_slen(const char *s);

/* ---- errors ---- */
void js_log(const char *s);

jv js_throw(const char *name, const char *msg);

const char *js_sp(u32 id);
u32 js_sl(u32 id);

u32 js_str_new(const char *p, u32 n, int pin);
u32 js_str_c(const char *c);

int js_str_is(u32 id, const char *lit);
u32 js_str_cat(u32 a, u32 b);
/* --- code points: ASCII strings take the fast path, everything else walks the UTF-8 --- */
u32 js_utf8_dec(const u8 *p, u32 avail, u32 *cp);

/* ============================================================ the heap ============================================================ */
u32 js_obj_new(u8 kind, u32 a, u32 b);

#define JS_UNIT(o) ((o)->kind == JK_ARR ? 1u : 2u)          /* a jv per slot (arrays) or a key/value pair (everything else) */

jv js_prop_get(u32 id, u32 key, int *found);

void js_prop_set(u32 id, u32 key, jv val);
int js_arr_push(u32 id, jv v);
u32 js_arr_new(void);

/* ============================================================ GC ============================================================ */
extern void (*js_gc_roots_hook)(void);

void js_mark_val(jv v);

/* ============================================================ lexer ============================================================ */
enum { TK_EOF, TK_NUM, TK_STR, TK_TPL, TK_ID, TK_KW, TK_P };
enum {
    P_NONE, P_LP, P_RP, P_LB, P_RB, P_LC, P_RC, P_SEMI, P_COMMA, P_DOT, P_QDOT, P_COLON, P_Q, P_ARROW, P_ELLIP,
    P_PLUS, P_MINUS, P_STAR, P_SLASH, P_PCT, P_POW, P_INC, P_DEC, P_AND, P_OR, P_XOR, P_TILDE, P_NOT, P_SHL, P_SHR, P_USHR,
    P_LT, P_GT, P_LE, P_GE, P_EQ, P_NE, P_SEQ, P_SNE, P_LAND, P_LOR, P_NULLISH,
    P_ASSIGN, P_ADDA, P_SUBA, P_MULA, P_DIVA, P_MODA, P_ANDA, P_ORA, P_XORA, P_SHLA, P_SHRA, P_USHRA, P_IN, P_INSTANCEOF
};
enum { K_VAR = 1, K_LET, K_CONST, K_FUNCTION, K_RETURN, K_IF, K_ELSE, K_FOR, K_WHILE, K_DO, K_BREAK, K_CONTINUE, K_SWITCH, K_CASE,
       K_DEFAULT, K_THROW, K_TRY, K_CATCH, K_FINALLY, K_NEW, K_DELETE, K_TYPEOF, K_VOID, K_IN, K_INSTANCEOF, K_THIS, K_NULL, K_TRUE, K_FALSE, K_CLASS };

typedef struct { u8 type, nl; u16 op; int num; u32 sid, pos; } jtok;

 

extern int js_perr;

int js_idc(u8 c);

/* ============================================================ parser ============================================================ */
enum { N_NONE, N_NUM, N_STR, N_TPL, N_ID, N_THIS, N_ARR, N_OBJ, N_PROP, N_FUNC, N_UN, N_UPD, N_BIN, N_LOG, N_ASG, N_COND, N_CALL, N_NEW, N_MEM, N_SEQ,
       N_SPREAD, N_NULL, N_TRUE, N_FALSE,
       N_VAR, N_DECL, N_EXPR, N_BLOCK, N_IF, N_FOR, N_FORIN, N_FOROF, N_WHILE, N_DO, N_RET, N_BRK, N_CONT, N_THROW, N_TRY, N_SWITCH, N_CASE, N_FDECL, N_EMPTY };
#define NF_ARROW   1
#define NF_EXPRBODY 2
#define NF_LEX     1        /* block: contains let/const/function declarations, so it needs its own scope */
#define NF_COMPUTED 1
#define NF_OPT     2        /* member/call: ?. */
#define NF_PREFIX  1
#define NF_DEFAULT 1        /* case: the default clause */

/* parses a whole source text into a statement list; returns the head (0 + js_perr on failure) */
u32 js_parse_program(const char *src, u32 len);

/* ============================================================ evaluator ============================================================ */
enum { JC_NORMAL, JC_BREAK, JC_CONTINUE, JC_RETURN };

extern u32 js_s_name;
/* hooks for the DOM layer (js_dom.h). get/set return 1 when they handled it. */
extern int (*js_hook_get)(jv obj, jv key, jv *out);
extern int (*js_hook_set)(jv obj, jv key, jv val);
extern int (*js_hook_call)(u32 id, jv thisv, jv *a, int n, jv *out);
extern const char *(*js_hook_ename)(u32 node);

#define CHK() do { if (js_thr) return JS_UNDEF; } while (0)
#define ARG(i) ((i) < n ? a[i] : JS_UNDEF)

int js_truthy(jv v);
int js_callable(jv v);

u32 js_tostr(jv v);

int js_strict_eq(jv a, jv b);

/* wrapper: only member/call nodes may hand a live ?. short-circuit to their parent; everything else wipes it on the way out */
jv js_eval(u32 n);

/* ---- calls ---- */
jv js_call(jv f, jv thisv, jv *args, int argc);

/* ============================================================ natives ============================================================ */
#define JS_NATIVES(X) \
 X(PARSEINT,"parseInt") X(PARSEFLOAT,"parseFloat") X(ISNAN,"isNaN") X(ISFINITE,"isFinite") X(STRING,"String") X(NUMBER,"Number") X(BOOLEAN,"Boolean") \
 X(ERROR,"Error") X(TYPEERROR,"TypeError") X(RANGEERROR,"RangeError") X(ALERT,"alert") X(CONFIRM,"confirm") X(PROMPT,"prompt") X(SETTIMEOUT,"setTimeout") \
 X(SETINTERVAL,"setInterval") X(CLEARTIMER,"clearTimeout") X(LOG,"log") X(FLOOR,"floor") X(CEIL,"ceil") X(ROUND,"round") X(ABS,"abs") X(MAX,"max") \
 X(MIN,"min") X(POW,"pow") X(SQRT,"sqrt") X(RANDOM,"random") X(SIGN,"sign") X(TRUNC,"trunc") X(KEYS,"keys") X(VALUES,"values") X(ENTRIES,"entries") \
 X(ASSIGN,"assign") X(HASOWN,"hasOwnProperty") X(ISARRAY,"isArray") X(STRINGIFY,"stringify") X(PARSE,"parse") X(NOW,"now") X(FROMCHARCODE,"fromCharCode") \
 X(CHARAT,"charAt") X(CHARCODEAT,"charCodeAt") X(INDEXOF,"indexOf") X(LASTINDEXOF,"lastIndexOf") X(INCLUDES,"includes") X(STARTSWITH,"startsWith") \
 X(ENDSWITH,"endsWith") X(SLICE,"slice") X(SUBSTRING,"substring") X(SUBSTR,"substr") X(TOUPPER,"toUpperCase") X(TOLOWER,"toLowerCase") X(TRIM,"trim") \
 X(SPLIT,"split") X(REPLACE,"replace") X(REPLACEALL,"replaceAll") X(REPEAT,"repeat") X(PADSTART,"padStart") X(PADEND,"padEnd") X(CONCAT,"concat") \
 X(AT,"at") X(TOSTRING,"toString") X(TOFIXED,"toFixed") X(PUSH,"push") X(POP,"pop") X(SHIFT,"shift") X(UNSHIFT,"unshift") X(SPLICE,"splice") \
 X(REVERSE,"reverse") X(JOIN,"join") X(FOREACH,"forEach") X(MAP,"map") X(FILTER,"filter") X(REDUCE,"reduce") X(FIND,"find") X(FINDINDEX,"findIndex") \
 X(SOME,"some") X(EVERY,"every") X(SORT,"sort") X(FILL,"fill") X(ISINTEGER,"isInteger") X(VALUEOF,"valueOf")
enum { JN_NONE = 0,
#define X(id, nm) JN_##id,
    JS_NATIVES(X)
#undef X
    JN__COUNT };

typedef struct { const char *name; u32 id; } js_aliases_s;

/* ---- timers ---- */
#define JS_MAX_TIMERS 32
typedef struct { int id; u32 due, every; jv fn; u8 active; } jtimer;

extern u32 (*js_clock)(void);

extern u32 js_sb_n;
void js_sb_put(const char *p, u32 n);

extern void (*js_hook_alert)(const char *msg);

int js_begin(void);
void js_report(void);
void js_top_enter(void);
/* run a script's source text at global scope. returns 1 if it ran clean. */
int js_run_source(const char *src, u32 len);
/* call a function value from outside (event handler, timer) */
jv js_run_call(jv f, jv thisv, jv *args, int argc);
void js_timers_run(void);
int js_timers_pending(void);
#pragma GCC diagnostic pop
#endif
