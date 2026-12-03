import subprocess, sys, os, re
os.chdir('.')
order=[l.strip() for l in open('/tmp/split_order.txt') if l.strip()]
done0={'src/arch/i386/cpu/delay.h','src/drivers/serial/serial.h','src/drivers/console/vga.h','src/mm/heap/mm.h','src/arch/i386/mm/memmap.h','src/drivers/bus/pci/pci.h'}
skip_prefix=('generated/','sdk/','include/')
proc=set(open('tools/split_processed.txt').read().split()) if os.path.exists('tools/split_processed.txt') else set()
done=done0|proc
todo=[h for h in order if not h.startswith('CYCLE') and not h.startswith(skip_prefix) and h not in done and h!='src/arch/i386/cpu/io.h']
N=int(sys.argv[1]); start=int(sys.argv[2]) if len(sys.argv)>2 else 0
batch=todo[start:start+N]
print('batch:',batch)
r=subprocess.run(['python3','tools/split_modules.py','--apply']+batch,capture_output=True,text=True)
print(r.stdout[-1500:], r.stderr[-800:])
if r.returncode != 0 or 'does not parse cleanly' in r.stdout + r.stderr or 'applied.' not in r.stdout:
    print('NOT APPLIED: nothing recorded'); sys.exit(1)
b=subprocess.run(['./build.sh'],capture_output=True,text=True)
out=b.stdout+b.stderr
errs=[l for l in out.split('\n') if re.search(r'error|undefined reference',l)]
print('build rc',b.returncode, 'errors:',len(errs))
if b.returncode==0: open('tools/split_processed.txt','a').write('\n'.join(batch)+'\n')
for l in errs[:25]: print(l[:200])
m=[l for l in out.split('\n') if 'kernel:' in l]; print(m)
