# survey.py: free places for the painter's pictures on the walls of the inns (src/server/scripts/Custom/custom_painter.cpp).
#
# Reads the inns' buildings with everything that stands in them from the client's own archives, and what the realm puts there from
# two lists, and looks for flat pieces of wall with nothing before them. The server's own collision data is no use for this: it knows
# neither bookshelves nor the paintings that hang there already.
#
#   survey.py sql <work folder>             writes creatures.sql and objects.sql for the inns in inns.txt; run both on a world
#                                           database and keep what mysql prints (a table) as creatures.txt and objects.txt
#   survey.py look <work folder> <n> <of>   every <of>th inn from <n> on, 0 based: several at once, each takes about a minute
#   survey.py write <work folder> <out.inl> [picks.json]    at most four places for every inn; picks: { "Goldshire": [1, 3] }
#
# inns.txt in the work folder (begin with the one beside this file): area|innkeeper|map|x|y|z, one for each line. Then look at every one of them in the client.
import sys,struct,math,json,glob,os,time
import numpy as np
ROOT=os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path[:0]=[ROOT+'/tools/violet_hold']
from storm_mpq import MPQArchive
P=sys.argv[2] if len(sys.argv)>3 or 'sql' in sys.argv else sys.exit('see the top of this file')
def chunks(d,p=0,end=None):
    end=len(d) if end is None else end
    while p+8<=end: z=struct.unpack_from('<I',d,p+4)[0]; yield d[p:p+4][::-1],p+8,z; p+=8+z
def strings(b):
    r,p={},0
    for one in b.split(b'\0'):
        if one: r[p]=one.decode('latin-1')
        p+=len(one)+1
    return r
def norm(p): p=p.lower().replace('/','\\'); return p[:p.rindex('.')]+'.m2' if p.endswith(('.mdx','.mdl')) else p
D='C:/Projects/Gamedev/wow/clients/centurion/Data'; DLL=r'C:/Projects/Gamedev/wow/tools/WDBX/x64/StormLib.dll'
def order():
    f=sorted(glob.glob(D+'/enUS/patch-enUS-?.MPQ'),reverse=True)+[D+'/enUS/patch-enUS.MPQ']
    f+=sorted(glob.glob(D+'/patch-?.MPQ'),reverse=True)+[D+'/patch.MPQ',D+'/lichking.MPQ',D+'/expansion.MPQ',D+'/common-2.MPQ',D+'/common.MPQ']
    return [x for x in f if os.path.exists(x)]
AR=[MPQArchive(f,stormlib=DLL) for f in order()]; CA={}
import ctypes
def one(a,n):
    h=ctypes.c_void_p()
    if not a.dll.SFileOpenFileEx(a.handle,n.encode(),0,ctypes.byref(h))&255 or not h.value: return None
    try:
        hi=ctypes.c_uint32(); z=a.dll.SFileGetFileSize(h,ctypes.byref(hi))
        if z>300<<20: return None
        b=ctypes.create_string_buffer(z or 1); g=ctypes.c_uint32(); return b.raw[:z] if a.dll.SFileReadFile(h,b,z,ctypes.byref(g),None)&255 and g.value==z else None
    finally: a.dll.SFileCloseFile(h)
def rd(n):
    n=n.replace('/','\\')
    if n.lower() not in CA:
        r=None
        for a in AR:
            r=one(a,n)
            if r is not None: break
        CA[n.lower()]=r
    return CA[n.lower()]
def m2box(n):
    n=norm(n); d=rd(n)
    if not d or d[:4]!=b'MD20' or struct.unpack_from('<I',d,0x3C)[0]==0: return None
    b=struct.unpack_from('<6f',d,0xA0); return np.array(b[:3]),np.array(b[3:])
def quat(x,y,z,w):
    n=math.sqrt(x*x+y*y+z*z+w*w) or 1; x,y,z,w=x/n,y/n,z/n,w/n
    return np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
def eul(a,b,c):   # Rz(a) Ry(b) Rx(c)
    ca,sa,cb,sb,cc,sc=math.cos(a),math.sin(a),math.cos(b),math.sin(b),math.cos(c),math.sin(c)
    return np.array([[ca,-sa,0],[sa,ca,0],[0,0,1]])@np.array([[cb,0,sb],[0,1,0],[-sb,0,cb]])@np.array([[1,0,0],[0,cc,-sc],[0,sc,cc]])
MID=32*533.33333; FL=np.diag([-1.,-1.,1.])
def place(pos,rot):
    r=[math.radians(v) for v in rot]
    return FL@eul(r[1],r[0],r[2]), np.array([MID-pos[2],MID-pos[0],pos[1]])
def obb(box,M,t,name):   # centre, half sizes along M's columns
    lo,hi=box; return (M@((lo+hi)/2)+t, M*((hi-lo)/2), name)
WM={}
def wmo(name):
    k=name.lower()
    if k in WM: return WM[k]
    d=rd(name); ch={c:(p,s) for c,p,s in chunks(d)}
    ng=struct.unpack_from('<I',d,ch[b'MOHD'][0]+4)[0]
    p,s=ch[b'MODN']; dn=strings(d[p:p+s]); p,s=ch[b'MODS']
    sets=[struct.unpack_from('<II',d,p+i*32+20) for i in range(s//32)]
    p,s=ch[b'MODD']; dd=[(struct.unpack_from('<I',d,p+i*40)[0]&0xFFFFFF,)+struct.unpack_from('<8f',d,p+i*40+4) for i in range(s//40)]
    p,s=ch[b'MOTX']; tx=strings(d[p:p+s]); p,s=ch[b'MOMT']; names=[tx.get(struct.unpack_from('<I',d,p+i*64+12)[0],'').upper() for i in range(s//64)]
    glass=np.array([any(w in n for w in('WINDOW','GLASS','DOOR','SHUTTER')) for n in names]+[False]*(256-len(names)))
    V,G=[],[]
    for g in range(ng):
        gd=rd(name[:-4]+'_%03d.wmo'%g)
        if not gd: continue
        for c,p,s in chunks(gd):
            if c==b'MOGP': sub={c2:(p2,s2) for c2,p2,s2 in chunks(gd,p+68,p+s)}; break
        v=np.frombuffer(gd,'<f4',sub[b'MOVT'][1]//4,sub[b'MOVT'][0]).reshape(-1,3); i=np.frombuffer(gd,'<u2',sub[b'MOVI'][1]//2,sub[b'MOVI'][0]).reshape(-1,3)
        m=np.frombuffer(gd,'u1',sub[b'MOPY'][1],sub[b'MOPY'][0]).reshape(-1,2)
        V.append(v[i[m[:,1]!=255]]); G.append(glass[m[:,1][m[:,1]!=255]])
    WM[k]=(np.concatenate(V).astype(np.float64),dn,sets,dd,np.concatenate(G),names); return WM[k]
NM={0:'Azeroth',1:'Kalimdor'}
def near(mp,c,R=32):
    global GLASS
    tris,boxes,seen,glass=[],[],set(),[]
    for dx in(-R,R):
        for dy in(-R,R):
            a,b=int((MID-(c[1]+dy))/533.33333),int((MID-(c[0]+dx))/533.33333)
            if (a,b) in seen: continue
            seen.add((a,b)); d=rd('World\\Maps\\%s\\%s_%d_%d.adt'%(NM[mp],NM[mp],a,b)); ch={k:(p,s) for k,p,s in chunks(d) if k!=b'MCNK'}
            def tab(n,i): p,s=ch[n]; st=strings(d[p:p+s]); q,z=ch[i]; return [st[o] for o in struct.unpack_from('<%dI'%(z//4),d,q)]
            wn,mn=tab(b'MWMO',b'MWID'),tab(b'MMDX',b'MMID')
            p,s=ch[b'MODF']
            for i in range(s//64):
                e=struct.unpack_from('<II3f3f6f4H',d,p+i*64)
                if ('w',e[1]) in seen: continue
                seen.add(('w',e[1])); M,t=place(e[2:5],e[5:8])
                if np.hypot(*(t-c)[:2])>400: continue
                T,dn,sets,dd,pane,_=wmo(wn[e[0]]); W=T@M.T+t
                k=(np.abs(W.min(1)+W.max(1)-2*c)/2<(W.max(1)-W.min(1))/2+[R,R,26]).all(1)
                if not k.any(): continue
                tris.append(W[k]); glass.append(pane[k])
                for st,n in [sets[0]]+([sets[e[15]]] if e[15] and e[15]<len(sets) else []):
                    for q in dd[st:st+n]:
                        pos=M@np.array(q[1:4])+t
                        if (np.abs(pos-c)>[R,R,12]).any(): continue
                        b=m2box(dn.get(q[0],''))
                        if b: boxes.append(obb(b,M@quat(*q[4:8])*q[8],pos,os.path.basename(dn[q[0]].replace('\\','/'))))
            p,s=ch[b'MDDF']
            for i in range(s//36):
                e=struct.unpack_from('<II3f3f2H',d,p+i*36)
                if ('m',e[1]) in seen: continue
                seen.add(('m',e[1])); M,t=place(e[2:5],e[5:8])
                if (np.abs(t-c)>[R,R,15]).any(): continue
                b=m2box(mn[e[0]])
                if b and np.linalg.norm(b[1]-b[0])*e[8]/1024<12: boxes.append(obb(b,M*(e[8]/1024),t,os.path.basename(mn[e[0]].replace('\\','/'))))
    GLASS=np.concatenate(glass) if glass else np.zeros(0,bool)
    return (np.concatenate(tris) if tris else np.zeros((0,3,3))),boxes
LAST=[None]
def cast(T,o,d,far):   # first hit distance and triangle per ray; only triangles around each batch of rays are tried
    o,d=np.atleast_2d(o),np.atleast_2d(d); best=np.full(len(o),far,float); who=np.full(len(o),-1)
    if LAST[0] is not T: LAST[:]=[T,T.min(1),T.max(1),T[:,1]-T[:,0],T[:,2]-T[:,0]]
    _,lo,hi,E1,E2=LAST
    for s in range(0,len(o),32):
        O,DD=o[s:s+32],d[s:s+32]; Z=O+DD*far; near=np.nonzero((lo<=np.maximum(O,Z).max(0)+.01).all(1)&(hi>=np.minimum(O,Z).min(0)-.01).all(1))[0]
        if not len(near): continue
        a,e1,e2=T[near,0],E1[near],E2[near]; O,DD=O[:,None],DD[:,None]; h=np.cross(DD,e2[None]); det=(e1*h).sum(2)
        with np.errstate(all='ignore'):
            f=1/det; q=O-a; u=f*(q*h).sum(2); r=np.cross(q,e1[None]); v=f*(DD*r).sum(2); t=f*(e2*r).sum(2)
            t=np.where((np.abs(det)>1e-9)&(u>=-1e-4)&(v>=-1e-4)&(u+v<=1.0001)&(t>1e-3),t,1e9)
        k=t.argmin(1); m=t[np.arange(len(k)),k]; ok=m<best[s:s+32]; best[s:s+32][ok]=m[ok]; who[s:s+32][ok]=near[k[ok]]
    return best,who
def meets(bx,c,ax,half):   # separating axes, two oriented boxes
    C,H,_=bx; A=[H[:,i]/(np.linalg.norm(H[:,i]) or 1) for i in range(3)]; ax=list(ax)
    for L in A+ax+[np.cross(p,q) for p in A for q in ax]:
        n=np.linalg.norm(L)
        if n<1e-6: continue
        if abs((C-c)@L)>np.abs(L@H).sum()+sum(abs(L@a)*h for a,h in zip(ax,half)): return False
    return True
def rows(f):
    for l in open(P+'/'+f,encoding='utf-8',errors='replace'):
        p=[x.strip() for x in l.strip().strip('|').split('|')]
        if p[0] in '01' and len(p)>4: yield p
def dbc():
    d=open(ROOT+'/centurion/dbc/GameObjectDisplayInfo.dbc','rb').read(); n,f,z,_=struct.unpack_from('<4I',d,4); sb=d[20+n*z:]; r={}
    for i in range(n):
        q=20+i*z; a=struct.unpack_from('<II',d,q); g=struct.unpack_from('<6f',d,q+48); r[a[0]]=(sb[a[1]:sb.index(b'\0',a[1])].decode(),g)
    return r
GD,NPC,GO={},[],[]
def load():
    global GD,NPC,GO
    GD=dbc()
    NPC=[(int(p[0]),np.array([float(v) for v in p[1:4]])) for p in rows('creatures.txt')]
    GO=[(int(p[0]),[float(v) for v in p[1:9]],int(p[9]),float(p[10]),p[11],int(p[12])) for p in rows('objects.txt')]
def gobox(g):
    _,v,di,sz,nm,ev=g; nm=('EVENT ' if ev else '')+nm; n,b=GD.get(di,('',None)); box=m2box(n) if n.lower().endswith(('mdx','m2')) else (np.array(b[:3]),np.array(b[3:])) if b else None
    if not box: return None
    M=quat(*v[4:8]) if any(v[4:8]) else eul(v[3],0,0); return obb(box,M*(sz or 1),np.array(v[:3]),nm)
W,UP=1.6,np.array([0,0,1.])
def frame(f): return np.array([math.cos(f),math.sin(f),0]),np.array([-math.sin(f),math.cos(f),0])
def between(bx,a,b):   # does a box stand between two points?
    C,H,_=bx; lo,hi=0.,1.
    for i in range(3):
        h=np.linalg.norm(H[:,i])
        if h<1e-6: return False
        u=H[:,i]/h; p,d=(a-C)@u,(b-a)@u
        if abs(d)<1e-9:
            if abs(p)>h: return False
            continue
        x,y=sorted(((-h-p)/d,(h-p)/d)); lo,hi=max(lo,x),min(hi,y)
        if lo>hi: return False
    return True
def check(T,boxes,npcs,c,f,W,up):   # None, or why not; with None the place is moved out to what stands out most of the wall behind it
    n,r=frame(f); hw=W/2+.18; k=W/1.6
    for xs,zs in (((-hw,0,hw),(-1.0*k,.78*k)),(np.linspace(-hw,hw,9),np.linspace(-1.0*k,.78*k,8))):
        o=c+n+np.array([[x,z] for x in xs for z in zs])@np.array([r,UP]); d,w=cast(T,o,np.broadcast_to(-n,o.shape),1.6)
        if np.abs(d-1.0).max()>.05: return 'wall %.2f..%.2f'%(d.min(),d.max())
        if GLASS[w[w>=0]].any(): return 'window'
    for b in boxes:
        if meets(b,c+n*.35-UP*.1,(n,r,UP),(.33,hw,.88*k)): return 'furniture '+b[2]
    for p in npcs:
        q=p-c; u=q@n
        if -.3<u<1.3 and abs(q@r)<1.2 and -3.2<q[2]<0: return 'somebody stands there'
    stand=np.array([c+n*a for a in (1.,1.7,2.3)]); z,_=cast(T,stand,np.tile(-UP,(3,1)),4)
    if np.abs(z-up).max()>.35: return 'no floor before it'
    e=c+n*2.3+UP*(1.9-up)
    at=[c+n*.08+r*x+UP*y for x in (-hw,0,hw) for y in (-.9*k,0,.7*k)]; d,_=cast(T,np.tile(e,(9,1)),np.array([p-e for p in at]),1)
    if d.min()<1: return 'behind a wall'
    for b in boxes:
        if any(between(b,e,p) for p in at): return 'hidden by '+b[2]
    c+=n*(1-zs_min(T,c,n,r,hw,k))
    return None
def zs_min(T,c,n,r,hw,k):
    o=c+n+np.array([[x,z] for x in np.linspace(-hw,hw,13) for z in np.linspace(-1.0*k,.78*k,11)])@np.array([r,UP]); return cast(T,o,np.broadcast_to(-n,o.shape),1.6)[0].min()
def inns():
    return [[p[0],p[1],int(p[2]),np.array([float(v) for v in p[3:6]])] for p in (l.strip().split('|') for l in open(P+'/inns.txt',encoding='utf-8')) if len(p)>5]
def survey(mp,k):
    t1=time.time(); T,boxes=near(mp,k); boxes+=[b for b in (gobox(g) for g in GO if g[0]==mp and max(abs(g[1][0]-k[0]),abs(g[1][1]-k[1]))<32) if b]
    npcs=[p for m,p in NPC if m==mp and np.hypot(*(p-k)[:2])<32]
    if not len(T): return T,boxes,npcs,[],0
    # the rooms a visitor can walk from the innkeeper: cells 1.5 apart, joined where nothing is between them at chest height
    st=1.5; todo=[(0,0)]; cell={(0,0):k[2]}
    while todo:
        o,d,to=[],[],[]
        for a in todo:
            for s in((1,0),(-1,0),(0,1),(0,-1)):
                b=(a[0]+s[0],a[1]+s[1])
                if b not in cell and math.hypot(*b)*st<20: o.append([k[0]+a[0]*st,k[1]+a[1]*st,cell[a]+1.3]); d.append([s[0],s[1],0.]); to.append((b,cell[a]))
        todo=[]
        if not o: break
        o,d=np.array(o),np.array(d); h,_=cast(T,o,d,st); q=o+d*st; dn,_=cast(T,q,np.tile([0,0,-1.],(len(q),1)),3); up,_=cast(T,q,np.tile([0,0,1.],(len(q),1)),24)
        for i,(b,z) in enumerate(to):
            fl=q[i][2]-dn[i]
            if h[i]>=st and dn[i]<3 and up[i]<24 and abs(fl-k[2])<1.2 and abs(fl-z)<.7 and b not in cell: cell[b]=fl; todo.append(b)
    nn=np.cross(T[:,1]-T[:,0],T[:,2]-T[:,0]); nn/=np.linalg.norm(nn,axis=1)[:,None]+1e-12; out=[]
    calm=[b for b in boxes if not b[2].startswith('EVENT')]
    for bx,w_,dz in((boxes,1.6,2.1),(boxes,1.6,2.5),(boxes,1.3,2.2),(calm,1.6,2.1),(calm,1.3,2.2),(boxes,1.1,2.3)):
        if len(out)>=6: break
        o,d=[],[]
        for b,z in cell.items():
            for a in np.arange(32)*math.pi/16: o.append([k[0]+b[0]*st,k[1]+b[1]*st,z+dz]); d.append([math.cos(a),math.sin(a),0])
        o,d=np.array(o),np.array(d); h,w=cast(T,o,d,9); seen,res={},[]
        for i in np.nonzero(w>=0)[0]:
            n=nn[w[i]]*(1 if nn[w[i]]@d[i]<0 else -1)
            if abs(n[2])>.06: continue
            c=o[i]+d[i]*h[i]; f=math.atan2(n[1],n[0])%(2*math.pi); key=tuple(np.round(c/.4).astype(int)[:2])+(round(f*4),)
            if key in seen: continue
            seen[key]=1
            if check(T,bx,npcs,c,f,w_,dz) is None: fn,_=frame(f); dd,_=cast(T,np.array([c+fn*.2]),fn[None],12); res.append([*c,f,float(dd[0]),w_,int(bx is calm)])
        res.sort(key=lambda s:-min(s[4],6)+.25*np.hypot(s[0]-k[0],s[1]-k[1]))
        for s in res:
            if all(math.hypot(s[0]-t[0],s[1]-t[1])>(3.2 if math.cos(s[3]-t[3])>.9 else 1.6) for t in out): out.append(s)
    return T,boxes,npcs,out,len(cell)
def sql():
    at=lambda r:' OR '.join('(map=%d AND position_x BETWEEN %.0f AND %.0f AND position_y BETWEEN %.0f AND %.0f)'%(m,k[0]-r,k[0]+r,k[1]-r,k[1]+r) for _,_,m,k in inns())
    open(P+'/creatures.sql','w').write('SELECT map,position_x,position_y,position_z,id FROM creature WHERE '+at(35)+';\n')
    open(P+'/objects.sql','w').write('SELECT g.map,g.position_x,g.position_y,g.position_z,g.orientation,g.rotation0,g.rotation1,g.rotation2,g.rotation3,t.displayId,t.size,t.name,'
        '(SELECT COUNT(*) FROM game_event_gameobject e WHERE e.guid=g.guid AND e.eventEntry>0) ev FROM (SELECT * FROM gameobject WHERE '+at(35)+') g JOIN gameobject_template t ON t.entry=g.id;\n')
def look(part,of):
    load(); r=[]
    for area,who,mp,k in inns()[part::of]:
        t0=time.time(); T,boxes,npcs,sp,cells=survey(mp,k)
        print('%-22s %-28s %5d triangles %3d things %3d cells of floor %2d free %.0f s'%(area,who,len(T),len(boxes),cells,len(sp),time.time()-t0),flush=True)
        r.append([area,mp,[float(v) for v in k],[[float(v) for v in s] for s in sp]]); json.dump(r,open(P+'/spots_%d.json'%part,'w'))
def write(out,picks=None):
    found={r[0]:r for f in sorted(glob.glob(P+'/spots_*.json')) for r in json.load(open(f))}; n=0
    picks=json.load(open(picks)) if picks else {}
    text=["// Walls for the painter's pictures (custom_painter.cpp). Name, map, the innkeeper, and each spot: the middle of the canvas, which\n// way it faces, how wide it is. Found with tools/inn_walls/survey.py and looked at in the client.\n"]
    for area,_,mp,k in inns():
        spots=found.get(area,[0,0,0,[]])[3][:8]; spots=[spots[i-1] for i in picks.get(area,range(1,min(len(spots),4)+1))]
        if spots: n+=len(spots); text.append('{ "%s", %d, %.1ff, %.1ff, %.1ff, {\n'%(area,mp,*k)+''.join('    { %.2ff, %.2ff, %.2ff, %.4ff, %.2ff },\n'%(s[0],s[1],s[2],s[3],s[5]) for s in spots)+'} },\n')
    open(out,'w',encoding='utf-8',newline='\n').write(''.join(text)); print(n,'places in',len(text)-1,'inns')
if __name__=='__main__':
    if sys.argv[1]=='sql': sql()
    elif sys.argv[1]=='look': look(int(sys.argv[3]),int(sys.argv[4]))
    else: write(*sys.argv[3:5])
