import collections, wowdata as W
tiles=[(x,y) for x in range(27,31) for y in range(27,31)]
T=W.load_terrain("PVPZone03", tiles)
cnt=collections.Counter(); seen=set(); wm={}
for t in T.values():
    for m in t.get("MDDF",[]):
        if m[1] in seen: continue
        seen.add(m[1]); cnt[t["MMDX"][t["MMID"][m[0]]]]+=1
    for m in t.get("MODF",[]):
        wm[m[1]]=t["MWMO"][t["MWID"][m[0]]]
tot=0
for n,k in cnt.most_common():
    m=W.read_m2(n); v=len(m["pos"]) if m else -1; tris=sum(len(p["tri"]) for p in m["parts"]) if m else 0
    tot+=v*k; print("%4d x %6d v %6d t  %s"%(k,v,tris,n))
print("doodad verts total",tot)
for u,n in wm.items():
    w=W.read_wmo(n); v=sum(len(g["verts"]) for g in w["groups"]); print("WMO",n,v,"verts",len(w["groups"]),"groups",len(w["doodads"]),"doodads")
