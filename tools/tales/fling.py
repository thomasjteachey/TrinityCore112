#!/usr/bin/env python3
# Plays one scene and follows where its cast is, five times a second: fling.py <scene> <bot of the cast, by number>
import sys,re,time,subprocess,os,threading
H=os.path.expanduser('~'); T=H+'/wow/servers/'+os.environ.get('TALES_TREE','tc-talestest'); D=os.path.dirname(os.path.abspath(__file__)); RS=D+'/testrealm.sh'; LOG=T+'/logs/Server.log'
def cmd(c): return subprocess.run([RS,'cmd',c],capture_output=True,text=True).stdout.strip()
def sql(q): return subprocess.run([RS,'sql','characters'],input=q,capture_output=True,text=True).stdout.split('\n')[1:-1]
def one(k,w,P):
    f=open(LOG,errors='replace'); f.seek(0,2)
    if 'set out' not in cmd('tales aside %s %s near'%(k,P)): return None
    t0=time.time(); buf=''; i=None; cast=[]; began=None; tr=[]
    while time.time()-t0<200:
        buf+=f.read()
        if not i:
            m=re.search(r'Aside (\d+) \(%s\) sets out for %s: (.*?)\.?\n'%(re.escape(k),P),buf)
            if m: i=m[1]; cast=m[2].split(', ')
        if i and not began and re.search(r'Aside %s \(.* begins '%i,buf): began=time.time()
        if i and re.search(r'Aside %s \(.* is over'%i,buf): break
        if began:
            m=re.search(r'size ([\d.]+).* at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)',cmd('tales look '+cast[w]))
            if m: tr.append((time.time()-began,*[float(x) for x in m.groups()]))
        time.sleep(0.15)
    why=re.search(r'Aside %s \(.* is over: (.*)'%i,buf); out=[]; last=None
    for t,s,x,y,z in tr:
        if not last or abs(x-last[2])+abs(y-last[3])+abs(z-last[4])>0.3: out.append('%.1fs (%.1f %.1f %.1f)'%(t,x-tr[0][2],y-tr[0][3],z-tr[0][4])); last=(t,s,x,y,z)
    far=max((((b[2]-a[2])**2+(b[3]-a[3])**2)**.5/(b[0]-a[0]),b[0]) for a,b in zip(tr,tr[1:])) if len(tr)>1 else 0
    up=max(z for *_,z in tr)-tr[0][4] if tr else 0
    return '%s: %s; highest %.1f above the start; moves: %s'%(k,why and why[1],up,' '.join(out))
def main():
    names=[l for l in sql("SELECT name FROM characters WHERE online=1 AND level BETWEEN 16 AND 55 AND map IN (0,1) AND zone NOT IN (1519,1537,1637,1638,1497,1657,15) ORDER BY RAND() LIMIT 30;")]
    jobs=[a.split(':') for a in sys.argv[1:]]; th=[]; lock=threading.Lock()
    def work(k,w):
        for _ in range(5):
            with lock: P=names.pop(0)
            if 'stands in' not in cmd('tales person '+P): continue
            r=one(k,int(w),P)
            if r and ('played out' in r): print(r,flush=True); return
        print(k,'never played out',r)
    for k,w in jobs: th.append(threading.Thread(target=work,args=(k,w))); th[-1].start()
    [t.join() for t in th]
main()
