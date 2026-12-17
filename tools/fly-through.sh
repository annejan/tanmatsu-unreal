#!/bin/bash
# fly-through.sh frames maps...: the camera visits the path nodes; prints heap, peak and work.
# S: a folder of the session with ug/ (game copy), home/, pics/ and heapcap.so (see badge/heapcap.c).
S=/tmp/claude-1000/s/433655144963/scratchpad; export HOME=$S/home BADGE_TOUR=1; n=$1; shift
for m in "$@"; do timeout -s KILL 60 env LD_PRELOAD=$S/heapcap.so /home/annejan/Projects/tanmatsu-unreal/build32/badge-unreal $S/ug $m $n $S/pics/t-$m- > $S/tour-$m.log 2>&1; r=$?
python3 -I - $m $r $S/tour-$m.log <<'P'
import sys,re
t=open(sys.argv[3],errors='replace').read()
pk=[float(x) for x in re.findall(r'peak ([\d.]+)',t)]; h=re.findall(r'HEAP (\S+) +([\d.]+)',t); fr=re.findall(r'tick ([\d.]+) M draw ([\d.]+)',t); w=[float(x) for x in re.findall(r'WORST ([\d.]+)',t)]; br=sum(float(x) for x in re.findall(r'([\d.]+) MB read',t))
hm=dict(h); avg=sum(float(a)+float(b) for a,b in fr)/max(1,len(fr))
print('%-12s exit %s map %s end %s peak %.1f | avg %.0f M worst %.0f M | read %.1f MB %s'%(sys.argv[1],sys.argv[2],hm.get('map'),h[-1][1] if h else '-',max(pk or [0]),avg,max(w or [0]),br,' '.join(re.findall(r'(?:EXCEPTION|what\(\)|HEAPCAP).*',t)[:1])[:110]))
P
done
