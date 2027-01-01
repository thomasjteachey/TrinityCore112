#!/usr/bin/env python3
"""The arena screen's live fights as pictures, without the game: a battleground from afar and from close by, a duel, an arena.

    python test_arena_live.py <client checkout> [folder for the pictures]

Takes the textures out of the installed client's archives, builds WorldClient/ArenaLive.cpp with stand-ins for the engine
(Visual Studio 2022), plays made-up lines of the realm to it and writes sheet.png and 1.png to 4.png. Says what a scene and a
frame cost. Half a minute, most of it the textures; they stay in the folder for the next time.
"""
import io, os, shutil, struct, subprocess, sys

DATA = r'C:\Projects\Gamedev\wow\clients\centurion\Data'
VCVARS = r'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat'
HERE = os.path.dirname(os.path.abspath(__file__))
STUBS = {
    'Engine/Source/Base/Handle.h': '#pragma once\ntypedef struct HO* HOBJECT; inline void HandleClose(HOBJECT) {}\n',
    'Engine/Source/Base/Status.h': '#pragma once\nstruct CStatus {};\n',
    'Engine/Source/BlizzardCore/SFile2-Core.h': '#pragma once\n#include <cstdint>\n#include <string>\nstruct SFile { static int LoadFile(const char*, void**, uint32_t*, uint32_t, void*); static int Unload(void*); static int FileExists(const char*); };\n',
    'Engine/Source/Gx/CGxTexFlags.h': '#pragma once\nenum EGxTexFilter { GxTex_Linear, GxTex_LinearMipLinear }; struct CGxTexFlags { CGxTexFlags(EGxTexFilter=GxTex_Linear){} };\n',
    'Engine/Source/Gx/Gx.h': '#pragma once\n#include <cstdint>\nenum EGxTexCommand { GxTex_Lock, GxTex_Latch }; enum EGxTexFormat { GxTex_Argb8888 };\ntypedef void (*GxTexUserFunc)(EGxTexCommand, uint32_t, uint32_t, uint32_t, uint32_t, void*, uint32_t&, const void*&);\nstruct CGxTex { uint32_t w=0,h=0; const uint32_t* px=nullptr; };\ninline void GxTexUpdate(CGxTex*,int,int,int,int,int){}\n',
    'Engine/Source/Services/Texture.h': '#pragma once\n#include "Engine/Source/Gx/Gx.h"\n#include "Engine/Source/Gx/CGxTexFlags.h"\n#include "Engine/Source/Base/Status.h"\nstruct CTexture { CGxTex gx; };\nCTexture* TextureCreate(const char*, CGxTexFlags, CStatus*, uint32_t);\nCTexture* TextureCreate(uint32_t, uint32_t, EGxTexFormat, EGxTexFormat, CGxTexFlags, void*, GxTexUserFunc, const char*, int);\ninline CGxTex* TextureGetGxTex(CTexture* t, int, CStatus*) { return &t->gx; }\ninline int TextureIsLoaded(CTexture*) { return 1; }\n',
    'Engine/Source/Tempest/C2Vector.h': '#pragma once\nstruct C2Vector { float x=0,y=0; C2Vector(){} C2Vector(float a,float b):x(a),y(b){} };\n',
    'WoW/Source/DB/DBClient/DBClient.h': '#pragma once\n#include <string>\n#include <vector>\nstruct WorldMapAreaRec { int m_id,m_mapID,m_areaID; const char* m_areaName; float m_locLeft,m_locRight,m_locTop,m_locBottom; };\nstruct WMADB { int m_numRecords=0; std::vector<WorldMapAreaRec> r; WorldMapAreaRec* GetRecordByIndex(int i){return &r[i];} };\nextern WMADB g_worldMapAreaDB;\n',
    'WoW/Source/Ui/MinimapFrame.h': '#pragma once\n#include <cstdint>\nint32_t MinimapTilePath(int32_t, int32_t, int32_t, char*, uint32_t);\n',
    'WoW/Source/WorldClient/FrameTime.h': '#pragma once\n#include <cstdint>\nstruct FrameTime { static uint32_t s_curTimeMs; };\n',
}


def fetch():
    sys.path.insert(0, os.environ.get('MPQPY', r'C:\Projects\Gamedev\wow\tools\mpqpy'))
    from mpqread import MPQ
    from PIL import Image
    D = DATA
    S=[r'enUS\patch-enUS-3.MPQ',r'enUS\patch-enUS-2.MPQ',r'enUS\patch-enUS.MPQ','patch-3.MPQ','patch-2.MPQ','patch.MPQ',r'enUS\locale-enUS.MPQ',r'enUS\expansion-locale-enUS.MPQ',r'enUS\lichking-locale-enUS.MPQ','lichking.MPQ','expansion.MPQ','common-2.MPQ','common.MPQ']
    A=[]
    for n in S:
        p=os.path.join(D,n)
        if os.path.exists(p):
            try: A.append((n,MPQ(p)))
            except Exception as e: print(n,e)
    def get(f):
        for n,a in A:
            try:
                d=a.extract(f)
                if d: return d
            except Exception: pass
    def tex(f):
        o='tex/'+f.replace('\\','_').lower()+'.raw'
        d=get(f)
        if not d: print('MISSING',f); return
        im=Image.open(io.BytesIO(d)).convert('RGBA'); open(o,'wb').write(struct.pack('<2I',*im.size)+im.tobytes('raw','BGRA'))
    trs=get('textures\\Minimap\\md5translate.trs').decode('latin1').splitlines()
    md={l.split('\t')[0].lower():l.split('\t')[1] for l in trs if '\t' in l}
    open('md5.txt','w').write('\n'.join(k+'\t'+v for k,v in md.items()))
    for f in ['Interface\\TargetingFrame\\UI-Classes-Circles.blp','Interface\\TargetingFrame\\UI-TargetingFrame-Skull.blp','Interface\\WorldStateFrame\\AllianceFlag.blp','Interface\\WorldStateFrame\\HordeFlag.blp']: tex(f)
    d=get('DBFilesClient\\WorldMapArea.dbc'); n,c,r,s=struct.unpack('<4I',d[4:20]); st=d[20+n*r:]
    out=[]
    for i in range(n):
        q=struct.unpack('<4i4f3i',d[20+i*r:20+i*r+44]); nm=st[q[3]:st.index(b'\0',q[3])].decode()
        out.append(' '.join(map(str,[q[0],q[1],q[2],nm or '-',*q[4:8]])))
        if q[1] in (489,30,566,529): print(out[-1])
    open('wma.txt','w').write('\n'.join(out))
    for z in ['WarsongGulch','AlteracValley']:
        for i in range(1,13): tex(f'Interface\\WorldMap\\{z}\\{z}{i}.blp')
    import math
    def tile(dir,x,y,rad=1):
        c,r=int(32-y/533.33333),int(32-x/533.33333)
        for dc in range(-rad,rad+1):
            for dr in range(-rad,rad+1):
                k=f'{dir}\\map{c+dc}_{r+dr:02d}.blp'.lower()
                if k in md: tex('textures\\Minimap\\'+md[k])
    tile('Azeroth',-9460,60); tile('PVPZone05' if False else 'bladesedgearena',6240,262)
    for f in ['Fonts\\FRIZQT__.TTF']:
        d=get(f); print('font',d and len(d)); d and open('font.ttf','wb').write(d)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    client = os.path.abspath(sys.argv[1])
    out = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else 'arena_live')
    os.makedirs(os.path.join(out, 'tex'), exist_ok=True)
    os.chdir(out)
    if not os.path.exists('font.ttf'):
        fetch()
    for name, text in STUBS.items():
        os.makedirs(os.path.dirname('st/' + name), exist_ok=True)
        open('st/' + name, 'w').write(text)
    for name in ('ArenaLive.h', 'ArenaLive.cpp'):
        shutil.copy(os.path.join(client, 'WoW/Source/WorldClient', name), 'st/WoW/Source/WorldClient/' + name)
    shutil.copy(os.path.join(HERE, 'test_arena_live.cpp'), 'main.cpp')
    open('b.bat', 'w').write('@call "%s" >nul 2>&1\n@cl /nologo /O2 /EHsc /std:c++20 /utf-8 /DNOMINMAX /Ist /Fepv.exe main.cpp '
                             'st\\WoW\\Source\\WorldClient\\ArenaLive.cpp gdi32.lib user32.lib\n' % VCVARS)
    built = subprocess.run(['cmd', '/c', os.path.join(out, 'b.bat')], capture_output=True, text=True)
    if built.returncode:
        sys.exit(built.stdout[-3000:])
    said = subprocess.run([os.path.join(out, 'pv.exe')], capture_output=True, text=True)
    print(said.stdout)
    from PIL import Image
    sheet = Image.new('RGB', (1600, 900))
    for i in range(4):
        picture = Image.frombytes('RGBA', (1280, 720), open('o%d.raw' % (i + 1), 'rb').read(), 'raw', 'BGRA').convert('RGB')
        picture.save('%d.png' % (i + 1))
        sheet.paste(picture.resize((800, 450)), (i % 2 * 800, i // 2 * 450))
    sheet.save('sheet.png')
    bad = [line for line in said.stdout.splitlines() if line.startswith('missing')]
    print('FAIL' if said.returncode or bad else 'ok', os.path.join(out, 'sheet.png'))
    sys.exit(1 if said.returncode or bad else 0)


main()
