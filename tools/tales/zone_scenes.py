#!/usr/bin/env python3
# Plays the scenes that only happen in one zone to stand-ins, up to 24 at once, wherever those stand:
#   zone_scenes.py [scene | zone ...]       reads zone_scenes.json, made on the PC with zones.py --json
# Checks that every line was said by the one it belongs to, answers the questions (once yes, once no), and looks the cast over after.
import sys,re,time,subprocess,os,threading,json
H=os.path.expanduser('~'); T=H+'/wow/servers/'+os.environ.get('TALES_TREE','tc-talestest'); D=os.path.dirname(os.path.abspath(__file__)); RS=D+'/testrealm.sh'; LOG=T+'/logs/Server.log'
SC={s['key']:s for s in json.load(open(D+'/zone_scenes.json'))}
AT_ONCE=int(os.environ.get('AT_ONCE','24'))
lock=threading.Semaphore(4)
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
out=open(D+'/zone-result.txt','w'); pl=threading.Lock()
def say(*x):
    with pl: print(*x,file=out,flush=True); print(*x,flush=True)
def play(P,k,answer):
    S=SC[k]; pos=len(lines); a=cmd('tales aside %s %s near'%(k,P))
    if 'set out' not in a: return 'NOLAND '+a[:60],[]
    t0=time.time(); i=None; over=None; began=None; cast=[]; seen=pos; asked=None; answered=None; said=[]; tr=[]; whys=[]
    last=next((l for l in reversed(S['lines']) if l[3]==''),None)
    while time.time()-t0<(330 if i else 15) and not over:
        new=lines[seen:]; seen+=len(new)
        for t,l in new:
            m=re.search(r'Aside (\d+) \(([\w.]+)\) sets out for (\w+): (.*?)\.?$',l)
            if m and m[3]==P and m[2]==k and not i: i=m[1]; cast=m[4].split(', '); continue
            if not i: continue
            if 'Aside %s '%i in l or 'Aside %s:'%i in l:
                whys.append(l[-90:])
                if ' begins ' in l: began=t
                if ' says ' in l: tr.append('%5.1f  ANSWER %s'%(t-(began or t0),l[-20:]))
                if ' is over' in l: over=(t,l.split('is over: ')[1])
                continue
            for w,c in [(str(n),c) for n,c in enumerate(cast)]+sorted({(w,n) for w,n,_,_ in S['lines'] if n}):
                m=re.search(r'(?:^|\s)%s: (.*)$'%re.escape(c),l)
                if m: said.append((w,m[1])); tr.append('%5.1f  %s: %s'%(t-(began or t0),w,m[1])); break
        if S['ask'] and began and not answered:
            # the line that asks is the last one before the branches
            before=[l for l in S['lines']]; n=next((n for n,l in enumerate(before) if l[3]),len(before)); q=before[n-1]
            if any(w==q[0] and same(q[2],x) for w,x in said):
                time.sleep(2.5); answered=cmd('tales answer %s %s'%(P,S['ask'] if answer=='yes' else '66'))
        time.sleep(0.25)
    if not i: return 'FAIL never seen in '+LOG,tr
    if not over: return 'FAIL never over '+str(whys[-2:]),tr
    time.sleep(2.0)
    if not over[1].startswith('played out'): return ('NOLAND ' if not began else 'CUT ')+over[1],tr
    bad=[]
    for n,(w,c,text,br) in enumerate(S['lines']):
        if br and br!=answer:
            if not any(x==w and t==text for x,_,t,b in S['lines'] if not b or b==answer) and any(a==w and same(text,b) for a,b in said): bad.append('line %d of the other answer said'%n)
        elif not any(same(text,b) for a,b in said if a==w or c): bad.append('line %d unsaid: %s'%(n,text[:30]))
    if S['ask'] and not any('ANSWER' in x for x in tr): bad.append('no answer heard')
    for c in cast:
        x=cmd('tales look '+c)
        if 'alive' in x and ('emote 0' not in x or 'hidden' in x or not x.endswith('itself') or 'size 1.00' not in x): bad.append(x)
    took=over[0]-began; tr.append('took %.0f s'%took)
    if took>100: bad.append('long: %.0f s'%took)
    return ('FAIL '+'; '.join(bad)) if bad else 'ok %.0f s'%took,tr
def same(text,said):
    pat=re.sub(r'\\\{\w+\\\}|\{\w+\}','.+',re.escape(text).replace('\\{','{').replace('\\}','}'))
    return re.search('^'+pat+'$',said.strip()) is not None
def main():
    want=sys.argv[1:]; keys=[k for k in SC if not want or k in want or k.split('.')[0] in want]
    q=[(k,'yes') for k in keys]+[(k,'no') for k in keys if SC[k]['ask']]
    threading.Thread(target=tail,daemon=True).start(); cmd('tales person')
    names=subprocess.run([RS,'sql','characters'],input="SELECT name FROM characters WHERE online=1 AND level BETWEEN 16 AND 55 AND map IN (0,1) AND zone NOT IN (1519,1537,1637,1638,1497,1657,15) ORDER BY RAND() LIMIT 70;",capture_output=True,text=True).stdout.split()[1:]
    people=[]
    for n in names:
        if len(people)>=min(AT_ONCE,len(q)): break
        if 'stands in' in cmd('tales person '+n): people.append(n)
    say('stand-ins',len(people),'plays',len(q)); tries={}; ql=threading.Lock(); count={}
    def work(P):
        bads=0
        while bads<4:
            with ql:
                if not q: return
                k=q.pop(0)
            try: r,tr=play(P,*k)
            except Exception as e: r,tr='EXC %r'%e,[]
            say('=== %s %s [%s] %s'%(*k,P,r))
            with pl: [print('    ',x,file=out) for x in tr]; out.flush(); count[r.split()[0]]=count.get(r.split()[0],0)+1
            if r.startswith(('NOLAND','CUT')):
                bads+=1; tries[k]=tries.get(k,0)+1
                if tries[k]<5:
                    with ql: q.append(k)
                else: say('GAVE UP',k)
                time.sleep(5)
            else: bads=0
    th=[threading.Thread(target=work,args=(p,)) for p in people]; [t.start() for t in th]; [t.join() for t in th]
    say('left over',q); say('count',count); say('DONE')
main()
