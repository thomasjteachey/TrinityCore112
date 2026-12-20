import sys, time, numpy as np
from PIL import Image, ImageDraw
import wowdata as W, bake
t0=time.time()
tiles=[(x,y) for x in range(27,31) for y in range(27,31)]
T=W.load_terrain("PVPZone03", tiles)
print("loaded", len(T), time.time()-t0)
N=16
img=np.zeros((64*N,64*N,3),np.float32)
hmin,hmax=1e9,-1e9
for (tx,ty),t in T.items():
    for c in t["MCNK"]:
        r=((ty-27)*16+c.iy)*N; q=((tx-27)*16+c.ix)*N
        img[r:r+N,q:q+N]=bake.bake_chunk(c,t["MTEX"],N)
        hmin=min(hmin,c.heights.min()); hmax=max(hmax,c.heights.max())
print("heights",hmin,hmax, time.time()-t0)
im=Image.fromarray((img*255).astype(np.uint8)); d=ImageDraw.Draw(im)
# world -> px: X0 = MID-27*TILE top edge
X0=W.MID-27*W.TILE; Y0=W.MID-27*W.TILE
px=lambda X,Y: ((Y0-Y)/W.CHUNK*N, (X0-X)/W.CHUNK*N)
seen=set()
for t in T.values():
    for m in t.get("MODF",[]):
        if m[1] in seen: continue
        seen.add(m[1]); name=t["MWMO"][t["MWID"][m[0]]]
        X=W.MID-m[4]; Y=W.MID-m[2]
        x,y=px(X,Y); d.ellipse([x-5,y-5,x+5,y+5],outline=(255,0,0)); d.text((x+6,y-6),name.split("\\")[-1][:-4],fill=(255,255,0))
for g in range(0,64*N,N*16): d.line([(g,0),(g,64*N)],fill=(60,60,60)); d.line([(0,g),(64*N,g)],fill=(60,60,60))
for X,Y,l in ((1540.4,1481.3,"AFLAG"),(916,1434,"HFLAG")):
    x,y=px(X,Y); d.text((x,y),l,fill=(0,255,255))
im.save("C:/Users/broki/AppData/Local/Temp/claude/s/566369691014/scratchpad/wsg/overview.png"); print("done",time.time()-t0)
