#!/usr/bin/env python3
# Checks the scenes that only happen in one zone (custom_tales_zone_scenes_*.cpp) before they are compiled:
#   zones.py <facts.json.gz> <items.txt> [zone ...]     mistakes, and how long each scene takes
#   zones.py --list [zone ...]                          reads them out, one per line
#   zones.py --json <facts.json.gz>                     what zone_scenes.py needs to play them: lines, who says them, the answer wanted
# facts.json.gz comes from facts.py on the server (creatures, areas and objects by zone); items.txt is "entry name/class.level" per line.
import re,sys,glob,gzip,json,os,collections
ROOT=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','src','server','scripts','Custom')
INL=open(os.path.join(ROOT,'custom_tales_zones.inl'),encoding='utf8').read()
def table(fn):
    b=INL[INL.index(fn):]; b=b[:b.index('};')]; return set(re.findall(r'\{ "(\w+)",',b))
EMOTES,STATES,ANSWERS,PROPS=table('EmoteNamed(std'),table('StateNamed(std'),table('AnswerNamed(std'),table('PropNamed(std')|{'campfire'}
FX={'smoke','change','arrive','flash','lightning','boom','shot'}; SKY={'dim','doom','dusk','strange'}; TURN={'left','right','away','front'}
POSE={'stand','sit','kneel','sleep','dead'}
def scenes():
    for p in sorted(glob.glob(os.path.join(ROOT,'custom_tales_zone_scenes_*.cpp'))):
        t=open(p,encoding='utf8').read()
        for z,k,body in re.findall(r'\{ (\d+), "(\w+)", R"ZONE\((.*?)\)ZONE" \}',t,re.S):
            if len(body)>15800: print('TOO LONG for one literal:',k,len(body))
            cur=None
            for l in body.split('\n'):
                l=l.strip()
                if not l or l[0]=='#': continue
                if l[0]=='@':
                    if cur: yield cur
                    h=l[1:].split(); cur=dict(zone=z,zk=k,key=k+'.'+h[0],size=int(h[1]) if len(h)>1 and h[1].isdigit() else 0,opt=h[2:],cues=[])
                elif cur: cur['cues'].append(l)
                else: print('before any scene:',k,l)
            if cur: yield cur
SAY=re.compile(r'^([0-3a-f])(!?)((?: !?\w+)*) ?: ?(.*)$')
def main():
    a=sys.argv[1:]
    if a and a[0]=='--list':
        for s in scenes():
            if len(a)<2 or s['zk'] in a[1:]: print(s['key'],s['size'],*s['opt'],'|',' / '.join(c for c in s['cues'] if SAY.match(c)))
        return
    if a and a[0]=='--json':
        ct=json.load(gzip.open(a[1]))['ct']; E=''.join(open(p,encoding='utf8',errors='replace').read() for p in glob.glob(os.path.join(ROOT,'..','..','shared','SharedDefines.h')))
        ids=dict(re.findall(r'TEXT_EMOTE_(\w+)\s*=\s*(\d+)',E)); out=[]
        for s in scenes():
            names={}; br=''; lines=[]; ask=''; moved=set()
            for c in s['cues']:
                m=SAY.match(c); w=c.split()
                if m: lines.append([m[1],names.get(m[1],''),m[4],br])
                elif w[0]=='beast': names[w[1]]=ct[w[2]][1]
                elif w[0]=='ask': ask=ids[w[2].upper()] if len(w)>2 else 'yes'
                elif w[0] in('yes','no'): br=w[0]
                elif w[0]=='then': br=''
            out.append(dict(key=s['key'],size=s['size'],lines=lines,ask=ask))
        json.dump(out,sys.stdout); return
    d=json.load(gzip.open(a[0])); A,ct,gt,Z=d['A'],d['ct'],d['gt'],d['Z']
    items={}
    for l in open(a[1],encoding='utf8',errors='replace'):
        m=re.match(r'(\d+) (.*)/(\d+)\.(\d+)',l)
        if m: items[m[1]]=m[2]
    only=a[2:]; bad=0; seen=set(); per=collections.Counter(); asks=collections.Counter(); placed=collections.Counter(); verbs=collections.Counter(); texts=collections.Counter(); long=[]; foreign=[]
    for s in scenes():
        if only and s['zk'] not in only: continue
        err=[]; z=s['zone']; here=set(Z.get(z,{}).get('c',{})); n=s['size']; beasts={}; t=2300; best=0; br=None; base=0; spoke=set(); inask=False; asked=False
        if s['key'] in seen: err.append('name used twice')
        seen.add(s['key']); per[s['zk']]+=1
        if len(s['key'])>20: err.append('key over 20 letters')
        if not 1<=n<=4: err.append('cast of %d'%n)
        for o in s['opt']:
            if o in('a','h'): continue
            if o.startswith('at='):
                placed[s['zk']]+=1
                for x in o[3:].split(','):
                    r=x
                    while r in A and A[r][1]: r=str(A[r][1])
                    if x not in A: err.append('no area '+x)
                    elif r!=z: err.append('area %s %s is not in this zone'%(x,A[x][2]))
            else: err.append('option '+o)
        def who(w,b=True): return w in('*','you') or (w.isdigit() and int(w)<n) or (b and w in beasts)
        for c in s['cues']:
            m=SAY.match(c)
            if m:
                w,sh,g,tx=m.groups()
                if not who(w): err.append('who is %s: %s'%(w,c))
                spoke.add(w)
                for x in g.split():
                    if x.strip('!') not in EMOTES|{'you',''}: err.append('gesture '+x)
                if not tx: err.append('empty line')
                if len(tx)>200: err.append('line of %d letters: %s'%(len(tx),tx[:40]))
                if not tx.isascii(): err.append('not ASCII: '+tx)
                for k in re.findall(r'\{.*?\}',tx):
                    if k not in('{0}','{1}','{2}','{3}','{name}','{NAME}','{race}','{class}','{level}','{zone}'): err.append('token '+k)
                    elif k[1].isdigit() and int(k[1])>=n: err.append('token '+k)
                if tx[:1].islower() or (tx.islower() and tx[0] not in '{.'): err.append('small letter: '+tx)
                texts[tx]+=len(tx)>14; t+=min(7000,max(1800,1300+len(tx)*42)); continue
            p=c.split(); v=p[0]; p=p[1:]; verbs[v]+=1; ok=True
            num=lambda x: re.match(r'^-?\d+(\.\d+)?$',x) is not None
            try:
                if v=='as': ok=who(p[0],False) and p[1] in ct and len(p)<4; 
                elif v=='size': ok=who(p[0]) and num(p[1])
                elif v in('off','hide','show','draw','sheathe','ghost','kill','gone'): ok=who(p[0]) and len(p)==1
                elif v=='prop': ok=(p[0] in PROPS or p[0] in gt) and num(p[1]) and num(p[2])
                elif v=='beast':
                    ok=p[0] in 'abcdef' and p[1] in ct and num(p[2]) and num(p[3]) and all(x in TURN or num(x) for x in p[4:])
                    if ok:
                        beasts[p[0]]=ct[p[1]][1]
                        if p[1] not in here: foreign.append('%s: %s %s'%(s['key'],p[1],ct[p[1]][1]))
                elif v in('go','run'): ok=who(p[0]) and num(p[1]) and num(p[2]) and (len(p)<4 or p[3] in TURN)
                elif v=='look': ok=who(p[0]) and (p[1] in TURN or who(p[1]))
                elif v=='pose': ok=who(p[0]) and p[1] in POSE
                elif v=='do': ok=who(p[0]) and p[1] in EMOTES
                elif v=='keep': ok=who(p[0]) and p[1] in STATES
                elif v=='wait': ok=0<int(p[0])<=15000; t+=int(p[0])
                elif v=='brawl': ok=who(p[0]) and who(p[1]) and int(p[2])<=15; t+=int(p[2])*1000+900
                elif v=='hit': ok=who(p[0]) and who(p[1])
                elif v=='fling': ok=who(p[0]) and num(p[1]) and num(p[2]) and (len(p)<4 or num(p[3]))
                elif v=='fx': ok=who(p[0]) and p[1] in FX
                elif v=='sky': ok=p[0] in SKY and num(p[1])
                elif v=='give':
                    ok=p[0] in items
                    if ok and ' '.join(p[1:])!=items[p[0]]: err.append('item %s is %s'%(p[0],items[p[0]]))
                    if br is None: err.append('gives without being asked')
                elif v=='coins': ok=int(p[0])<=500
                elif v=='ask':
                    ok=5<=int(p[0])<=40 and (len(p)<2 or p[1] in ANSWERS)
                    if asked: err.append('asks twice')
                    asked=True; asks[s['zk']]+=1; base=t; best=0
                elif v in('yes','no','then'):
                    if not asked: err.append(v+' without ask')
                    if v!='yes': best=max(best,t)
                    t=best if v=='then' else base; br=None if v=='then' else v
                else: ok=False
            except (IndexError,ValueError): ok=False
            if not ok: err.append('cannot read: '+c)
        t=max(t,best)
        if asked and not any(c=='yes' for c in s['cues']): err.append('ask without yes')
        if t>95000: err.append('takes %d s'%(t//1000))
        if t<11000: err.append('over in %d s'%(t//1000))
        for i in range(n):
            if str(i) not in spoke and not any(re.search(r'\b%d\b'%i,c) for c in s['cues'] if not SAY.match(c)): err.append('%d does nothing'%i)
        if sum(1 for c in s['cues'] if SAY.match(c))<3: err.append('fewer than three lines')
        long.append(t)
        if err: bad+=1; print(s['key'],'\n   ','\n    '.join(err))
    for k,c in texts.items():
        if c>1: print('said twice:',k)
    print('%d scenes, %d with mistakes, %d asks, %d bound to a place, %.0f s on average'%(len(seen),bad,sum(asks.values()),sum(placed.values()),sum(long)/max(1,len(long))/1000))
    print('not ten:',{k:v for k,v in per.items() if v!=10} or 'none','| no question in:',[k for k in per if not asks[k]],'| no place in:',[k for k in per if not placed[k]])
    if foreign: print('creatures from elsewhere:',len(foreign)); print('   ','; '.join(foreign))
    return 1 if bad else 0
sys.exit(main())
