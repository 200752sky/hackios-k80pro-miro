#!/usr/bin/env python3
import os, re, hashlib, subprocess, sys, time
D = r'C:\Users\G12233\Desktop\工具\天机解锁'
FB = os.path.join(D, 'fastboot.exe'); ADB = os.path.join(D, 'adb.exe')
W = r'G:\ios26\work'; IMG = r'G:\ios26\boot26-hackios5.img'
BOOTVOL = os.path.join(W, 'flashboot-v026.apfs'); SER = 'xnuloader'; ANDROID = '22d55151'
PAYLOAD = sys.argv[1]; TAG = sys.argv[2]; WAIT = int(sys.argv[3]) if len(sys.argv)>3 else 90
OUT = os.path.join(W, 'wifi-work', 'run_'+TAG); os.makedirs(OUT, exist_ok=True)
LOCK = os.path.join(W, '.device_lock')
def say(*a):
    s = ' '.join(str(x) for x in a); print(s, flush=True)
    with open(os.path.join(OUT,'progress.txt'),'a',encoding='utf-8') as f: f.write('%s %s\n'%(time.strftime('%H:%M:%S'),s))
def run(exe,args,t=240):
    try:
        p=subprocess.run([exe]+args,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=t)
        return p.returncode,(p.stdout+p.stderr).decode('utf-8','replace').strip()
    except Exception as e: return -1,'EXC %s'%e
fb=lambda a,t=240: run(FB,a,t); adb=lambda a,t=90: run(ADB,a,t)
LOG=os.path.join(OUT,'curlog.txt'); merged=[]; seen=set(); last_len=[-1]; rawno=[0]
def fetch():
    fb(['-s',SER,'oem','log'],120)
    if os.path.exists(LOG): os.remove(LOG)
    fb(['-s',SER,'get_staged',LOG],300)
    if not os.path.exists(LOG): return ''
    data=open(LOG,'rb').read().decode('utf-8','replace')
    if len(data)!=last_len[0]:
        last_len[0]=len(data); rawno[0]+=1
        open(os.path.join(OUT,'raw_%03d.txt'%rawno[0]),'w',encoding='utf-8',errors='replace').write(data)
    return data
def poll():
    for line in fetch().splitlines():
        k=line.rstrip()
        if k and k not in seen: seen.add(k); merged.append(k)
def mtext(): return '\n'.join(merged)
def sh(cmd,t=90): return fb(['-s',SER,'oem','sh',cmd],t)
try:
    fd=os.open(LOCK,os.O_CREAT|os.O_EXCL|os.O_WRONLY); os.write(fd,('lead-wifi '+TAG+' '+time.strftime('%Y-%m-%dT%H:%M:%S')).encode()); os.close(fd)
except FileExistsError:
    say('LOCK BUSY'); sys.exit(20)
try:
    h=hashlib.sha256(open(PAYLOAD,'rb').read()).hexdigest()
    say('=== cold boot',TAG,h[:20],os.path.getsize(PAYLOAD),'wait',WAIT,'===')
    if ANDROID not in adb(['devices'],30)[1]:
        dev=fb(['devices'],30)[1]; say('fb:',repr(dev))
        if SER in dev: say('reboot:',fb(['-s',SER,'reboot'],60)[1][-80:])
        t0=time.time(); ok=False
        while time.time()-t0<120:
            if ANDROID in adb(['devices'],30)[1]: ok=True; break
            time.sleep(2)
        if not ok: say('NO ANDROID'); sys.exit(2)
    t0=time.time(); ok=False
    while time.time()-t0<120:
        if adb(['-s',ANDROID,'shell','getprop','sys.boot_completed'],30)[1].strip()=='1': ok=True; break
        time.sleep(2)
    say('boot_completed:',ok)
    if not ok: sys.exit(2)
    adb(['-s',ANDROID,'reboot','bootloader'],90)
    t0=time.time(); ok=False
    while time.time()-t0<120:
        if ANDROID in fb(['devices'],30)[1]: ok=True; break
        time.sleep(2)
    say('fastboot:',ok)
    if not ok: sys.exit(2)
    r=fb(['boot',IMG],300); say('fastboot boot IMG:',r[0],r[1][-80:])
    t0=time.time(); ok=False
    while time.time()-t0<120:
        if SER in fb(['devices'],30)[1]: ok=True; break
        time.sleep(1)
    say('xnuloader:',ok)
    if not ok: sys.exit(2)
    time.sleep(3)
    def stage_retry(path,label,tries=3):
        for i in range(tries):
            r=fb(['-s',SER,'stage',path],900)
            say('STAGE %s try%d rc=%s'%(label,i+1,r[0]),r[1][-120:])
            if r[0]==0 and 'FAILED' not in r[1]: return True
            time.sleep(3)
        return False
    if not stage_retry(PAYLOAD,'payload'): sys.exit(3)
    r=fb(['-s',SER,'oem','ramdisk'],120); say('oem ramdisk:',r[1][-60:])
    if 'FAILED' in r[1]: sys.exit(3)
    if not stage_retry(BOOTVOL,'bootvol'): sys.exit(3)
    r=fb(['-s',SER,'oem','run'],120); say('oem run:',r[1][-60:])
    time.sleep(70)
    poll()
    say('NO-POLL fetch at +70s')
    time.sleep(5)
    poll()
    open(os.path.join(OUT,'merged.txt'),'w',encoding='utf-8',errors='replace').write(mtext()+'\n')
finally:
    try: os.remove(LOCK)
    except Exception: pass