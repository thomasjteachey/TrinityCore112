import re,sys
# story.py <log> [every n]: a line a side when what it is about changes
last={};t0=None
for block in open(sys.argv[1],errors='replace').read().split('\n@ ')[0:]:
    L=block.split('\n'); m=re.search(r'after (\d+) s',block); t=m[1] if m else '?'
    for side,name,ci in (('A','Alliance',0),('H','Horde',1)):
        plan=next((l for l in L if l.startswith(side+' plan')),''); com=next((l for l in L if l.startswith('commander %d '%ci)),'')
        gold=re.search(r': (\d+) \w+, \+([\d.]+)/s, (\d+)/(\d+)/(\d+)',com)
        g=[re.sub(r', \d+ s out.*','',l[2:]) for l in L if re.match(side+r' group',l)]
        b=[re.sub(r' at -.*?(, training.*)',r'\1',l[2:]) for l in L if re.match(side+r' (?!plan|group|hero|#)',l) and '%' in l]
        b=[re.sub(r', training 0','',x) for x in b]
        hero=next((l for l in L if l.startswith(side+' hero')),''); hl=re.search(r'level (\d)',hero)
        peons=sum(int(x) for x in re.findall(name+r', (\d+) peons',block))
        key=(re.sub(r'next raid.*?s','',plan),tuple(re.sub(r'\d+ of','',x) for x in g),tuple(re.sub(r'\d+%|stands in \d+ s|training \d','',x) for x in b))
        if last.get(side)!=key:
            last[side]=key
            print(t,side,'gold',gold and gold[1],'+'+(gold[2] if gold else '?'),'army','/'.join(gold.groups()[2:]) if gold else '','peons',peons,'hero',hl and hl[1],'|',plan[7:],'|',' ; '.join(g),'|',' ; '.join(b))
print(open(sys.argv[1],errors='replace').read().split('\n')[-2][:200])
