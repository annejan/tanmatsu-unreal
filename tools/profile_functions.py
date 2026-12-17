#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
"""Time by whole function, from a profile of the badge (tpk_profiler).

    tools/profile_functions.py profile.bin application.elf [rows]

port-kit's profile_report.py lists source lines, with inlined functions apart;
this one lists the linked functions, each with its callers.
"""
import bisect, collections, glob, os, struct, subprocess, sys

data = open(sys.argv[1], "rb").read()
samples = [struct.unpack_from("<23I", data, i) for i in range(0, len(data) - 91, 92)]
nm = sorted(glob.glob(os.path.expanduser("~/.espressif/tools/**/riscv32-esp-elf-nm"), recursive=True))[-1]
symbols = []
for line in subprocess.run([nm, "-C", "-n", "-S", sys.argv[2]], capture_output=True, text=True).stdout.splitlines():
    part = line.split(" ", 3)
    if len(part) == 4 and len(part[0]) == 8 and len(part[1]) == 8 and part[2] in "tTwW":
        symbols.append((int(part[0], 16), int(part[1], 16), part[3]))
starts = [s[0] for s in symbols]


def function(address):
    i = bisect.bisect_right(starts, address) - 1
    if i >= 0 and address < symbols[i][0] + symbols[i][1]:
        return symbols[i][2].split("(")[0][:80]
    return "ROM" if address >> 20 == 0x4FC else "? %08x" % (address & 0xFFFF0000)


count = collections.Counter(function(s[0]) for s in samples)
callers = collections.defaultdict(collections.Counter)
for s in samples:
    callers[function(s[0])][function(s[1])] += 1
print(len(samples), "samples")
for name, n in count.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 40):
    print("%5.1f%% %s | %s" % (100 * n / len(samples), name, ", ".join("%s %d" % (a[:45], b) for a, b in callers[name].most_common(3))))
