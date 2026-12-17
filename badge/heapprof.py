#!/usr/bin/env python3
"""Group heapprof.txt by function: heapprof.py <binary> <heapprof.txt> [lines]. Leaf allocators are skipped."""
import sys, subprocess, collections, re
exe, txt = sys.argv[1:3]; top = int(sys.argv[3]) if len(sys.argv) > 3 else 40
rows = [l.split() for l in open(txt)]
addrs = sorted({a for r in rows for a in r[1:] if a != '(nil)'})
out = subprocess.run(['addr2line', '-Cfe', exe], input='\n'.join(hex(int(a, 16) - 1) for a in addrs), text=True, capture_output=True).stdout.split('\n')
name = {a: re.sub(r'\(.*', '', out[2 * i]) for i, a in enumerate(addrs)}
skip = re.compile(r'^(\?\?|operator new|std::|__gnu|Array<|AlignedAlloc|void std|decltype|Aligned|_M_|allocate|.*::_M_|.*::reserve|.*::resize|.*::push_back|main$)')
tot = collections.Counter(); cnt = collections.Counter(); over = 0
for r in rows:
    n = int(r[0]); fr = [name[a] for a in r[1:] if a != '(nil)']; fr = [f for f in fr if not skip.match(f)]
    k = ' < '.join(fr[:2]) or '?'
    real = max(16, (n + 4 + 15) & ~15); tot[k] += real; cnt[k] += 1
print('total %.2f MB in %d blocks' % (sum(tot.values()) / 1048576, sum(cnt.values())))
for k, v in tot.most_common(top): print('%7.2f MB %7d  %s' % (v / 1048576, cnt[k], k[:130]))
