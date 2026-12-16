#!/usr/bin/env python3
import os, shutil
M='/home/g12233/mu-silicium-miro'
RAW=M+'/Platforms/Xiaomi/miroPkg/Include/RAW.inc'
DIR=M+'/Platforms/Xiaomi/miroPkg/RawFiles'
src=DIR+'/Panel_miro_o11u_42_02_0b_dsc_cmd.xml'
print('src exists', os.path.exists(src))
if not os.path.exists(src):
    # fall back to G: copy
    src='/mnt/g/ios26/device/miro-panel-120hz.xml'
data=open(src,'rb').read()
print('panel xml bytes', len(data))
for nm,panel in (('o11u_42_02_0b_dsc_cmd.xml','o11u_42_02_0b'),('o11u_42_02_0a_dsc_cmd.xml','o11u_42_02_0a')):
    body=data.replace(b'<PanelName>miro-o11u-120hz</PanelName>', ('<PanelName>%s</PanelName>' % panel).encode())
    open(DIR+'/'+nm,'wb').write(body)
    print('wrote', nm, len(body))
# patch RAW.inc entries
s=open(RAW).read()
old_start=s.find('FILE FREEFORM = 6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F11')
assert old_start>0
old_end=s.find('}', old_start)+1
new='FILE FREEFORM = 6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F11 {'+chr(10)
new+='    SECTION UI = "o11u_42_02_0b_dsc_cmd.xml"'+chr(10)
new+='    SECTION RAW = miroPkg/RawFiles/o11u_42_02_0b_dsc_cmd.xml'+chr(10)
new+='  }'+chr(10)
new+='  FILE FREEFORM = 6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F12 {'+chr(10)
new+='    SECTION UI = "o11u_42_02_0a_dsc_cmd.xml"'+chr(10)
new+='    SECTION RAW = miroPkg/RawFiles/o11u_42_02_0a_dsc_cmd.xml'+chr(10)
new+='  }'
s=s[:old_start]+new+s[old_end:]
open(RAW,'w').write(s)
i=s.find('o11u_42_02_0b_dsc_cmd.xml')
print(s[i-220:i+260])