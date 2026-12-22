import re
def show(path, pat, ctx=6, maxhits=4):
    s=open(path,errors='replace').read().splitlines()
    n=0
    for i,l in enumerate(s):
        if re.search(pat,l):
            print(f'--- {path.split("/")[-1]}:{i+1}')
            for j in range(max(0,i-ctx), min(len(s), i+ctx+1)):
                print(f'   {j+1}: {s[j]}')
            n+=1
            if n>=maxhits: break
R='/home/g12233/xnu-k90-first/'
show(R+'iokit/bsddev/IOKitBSDInit.cpp', 'RAMDisk', 8, 2)
show(R+'bsd/kern/bsd_init.c', 'rootdev', 6, 4)
show(R+'bsd/dev/annibale/annibale_image.c', 'md0|RAMDisk|rdimage', 8, 3)
