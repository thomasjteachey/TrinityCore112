#!/usr/bin/env python3
# The skies of the tales and the time slip, without a client: played to stand-ins, and read from the log whether each sky,
# music and look came on when it should and off again. sky.py [tale ...]; run through r2.sh with DRIVER=sky.py.
import sys,re,time,subprocess,os,threading
H=os.path.expanduser('~'); T=H+'/wow/servers/tc-talestest'; RS=H+'/wow/tools/tales-setup/testrealm.sh'
LOG=T+'/logs/Server.log'
if not os.path.exists(LOG): LOG=subprocess.run("ls -t %s/logs/Server*.log %s/bin/Server.log 2>/dev/null|head -1"%(T,T),shell=True,capture_output=True,text=True).stdout.strip()
lock=threading.Lock(); lines=[]; plock=threading.Lock(); out=open(H+'/wow/tools/tales-setup/sky-result.txt','w')
def cmd(c):
    with lock: return subprocess.run([RS,'cmd',c],capture_output=True,text=True).stdout.strip()
def say(*x):
    with plock: print(*x,file=out,flush=True); print(*x,flush=True)
def tail():
    f=open(LOG,errors='replace'); f.seek(0,2); buf=''
    while True:
        c=f.read()
        if not c: time.sleep(0.05); continue
        buf+=c; *ls,buf=buf.split('\n'); lines.extend(ls)
# tale: light and music it should have (None: none at all), and what is done to it: after so many seconds, this command
V={
 'whisperer':((584,5174),[(40,'tales answer %s threat')]), 'sisters':((584,5037),[(25,'tales answer %s no')]),
 'trophy':((0,6074),[(70,'tales answer %s 17'),(80,'tales answer %s 17'),(95,'tales strike %s 200')]), 'cultist':((643,6075),[(3,'tales strike %s 30')]),
 'laststand':((0,6262),[]), 'grave':((0,9781),[(12,'tales answer %s yes')]), 'funeral':((0,9780),[(30,'tales answer %s yes')]),
 'pills':((519,0),[(32,'tales answer %s red'),(38,'tales answer %s red'),(44,'tales answer %s red'),(50,'tales answer %s red')]),
 'camp':(None,[]), 'seer':(None,[(5,'tales strike %s 30')]), 'tomorrow':(None,[(20,'tales answer %s yes')]),
}
def play(P,tale):
    want,acts=V[tale]; pos=len(lines); a=cmd('tales force %s %s near'%(tale,P))
    if 'set out' not in a: return 'NOSTART '+a,[]
    tid=None; begun=0; t0=time.time(); over=None; acts=list(acts); trace=[]
    seen=pos
    while time.time()-t0<230 and not over:
        for l in lines[seen:]:
            m=re.search(r'Tale (\d+) \((\w+)\) sets out for (\w+)',l)
            if m and m[3]==P and not tid: tid=m[1]
            if tid and 'Tale %s ('%tid in l:
                trace.append(l[-150:])
                if 'begins for' in l: begun=time.time()
                if ' is over' in l: over=l
            if re.search(r'\b%s: light'%P,l): trace.append('SKY '+l[-130:])
        seen=len(lines)
        if begun and acts and time.time()-begun>acts[0][0]: trace.append('> '+cmd(acts.pop(0)[1]%P))
        time.sleep(0.1)
    time.sleep(1.5)
    mine=[l for l in lines[pos:] if re.search(r'\b%s: light'%P,l)]
    on=[l for l in mine if ' for ' in l]; off=[l for l in mine if 'taken off' in l]
    if not begun: return 'NOLAND',trace
    bad=[]
    if not over: bad.append('never ended')
    if want is None:
        if on: bad.append('has a sky')
    else:
        if not any('light %d, music %d,'%want in l for l in on): bad.append('no such sky')
        if len(on)!=len(off): bad.append('%d on, %d off'%(len(on),len(off)))
    return ('FAIL '+'; '.join(bad)) if bad else 'ok (%d on, %d off)'%(len(on),len(off)),trace
def main():
    q=sys.argv[1:] or list(V); threading.Thread(target=tail,daemon=True).start(); cmd('tales person')
    names=subprocess.run([RS,'sql','characters'],input="SELECT name FROM characters WHERE online=1 AND level BETWEEN 18 AND 55 AND map IN (0,1) AND zone NOT IN (1519,1537,1637,1638,1497,1657,15) ORDER BY RAND() LIMIT 40;",capture_output=True,text=True).stdout.split()[1:]
    people=[]
    for n in names:
        if len(people)==8: break
        if 'stands in' in cmd('tales person '+n): people.append(n)
    if 'win now' not in cmd('tales strong'): cmd('tales strong')
    say('stand-ins',people); tries={}
    def work(P):
        while q:
            with plock:
                if not q: return
                t=q.pop(0)
            r,tr=play(P,t)
            say('===',t,P,r)
            with plock: [print('    ',x,file=out,flush=True) for x in tr]
            tries[t]=tries.get(t,0)+1
            if r[:2]=='NO' and tries[t]<4: q.append(t); time.sleep(3)
    th=[threading.Thread(target=work,args=(p,)) for p in people]; [x.start() for x in th]; [x.join() for x in th]
    # What else takes one off: a stand-in who is sent elsewhere, and one who logs out.
    a,b=people[:2]
    for P,c in ((a,'tele name %s stormwind'),(b,'kick %s')):
        pos=len(lines); cmd('mood show %s 584 5174'%P); time.sleep(1); r=cmd(c%P); time.sleep(6)
        say('=== %s: %s -> %s'%(P,c,r)); [say('    ',l[-130:]) for l in lines[pos:] if P+': light' in l]
    say('left:',cmd('mood list')); say('DONE')
main()
