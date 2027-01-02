#!/usr/bin/env python3
# Plays the strangers to stand-ins, eight at once. drive.py [filter ...]
import sys,re,time,subprocess,os,threading
H=os.path.expanduser('~'); T=H+'/wow/servers/tc-talestest'; RS=H+'/wow/tools/tales-setup/testrealm.sh'
LOG=T+'/logs/Server.log'
if not os.path.exists(LOG): LOG=subprocess.run("ls -t %s/logs/Server*.log %s/bin/Server.log 2>/dev/null|head -1"%(T,T),shell=True,capture_output=True,text=True).stdout.strip()
lock=threading.Lock()
def cmd(c):
    with lock: return subprocess.run([RS,'cmd',c],capture_output=True,text=True).stdout.strip()
BOW,SAL,KNE,ROAR,FLEX,CHEER,WAVE,POINT=17,78,59,75,41,21,101,72
MOVES={'Bow. So.':BOW,'Salute. Yes':SAL,'Kneel. Hurts':KNE,'Roar! From':ROAR,'Flex. Small':FLEX,'Cheer. For':CHEER,'Wave. To':WAVE}
def a(x): return ('answer',x)
def st(x): return ('step',x)
PLEA='RUN!|Will you come|Would you\\?'; GO=(PLEA,a('yes'),1); FOLLOW=('Keep up|come ON',('follow',0),0)
# tale, name, [(snippet, action, needs asking)], [snippets that must be said], looks
V=[
('crate','nod',[('Nod if',a('yes'),1)],['I KNEW it']),
('crate','over',[('Nod if',a('over'),1),('Who won?',a('yes'),1)],['Say that again','Was it us?']),
('crate','overno',[('Nod if',a('no'),1),('in charge|those words',a('over'),1),('Who won?',a('no'),1)],['Nobody knows']),
('crate','struck',[('Nod if',('strike',30),1)],['are fighting']),
('kingpin','hello',[('little friend!',a('hello'),1)],['they scream|They scream','first']),
('kingpin','nods',[('little friend!',a('yes'),1),("say HELLO",a('yes'),1)],['are fighting|He won']),
('standoff','draw',[('My arm',a('draw'),1)],['Am I dead','ANYBODY load','third']),
('standoff','middle',[('My arm',st('spot'),1)],['Arms down','my shoulder']),
('standoff','sneeze',[],['AH\\.\\.\\.','Am I dead']),
('quickdraw','quick',[('the stomach',a('yes'),1),('DRAW!',a(str(POINT)),0)],['through the HAT']),
('quickdraw','early',[('the stomach',a('yes'),1),('Steady, now',a(str(POINT)),0)],["hadn't SAID"]),
('quickdraw','slow',[('the stomach',a('yes'),1)],['You\'re dead']),
('wiseguys','laugh2',[('that.s my MOTHER',a('mock'),1),('laugh at my MOTHER',a('mock'),1)],['so funny','I HAD you']),
('wiseguys','fold',[('that.s my MOTHER',a('mock'),1),('laugh at my MOTHER',a('yes'),1)],['all quiet']),
('father','yes',[('I am your father',a('yes'),1)],['NODDING','birthdays']),
('father','no',[('I am your father',a('no'),1),('Search your',a('no'),1)],['NEXT Tuesday']),
('protector','come',[('Come with me',st('goal'),1)],['standing there','One\\.','pockets']),
('protector','stay',[('Come with me',None,1)],['wrong Thursday']),
('flesh','fight',[('if you dare',a('yes'),1),('[Hh]ave at you|HAVE AT YOU',('strike',200),0),('A scratch',('strike',200),0),('flesh wound',('strike',200),0),('bite your KNEES',('strike',200),0)],['A scratch','flesh wound','KNEES','draw']),
('agents','yes3',[('marsh gas',a('yes'),1),('have we done this',a('yes'),1),('have we done this',a('yes'),1)],['little light','Three times']),
('agents','no',[('marsh gas',a('no'),1)],['in the road','turnips']),
('agents','gas',[('marsh gas',a('hello'),1)],['Zaphriel','TALK']),
('trophy','bow',[('trophy\\.',a(str(BOW)),1)],['Talk quietly','ladle','RUN!','Manners|trophy','writes to']),
('trophy','fight',[('trophy\\.',a('threat'),1)],['are fighting|Not in season']),
('sisters','play',[('Come and play',st('spot'),1),('Not there',st('spot'),1),('only have to nod',a('yes'),1)],['Not there','close twice','No looking','Found you']),
('sisters','no',[('Come and play',a('no'),1)],['only two of us']),
('sisters','struck',[('Come and play',('strike',30),1)],['are fighting']),
('wits','left',[('or RIGHT',a('left'),1)],['SWITCHED','HA HA|Ha\\?','writes to|INCONCEIVABLE']),
('wits','right',[('or RIGHT',a('yes'),1),("isn't a cup",a('right'),1)],['SWITCHED','writes to|INCONCEIVABLE']),
('wits','both',[('or RIGHT',a('both'),1)],['third answer']),
('pills','red',[('how deep',a('red'),1)],["Don't blink",'no spoon']),
('pills','blue',[('how deep',a('blue'),1)],['some boars','CHANGED']),
('master','right',[('Nod\\.',a('yes'),1)]+[('@move',a('right'),1)]*3,['Not terrible','Breakfast']),
('master','wrong',[('Nod\\.',a('yes'),1)]+[('@move',a('wrong'),1)]*3,['your feet','do not, you did']),
('race','win',[('Nod, if',a('yes'),1),('GO!',st('goal'),1)],['by an inch','Winner takes']),
('race','lose',[('Nod, if',a('yes'),1)],['by an inch','behind it']),
('race','early',[('Nod, if',a('yes'),1),('Three\\.',st('goal'),0)],['whole WORD']),
('race','horse',[('Nod, if',a('yes'),1),('GO!',st('mount'),1)],['EIGHTY-EIGHT']),
('favour','serial',[('it.s yours',a('yes'),1),('about my cat',a('lovely'),1)],['in a book','square']),
('favour','unkind',[('it.s yours',a('yes'),1),('about my cat',a('no'),1)],['in a book','are fighting|THREAT']),
('favour','no',[('it.s yours',a('no'),1)],['worked that out']),
('gentleman','serial',[('write it down',a('yes'),1),('Ought somebody',a('no'),1)],['generally do','ends at a well','very nicely','spell it','writes to']),
('gentleman','last',[],['very nicely','spell it','writes to']),
('wagon','trap.hit',[GO,FOLLOW,('are fighting',('strike',200),0),('dies',('strike',200),0),('dies',('strike',200),0)],['Hurry|this way!|FAR|LOOKING|wait for you','under here|leave me here','ants|miracle','are fighting','only do the running','has the purse']),
('wagon','trap.caught',[GO,FOLLOW,('like a twig|Seven years|apples',a('liar'),0)],['write it down|BOTHER','are fighting']),
('wagon','trap.doubt',[GO,FOLLOW,('unlucky with|glad to see|the arm I',a('373'),0)],['write it down|BOTHER','are fighting']),
('wagon','trap.struck',[GO,FOLLOW,('like a twig|Seven years|apples',('strike',30),0),('are fighting',('wait',18),0)],['GUESSED','are fighting']),
('wagon','trap.threat',[(PLEA,a('threat'),1)],['write it down|BOTHER','are fighting']),
('wagon','trap.left',[GO],['LOOKING|this way!|FAR|wait for you','You SAID']),
('wagon','trap.no',[(PLEA,a('no'),1)],['Somebody else, then']),
('wagon','honest.lift',[GO,FOLLOW,('got hold of it',a('yes'),1)],['wanted looking|Buttercup|Forty stone','stitch|breath|a minute','HEAVE','my FOOT|came back','Nine']),
('wagon','honest.alone',[GO,FOLLOW,('got hold of it',a('no'),1)],['do it myself']),
('wagon','honest.accused',[GO,FOLLOW,('wanted looking|Buttercup|Forty stone',a('liar'),0),('make it UP',a('trap'),0)],['make it UP','You SAID']),
('wagon','honest.killed',[GO,FOLLOW,('wanted looking|Buttercup|Forty stone',('strike',200),0)],['somebody under','will remember','writes to']),
('wagon','honest.near',[GO,FOLLOW,('got hold of it',('strike',200),1)],['somebody under','will remember','What have you DONE']),
('blooddebt','after',[],['I was UNDER it']),
('wagon','trap.pays',[GO,FOLLOW,('hand it over',a('yes'),1)],['hand it over','pays them|MY BOOT|my boot']),
('wagon','trap.refuses',[GO,FOLLOW,('hand it over',a('no'),1)],['Leg it']),
('wagon','trap.bolts',[GO,FOLLOW,('like a twig|Seven years|apples',a('liar'),0)],['have the PURSE|Have the PURSE','has the purse']),
('wagon','trap.idle',[GO,FOLLOW],['are fighting']),      # how long somebody lasts who does nothing about it
('wagon','trap.idleroad',[GO,FOLLOW,('like a twig|Seven years|apples',('strike',1),0)],['are fighting']),
('blooddebt','idle',[],['are fighting| attacks ']),               # and the same for the two that are a fair fight
('gentleman','killed',[('write it down',('strike',200),1)],['dies|are fighting','writes to']),
]
PEACE={'trap.pays','trap.refuses','trap.bolts'}     # played only when asked for by name, with their War Mode off
IDLE={'trap.idle','trap.idleroad','idle'}              # by name too, 4 of each, and a blow is a whole blow
ALONE=PEACE|IDLE|{'after'}                               # and a debt, for somebody honest.killed was played to
REP={'favour':2,'gentleman':3}
lines=[]   # (time,text)
def tail():
    f=open(LOG,errors='replace'); f.seek(0,2); buf=''
    while True:
        c=f.read()
        if not c: time.sleep(0.05); continue
        buf+=c
        *ls,buf=buf.split('\n')
        for l in ls: lines.append((time.time(),l))
status={}
def poll():
    while True:
        try:
            d={}
            for m in re.finditer(r'(\d+) (\w+) for (\w+), (\w+(?: in)?): (.*)',cmd('tales status')): d[m[3]]=(m[1],m[2],m[4],m[5])
            status.clear(); status.update(d)
        except Exception as e: print('poll',e)
        time.sleep(0.8)
out=open(H+'/wow/tools/tales-setup/result.txt','w')
plock=threading.Lock()
def say(*x):
    with plock: print(*x,file=out,flush=True); print(*x,flush=True)
def play(P,v):
    tale,name,steps,must=v; rep=REP.get(tale,1) if name in('serial','unkind') else 1
    rep=2 if name=='unkind' else rep
    todo=list(steps); got=[]; trace=[]; bad=[]; i0=len(lines); force=0
    for r in range(rep):
        tries=0
        while True:
            pos=len(lines); ans=cmd('tales force %s %s %s%s'%(tale,P,'far' if os.environ.get('FAR') else 'near',' '+name.split('.')[0] if tale=='wagon' else ''))
            if 'set out' in ans:
                t0=time.time(); tid=None
                while time.time()-t0<8 and not tid:
                    for _,l in lines[pos:]:
                        m=re.search(r'Tale (\d+) \((\w+)\) sets out for (\w+): (.*?)\.?$',l)
                        if m and m[3]==P: tid=m[1]; cast=[re.sub(r' \(.*','',c).strip() for c in m[4].split(',')]
                    time.sleep(0.1)
                if not tid: return 'NOSTART','',trace
                # begun?
                t0=time.time(); ok=None
                while ok is None and time.time()-t0<170:
                    for _,l in lines[pos:]:
                        if 'Tale %s ('%tid in l:
                            if 'begins for' in l: ok=True
                            elif ' is over' in l or 'could not reach' in l: ok=False; why=l
                    time.sleep(0.1)
                if ok: break
                trace.append('landing: '+(why if ok is False else 'timeout')[-160:])
            else: trace.append(ans)
            tries+=1
            if tries>=(28 if r else 3): return 'NOLAND','',trace
            time.sleep(10 if r else 3)
        seen=pos; t0=time.time(); looked=False; over=None; used=pos; pend=None; movetxt=None; follow=0
        while time.time()-t0<(330 if tale=='wagon' else 170) and not over:
            n=len(lines)
            for k in range(seen,n):
                l=lines[k][1]; who=l.split(': ',1)[0].split(' ')[-1]
                mine=who in cast and ': ' in l or 'Tale %s ('%tid in l or ('writes to '+P) in l
                if not mine: continue
                trace.append(re.sub(r'^\S+ \S+ ','',l)[:150]); got.append(l)
                for mv in MOVES:
                    if mv in l: movetxt=mv
                if 'Tale %s ('%tid in l and ' is over' in l: over=l
                if todo and pend is None and not over:
                    pat=todo[0][0]
                    if (movetxt and pat=='@move' and movetxt in l) or (pat!='@move' and re.search(pat,l)): pend=todo.pop(0)
            seen=n
            asking=status.get(P,('','','',''))[2]=='asking' and status[P][0]==tid
            if asking and not looked:
                looked=True
                lk=[cmd('tales look '+c) for c in cast]; trace.append('LOOK '+' | '.join(lk))
                if tale not in('wagon','blooddebt') and not all('in costume' in x for x in (lk[3:] if tale=='trophy' else lk)): bad.append('not in costume')
            if follow and not over and time.time()-follow>1.2:
                follow=time.time(); txt=got[-1] if got else ''
                if re.search('are fighting|on three|got hold|ants|miracle|hand it over',' '.join(got)): follow=0
                elif re.search("LOOKING|this way! *$|FAR|wait for you",' '.join(got)): cmd('tales step %s lead'%P)
            if pend and (asking or not pend[2]):
                act=pend[1]; pend=None
                if act:
                    kind,x=act
                    if kind=='follow': follow=time.time(); trace.append('> follows once it has waited'); continue
                    if kind=='wait': time.sleep(x); trace.append('STATUS '+str(status.get(P))); continue
                    if kind=='strike' and tale=='wagon': time.sleep(1.5)
                    if x=='right' and movetxt: x=str(MOVES[movetxt])
                    elif x=='wrong' and movetxt: x=str(WAVE if MOVES[movetxt]!=WAVE else BOW)
                    if kind=='strike' and tale=='flesh': time.sleep(1.8)
                    trace.append('> %s %s -> %s'%(kind,x,cmd('tales %s %s %s'%(kind,P,x))))
                    if kind=='answer': status.pop(P,None)
                # the next one may have been said already in the same breath
            time.sleep(0.05)
        if not over: bad.append('never ended: %s'%(status.get(P),)); cmd('tales stop') if False else None
        time.sleep(6)
        end=[cmd('tales look '+c) for c in cast]; trace.append('AFTER '+' | '.join(end))
        for x in end:
            if 'alive' in x and not x.endswith('itself'): bad.append('kept costume')
            m=re.search(r'model (\d+) \(own (\d+)\), size ([\d.]+), (\w+), (\w+), itself',x)
            if m and m[5]=='alive' and (m[4]!='seen'): bad.append('left hidden')
            if m and m[5]=='alive' and m[1]!=m[2]: trace.append('model differs (shape or sheep?)')
    txt='\n'.join(got)
    if name in IDLE:
        at={k:next((w for w,l in lines[i0:] if 'Tale %s ('%tid in l and re.search(k,l)),None) for k in('are fighting| attacks ','is dead')}
        trace.append('LASTED %s'%('%.1f s'%(at['is dead']-at['are fighting| attacks ']) if all(at.values()) else at))
        print(name,P,trace[-1],'against',len(cast),flush=True)
    for m in must:
        if not re.search(m,txt): bad.append('missing: '+m)
    if todo: bad.append('unused: %r'%(todo[0][0],))
    return ('FAIL '+'; '.join(bad)) if bad else 'ok','',trace
def main():
    want=sys.argv[1:]; q=[v for v in V if v[0]+'.'+v[1] in want or ((not want or v[0] in want) and v[1] not in ALONE)]
    if want==['gentleman.last']: q=q*8      # the right bot is free for one of them
    if len({v[1] in PEACE for v in q})>1: sys.exit('War Mode is off for every stand-in or for none: play '+', '.join(sorted(PEACE))+' in a run of their own')
    idle=any(v[1] in IDLE for v in q); q=q*4 if idle else q
    q.sort(key=lambda v:-(v[1] in('serial','unkind')))
    threading.Thread(target=tail,daemon=True).start(); threading.Thread(target=poll,daemon=True).start()
    cmd('tales person')
    names=subprocess.run([RS,'sql','characters'],input="SELECT name FROM characters WHERE online=1 AND level BETWEEN 18 AND 55 AND map IN (0,1) AND zone NOT IN (1519,1537,1637,1638,1497,1657,15) ORDER BY RAND() LIMIT 40;",capture_output=True,text=True).stdout.split()[1:]
    people=[]
    for n in names:
        if len(people)==8: break
        if 'stands in' in cmd('tales person '+n): people.append(n)
    peace=any(v[1] in PEACE for v in q)
    if ('win now' in cmd('tales strong'))==idle: cmd('tales strong')
    if ('not at war' in cmd('tales peaceful'))!=peace: cmd('tales peaceful')
    say('stand-ins',people,'scenes',len(q)); ql=threading.Lock()
    def work(P):
        fails=0
        while True:
            with ql:
                if not q: return
                v=q.pop(0)
            t=time.time()
            try: res,_,tr=play(P,v)
            except Exception as e: res,tr='EXC %r'%e,[]
            if res in('NOLAND','NOSTART') and v[-1:]!=('again',) :
                with ql:
                    if len(v)==4 and not getattr(work,v[0]+v[1],0)>=3: setattr(work,v[0]+v[1],getattr(work,v[0]+v[1],0)+1); q.append(v)
                fails+=1
            if v[1]=='honest.killed' and res=='ok':      # and whoever was under that wagon comes to see them
                with ql: q.insert(0,next(x for x in V if x[1]=='after')); mine=q.pop(0)
                for _ in range(4):      # once it has nothing else on: until then somebody else comes, about somebody else
                    time.sleep(20)
                    try: r2,_,tr2=play(P,mine)
                    except Exception as e: r2,tr2='EXC %r'%e,[]
                    if r2=='ok': break
                res+=', and after that '+r2; tr+=tr2
            say('=== %s.%s [%s, %.0f s] %s'%(v[0],v[1],P,time.time()-t,res)); 
            with plock: [print('    ',x,file=out) for x in tr]; out.flush()
            if fails>=3: say('%s stands in a bad place, leaves'%P); return
    th=[threading.Thread(target=work,args=(p,)) for p in people]; [x.start() for x in th]; [x.join() for x in th]
    say('left over',[v[:2] for v in q]); say('DONE')
main()
