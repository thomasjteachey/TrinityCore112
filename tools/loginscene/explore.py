import sys, time, json, numpy as np
import wowdata as W, scene, bake, preview
OUT="C:/Users/broki/AppData/Local/Temp/claude/s/566369691014/scratchpad/wsg/"
t0=time.time()
tiles=[(x,y) for x in range(27,31) for y in range(27,31)]
T,batches=scene.load_scene("PVPZone03", tiles, interiors=True, spawns=True)
print("scene",len(batches),"batches", sum(len(b["pos"]) for b in batches),"verts", time.time()-t0)
draws=[]
N=64
for tk,t in T.items():
    atlas=np.zeros((16*N,16*N,3),np.float32); P=[];UV=[];I=[]; base=0
    for c in t["MCNK"]:
        atlas[c.iy*N:(c.iy+1)*N, c.ix*N:(c.ix+1)*N]=bake.bake_chunk(c,t["MTEX"],N)
        p,uv,idx=scene.chunk_mesh(c,1)
        uv=np.stack([(c.ix+uv[:,0])/16,(c.iy+uv[:,1])/16],1)
        P.append(p);UV.append(uv);I.append(idx+base); base+=len(p)
    P=np.vstack(P);UV=np.vstack(UV);I=np.vstack(I)
    draws.append({"pos":P,"nrm":np.zeros_like(P),"uv":UV,"idx":I,"blend":0,"unlit":True,"two_sided":True,
                  "texkey":"terrain%s"%(tk,),"texarr":atlas,"wrap":(False,False)})
for b in batches:
    d=dict(b); d["texkey"]=b["tex"]; draws.append(d)
print("prepared",time.time()-t0)
R=preview.Renderer()
cams=json.loads(sys.argv[1])
for i,c in enumerate(cams):
    R.render(draws,c["eye"],c["target"],(1280,720),c.get("fov",1.2),OUT+"cam_%s.png"%c.get("name",i))
print("rendered",time.time()-t0)
