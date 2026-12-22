import os, json, subprocess
R='/home/g12233/mu/Mu-Silicium-main'
for p in ['Resources/Configs/miro2.toml','Resources/Configs/miro.toml']:
    q=os.path.join(R,p)
    print('==',p, os.path.exists(q))
    if os.path.exists(q):
        print(open(q).read()[:1200])
print('== Platforms/xiaomi? ==')
for d in os.listdir(os.path.join(R,'Platforms')):
    print('  ', d)
