#!/usr/bin/env python3
# Plays the background scenes to stand-ins, eight at once: aside.py [near|far] [name ...]; 'name!' strikes the first of the cast
# mid-scene. Reads asides.txt: the kAsideLines rows of custom_tales_lines.cpp, cut out with grep '{ Aside::'.
import sys,re,time,subprocess,os,threading
H=os.path.expanduser('~'); T=H+'/wow/servers/tc-talestest'; D=H+'/wow/tools/tales-setup'; RS=D+'/testrealm.sh'; LOG=T+'/logs/Server.log'
SRC=open(D+'/asides.txt').read()
WORDS={}
for a,n,w,t in re.findall(r'\{ Aside::(\w+), (\d+), (\d+), "((?:[^"\\]|\\.)*)" \}',SRC): WORDS.setdefault(a.lower(),{})[int(n)]=(int(w),t)
lock=threading.Lock()
def cmd(c):
    with lock: return subprocess.run([RS,'cmd',c],capture_output=True,text=True).stdout.strip()
lines=[]
def tail():
    f=open(LOG,errors='replace'); f.seek(0,2); buf=''
    while True:
        c=f.read()
        if not c: time.sleep(0.05); continue
        buf+=c; *ls,buf=buf.split('\n')
        for l in ls: lines.append((time.time(),l))
out=open(D+'/asides-result.txt','w'); pl=threading.Lock()
def say(*x):
    with pl: print(*x,file=out,flush=True); print(*x,flush=True)
how=sys.argv[1] if len(sys.argv)>1 else 'near'; want=sys.argv[2:]
def play(P,k):
    hit=k.endswith('!'); k=k.rstrip('!'); hitdone=None
    pos=len(lines); a=cmd('tales aside %s %s%s'%(k,P,' near' if how=='near' else ''))
    if 'set out' not in a: return 'NOLAND '+a[:60],[]
    t0=time.time(); i=None; over=None; began=None
    while time.time()-t0<330 and not over:
        for t,l in lines[pos:]:
            m=re.search(r'Aside (\d+) \((\w+)\) sets out for (\w+): (.*?)\.?$',l)
            if m and m[3]==P and m[2]==k: i=m[1]; cast=m[4].split(', ')
            if i and 'Aside %s ('%i in l:
                if ' begins ' in l: began=t
                if ' is over' in l: over=(t,l.split('is over: ')[1])
        if hit and began and not hitdone and time.time()-began>6: hitat=time.time(); hitdone=cmd('tales strike %s 15'%P)
        time.sleep(0.2)
    if not over: return 'never over',[]
    time.sleep(1.5); bad=[]; said=[]; tr=[]
    for t,l in lines[pos:]:
        for w,c in enumerate(cast):
            if re.search(r'(^|\s)%s: '%c,l): said.append((w,l.split(c+': ',1)[1])); tr.append('%5.1f  %d: %s'%(t-(began or t0),w,said[-1][1]))
    if hit and hitdone:
        x=cmd('tales look '+cast[0]); tr+=['STRUCK '+hitdone,'OVER %s %.1f s after'%(over[1],over[0]-hitat),'LOOK '+x]
        good='strikes' in hitdone and 'blows' in over[1] and ('alive' not in x or (x.endswith('itself') and 'emote 0' in x and 'MISSING' not in x))
        time.sleep(4); y=cmd('tales look '+cast[0]); tr.append('THEN '+y); good=good and 'fighting' in x+y
        return ('ok struck' if good else 'FAIL struck'),tr
    if not over[1].startswith('played out'):
        return ('NOLAND ' if not began else 'CUT ')+over[1],tr
    for n,(w,text) in sorted(WORDS[k].items()):
        pat=re.sub(r'\\\{\w+\\\}|\{\w+\}','.+',re.escape(text).replace('\\{','{').replace('\\}','}'))
        if not any(a==w and re.search('^'+pat.split('\\n')[0],b) for a,b in said): bad.append('line %d unsaid'%n)
    for c in cast:
        x=cmd('tales look '+c)
        if 'alive' in x and ('MISSING' in x or 'emote 0' not in x or 'hidden' in x or not x.endswith('itself')): bad.append(x)
    tr.append('took %.0f s'%(over[0]-(began or t0)))
    return ('FAIL '+'; '.join(bad)) if bad else 'ok',tr
def main():
    q=[k for k in want] or list(WORDS)
    threading.Thread(target=tail,daemon=True).start(); cmd('tales person')
    names=subprocess.run([RS,'sql','characters'],input="SELECT name FROM characters WHERE online=1 AND level BETWEEN 18 AND 52 AND map IN (0,1) AND zone NOT IN (1519,1537,1637,1638,1497,1657,15) ORDER BY RAND() LIMIT 40;",capture_output=True,text=True).stdout.split()[1:]
    people=[]
    for n in names:
        if len(people)==8: break
        if 'stands in' in cmd('tales person '+n): people.append(n)
    say('stand-ins',people,'asides',len(q),how); tries={}; ql=threading.Lock()
    def work(P):
        bads=0
        while bads<3:
            with ql:
                if not q: return
                k=q.pop(0)
            try: r,tr=play(P,k)
            except Exception as e: r,tr='EXC %r'%e,[]
            say('=== %s [%s] %s'%(k,P,r)); 
            with pl: [print('    ',x,file=out) for x in tr]; out.flush()
            if r.startswith(('NOLAND','CUT')):
                bads+=1; tries[k]=tries.get(k,0)+1
                if tries[k]<4:
                    with ql: q.append(k)
            else: bads=0
    th=[threading.Thread(target=work,args=(p,)) for p in people]; [t.start() for t in th]; [t.join() for t in th]
    say('left over',q); say('DONE')
main()
