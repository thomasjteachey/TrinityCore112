#!/usr/bin/env python3
# A time slip without a client: on the private tales realm (tools/tales/testrealm.sh) with bots standing in for people.
# Needs world.sql and a game_tele row "slipspot" there. Prints what was said and when, and who went over and came back.
import re,time,subprocess,os,threading
H=os.path.expanduser('~'); T=H+'/wow/servers/tc-talestest'; RS=H+'/wow/tools/tales-setup/testrealm.sh'
LOG=T+'/logs/Server.log'
if not os.path.exists(LOG): LOG=subprocess.run("ls -t %s/logs/Server*.log %s/bin/Server.log 2>/dev/null|head -1"%(T,T),shell=True,capture_output=True,text=True).stdout.strip()
lines=[]
def cmd(c): return subprocess.run([RS,'cmd',c],capture_output=True,text=True).stdout.strip()
def sql(q): return subprocess.run([RS,'sql','characters'],input=q,capture_output=True,text=True).stdout.split()[1:]
def tail():
    f=open(LOG,errors='replace'); f.seek(0,2); buf=''
    while True:
        c=f.read()
        if not c: time.sleep(0.05); continue
        buf+=c; *ls,buf=buf.split('\n'); t=time.time(); lines.extend((t,l) for l in ls)
threading.Thread(target=tail,daemon=True).start()
def begin(who):
    # a stand-in that came from another map takes a while to arrive, and may have wandered off since
    for n in range(12):
        got=cmd('timeslip start hillsbrad '+who)
        if 'Not now' in got: time.sleep(5); continue           # the one before still has somebody standing about
        if 'Be within' not in got: return got or '(begun)'
        cmd('tele name %s slipspot'%who); time.sleep(4)
    return who+' never got there'
def run(title,who,seconds,acts,others=()):
    print('=====',title,flush=True)
    for x in others: cmd('tele name %s slipspot'%x); time.sleep(4)
    pos=len(lines); print(begin(who)); t0=time.time()
    acts=list(acts)
    while time.time()-t0<seconds:
        if acts and time.time()-t0>acts[0][0]:
            c=acts.pop(0)[1]; print('%6.1f  > %s: %s'%(time.time()-t0,c,cmd(c).replace('\n',' | ')),flush=True)
        for t,l in lines[pos:]:
            if re.search('Slip |Skarloc|Pell|Hale|Forty|light [0-9]+, music|ERROR|Camp Guard',l): print('%6.1f  %s'%(t-t0,re.sub(r'^\S+ \S+ ','',l)[:230]),flush=True)
        pos=len(lines); time.sleep(0.1)
    print(cmd('timeslip status')); print(cmd('mood list'),flush=True)
cmd('tales person')
names=sql("SELECT name FROM characters WHERE online=1 AND level BETWEEN 18 AND 55 ORDER BY RAND() LIMIT 30;")
orcs=sql("SELECT name FROM characters WHERE online=1 AND race=2 AND level>17 ORDER BY RAND() LIMIT 3;"); dead=sql("SELECT name FROM characters WHERE online=1 AND race=5 AND level>17 ORDER BY RAND() LIMIT 3;")
def bring(ns,n):
    got=[]
    for x in ns:
        if len(got)==n: break
        cmd('tele name %s slipspot'%x); time.sleep(3)
        if 'stands in' in cmd('tales person '+x): got.append(x)
    return got
people=bring(orcs,1)+bring(dead,1)+bring(names,2); print('stand-ins',people)
a,b,c,d=(people+people)[:4]
run('silence, and one of two is sent out of it',a,int(os.environ.get('FIRST','125')),[(6,'timeslip start hillsbrad '+d),(9,'timeslip status'),(30,'tele name %s stormwind'%d)],[d])
if 'FIRST' in os.environ: raise SystemExit      # only the one with two people
run('an answer',b,125,[(30,'timeslip answer %s I am looking for the inn.'%b)])
run('struck',c,45,[(15,'timeslip strike '+c)])
run('stopped',a,12,[(8,'timeslip stop')])
