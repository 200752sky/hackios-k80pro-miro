import subprocess, os
# dump scratch-data.img header from auto24 ESP via mtools
os.makedirs('/mnt/g/ios26/work',exist_ok=True)
r=subprocess.run(['mcopy','-n','-o','-i','/mnt/g/ios26/work/esp_boot26-auto24.img','::/EFI/UniXNU/Payloads/scratch-data.img','/mnt/g/ios26/work/scratch-data.img'],capture_output=True,text=True)
print('mcopy rc',r.returncode,r.stderr[:200])
d=open('/mnt/g/ios26/work/scratch-data.img','rb').read(4096)
print('scratch head', d[:48].hex())
print('magic at 0x20', d[0x20:0x24])
i=d.find(b'NXSB'); print('NXSB at', hex(i) if i>=0 else 'none')
