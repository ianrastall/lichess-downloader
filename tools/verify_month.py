"""Filters January 2013 without the program and compares. Usage: python tools/verify_month.py FOLDER, see HANDOFF.md."""
import re,sys,os
d=sys.argv[1]
def games(p):
    t=open(os.path.join(d,p),encoding='utf-8',newline='').read()
    return [g.strip() for g in re.split(r'(?m)^(?=\[Event )',t) if g.strip()]
def info(g):
    head,_,mv=g.partition('\n\n'); tags=dict(re.findall(r'(?m)^\[(\w+) "(.*)"\]$',head))
    mv=re.sub(r'\{[^}]*\}','',mv); toks=[t for t in mv.split() if not re.match(r'^(\d+\.+|1-0|0-1|1/2-1/2|\*)$',t)]
    ev=tags['Event'].lower().split(); tc=tags.get('TimeControl','-')
    clock=None if tc=='-' else int(tc.split('+')[0])+40*int(tc.split('+')[1])
    return dict(name_bullet=any(w in('bullet','ultrabullet') for w in ev),clock_bullet=clock is not None and clock<180,
        std='FEN' not in tags and tags.get('Variant','Standard')=='Standard',plies=len(toks),mate=bool(toks) and '#' in toks[-1],event=tags['Event'],tc=tc)
A=games('all.pgn'); I=[info(g) for g in A]; print(len(A),'games')
def cmp(label,keep,f):
    want={g for g,i in zip(A,I) if keep(i)}; got=games(f); gs=set(got)
    print(label,'separate script',len(want),'| program',len(got),'| missing',len(want-gs),'| extra',len(gs-want),'| same order',[g for g,i in zip(A,I) if keep(i)]==got)
n='name_bullet'
cmp('full filter:',lambda i:not i[n] and i['std'] and i['mate'] and 10<=(i['plies']+1)//2<=60,'lichess_db_standard_rated_2013-01_filtered.pgn')
cmp('no bullet:  ',lambda i:not i[n],'lichess_db_standard_rated_2013-01_filtered (2).pgn')
from collections import Counter
print('name and clock disagree:',Counter((i['event'],i['tc']) for i in I if i['name_bullet']!=i['clock_bullet']).most_common(5))
