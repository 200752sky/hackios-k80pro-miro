import json, subprocess, os
W='/home/g12233/xnu-k90-first'
K='/home/g12233/ref-hackios-redmi-k90-annibale/hackios-xnu-kernel'
inputs=json.load(open('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/xnu-inputs.json'))
base=[p['path'] for p in inputs['patches'] if '/patches/xnu-12377/' in p['path'] or p['path'].endswith('patches/xnu/sheng-platform-power.patch')]
print('base count', len(base))
def run(args, cwd=W):
    return subprocess.run(args, cwd=cwd, capture_output=True, text=True)
ok=[]; conflict=[]; failed=[]
for path in base:
    r=run(['git','apply','--check',path])
    if r.returncode==0:
        r2=run(['git','apply',path])
        if r2.returncode==0: ok.append(os.path.basename(path)); continue
        failed.append(os.path.basename(path));
        run(['git','reset','-q','--hard']); continue
    r3=run(['git','apply','--3way',path])
    if r3.returncode==0: ok.append(os.path.basename(path)+'(3way)'); continue
    conflict.append(os.path.basename(path))
    # leave conflict markers in tree? no: reset to previous state cleanly
    run(['git','reset','-q','--hard'])
print('ok', len(ok), 'conflict', len(conflict), 'failed', len(failed))
print('CONFLICTS:', conflict)
print('FAILED:', failed)