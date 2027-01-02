import struct,os,sys,subprocess,collections,json
T=os.path.expanduser('~/wow/servers/tc-centurion')
def dbc(p):
    b=open(p,'rb').read(); _,n,f,r,s=struct.unpack('<4s4I',b[:20]); return [struct.unpack('<%dI'%f,b[20+i*r:20+i*r+4*f]) for i in range(n)],b[20+n*r:]
rows,st=dbc(T+'/data/dbc/AreaTable.dbc')
S=lambda o: st[o:st.index(b'\0',o)].decode('utf8','replace')
A={r[0]:(r[1],r[2],S(r[11]),r[4]) for r in rows}
def zone(a):
    while a in A and A[a][1]: a=A[a][1]
    return a
grids={}
def area(m,x,y):
    gx=32-x/533.33333; gy=32-y/533.33333; k=(m,int(gx),int(gy))
    if k not in grids:
        g=None
        for p in ('%03u%02u%02u.map'%k,):
            p=T+'/data/maps/'+p
            if os.path.exists(p):
                b=open(p,'rb').read(); off=struct.unpack('<I',b[12:16])[0]; _,fl,ga=struct.unpack('<4sHH',b[off:off+8])
                g=[ga]*256 if fl&1 else struct.unpack('<256H',b[off+8:off+520])
        grids[k]=g
    g=grids[k]
    return 0 if not g else g[(int(gx*16)&15)*16+(int(gy*16)&15)]
def q(sql):
    r=subprocess.run([os.path.expanduser('~/wq.sh'),'world'],input=sql,capture_output=True,text=True,errors='replace')
    if r.stderr.strip(): print(r.stderr[:500],file=sys.stderr)
    o=[[c.strip() for c in l[1:-1].split(' | ')] for l in r.stdout.split('\n') if l.startswith('|')]
    return o[1:]
if __name__=='__main__':
    ct={r[0]:r for r in q("SELECT t.entry,t.name,t.minlevel,t.maxlevel,t.faction,t.`type`,t.`rank`,t.npcflag,t.modelid1 FROM creature_template t;")}
    gt={r[0]:r for r in q("SELECT entry,name,type,displayId FROM gameobject_template;")}
    Z=collections.defaultdict(lambda:{'areas':collections.Counter(),'c':collections.Counter(),'g':collections.Counter(),'ca':collections.defaultdict(collections.Counter)})
    for e,m,x,y in q("SELECT id,map,position_x,position_y FROM creature WHERE map IN (0,1);"):
        a=area(int(m),float(x),float(y)); z=zone(a); d=Z[z]; d['areas'][a]+=1; d['c'][e]+=1; d['ca'][e][a]+=1
    for e,m,x,y in q("SELECT id,map,position_x,position_y FROM gameobject WHERE map IN (0,1);"):
        a=area(int(m),float(x),float(y)); Z[zone(a)]['g'][e]+=1
    json.dump({'A':A,'ct':ct,'gt':gt,'Z':{k:{'areas':v['areas'],'c':v['c'],'g':v['g'],'ca':{e:dict(c) for e,c in v['ca'].items()}} for k,v in Z.items()}},open('/tmp/zonefacts.json','w'))
    print(len(ct),len(gt),sorted((A[z][2],z,sum(v['c'].values())) for z,v in Z.items() if z in A))
