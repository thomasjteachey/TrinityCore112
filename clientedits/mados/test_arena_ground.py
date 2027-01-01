#!/usr/bin/env python3
"""The scenery behind the arena screen's live fights, without the game.

    python test_arena_ground.py <client checkout> [folder for the pictures]

Builds WorldClient/ArenaGround.cpp of the client with test_arena_ground.cpp (Visual Studio 2022), reads eight places with it
from the installed client's archives, says how long each took and draws them into sheet.png. Half a minute, longer the first
time: the files it took out stay in the folder.
"""
import io, os, struct, subprocess, sys
if len(sys.argv) < 2:
    sys.exit(__doc__)
HERE = os.path.dirname(os.path.abspath(__file__))
STUBS = {'Engine/Source/BlizzardCore/SFile2-Core.h': '#pragma once\n#include <cstdint>\nstruct SFile { static int LoadFile(const char*, void**, uint32_t*, uint32_t, void*); static int Unload(void*); };\n'}
OUT = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else 'arena_ground')
CLIENT = os.path.abspath(sys.argv[1])
os.makedirs(OUT, exist_ok=True); os.chdir(OUT)
for name, text in STUBS.items():
    os.makedirs(os.path.dirname('stub/' + name), exist_ok=True); open('stub/' + name, 'w').write(text)
W=CLIENT; V=r'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
os.makedirs('files',exist_ok=True)
T=W+r'\Engine\Source\Tempest'
open('b.bat','w').write('@call "%s" >nul\n@cl /nologo /std:c++20 /O2 /EHsc /MP /I stub /I "%s" /DNOMINMAX "%s" "%s\\WoW\\Source\\WorldClient\\ArenaGround.cpp" "%s\\C44Matrix.cpp" "%s\\C33Matrix.cpp" "%s\\C4Quaternion.cpp" "%s\\C3Vector.cpp" "%s\\C2Vector.cpp" /Fe:t.exe\n'%(V,W,HERE+r'\test_arena_ground.cpp',W,T,T,T,T,T))
if 'nobuild' not in sys.argv:
    r=subprocess.run(['cmd','/c',os.path.abspath('b.bat')],capture_output=True,text=True); out=[l for l in r.stdout.splitlines() if 'error' in l or 'warning C4' in l or 'unresolved' in l]; print('\n'.join(out[:25]) or (r.stdout[-1500:] if r.returncode else 'built'))
    if r.returncode: sys.exit(1)
sys.path.insert(0,r'C:\Projects\Gamedev\wow\tools\mpqpy')
from mpqread import MPQ
from PIL import Image
D=r'C:\Projects\Gamedev\wow\clients\centurion\Data'; A=None
def get(f):
    global A
    if A is None:
        A=[]
        for n in [r'enUS\patch-enUS-3.MPQ',r'enUS\patch-enUS-2.MPQ',r'enUS\patch-enUS.MPQ','patch-3.MPQ','patch-2.MPQ','patch.MPQ','lichking.MPQ','expansion.MPQ','common-2.MPQ','common.MPQ']:
            if os.path.exists(D+'\\'+n): A.append(MPQ(D+'\\'+n))
    for a in A:
        try:
            d=a.extract(f)
            if d: return d
        except Exception: pass
S=[('PVPZone03',1500,1470,353,1484,1462,361),('PVPZone03',1160,1480,312,1146,1490,318),('PVPZone05',4055,2920,15,4038,2930,22),('bladesedgearena',6240,262,3,6225,250,10),('PVPLordaeron',1286,1667,41,1272,1660,48),('Azeroth',-9460,60,58,-9475,70,64),('DalaranArena',1291,790,9,1278,800,15),('PVPZone04',990,1000,-42,975,1010,-36)]
gone=set()
for n,s in enumerate(S):
    for _ in range(8):
        r=subprocess.run([os.path.abspath('t.exe'),*map(str,s),'o%d.raw'%n],capture_output=True,text=True)
        m=[l for l in open('missing.txt').read().splitlines() if l not in gone]
        if not m: break
        for f in m:
            d=get(f); k='files/'+f.lower().replace('\\','_').replace('/','_')
            if not d: gone.add(f); continue
            if f.lower().endswith('.blp'):
                im=Image.open(io.BytesIO(d)).convert('RGBA'); open(k+'.raw','wb').write(struct.pack('<2I',*im.size)+im.tobytes('raw','BGRA'))
            else: open(k,'wb').write(d)
    print(r.stdout.strip(),r.returncode)
if gone: print('not in the archives:',sorted(gone)[:12])
sh=Image.new('RGB',(1024,4*288))
for n in range(len(S)):
    im=Image.frombytes('RGBA',(1024,576),open('o%d.raw'%n,'rb').read(),'raw','BGRA').convert('RGB').resize((512,288)); sh.paste(im,(n%2*512,n//2*288))
sh.save('sheet.png')
print('ok' if not gone else 'FAIL', os.path.join(OUT, 'sheet.png')); sys.exit(1 if gone else 0)
