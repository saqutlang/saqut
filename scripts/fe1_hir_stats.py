#!/usr/bin/env python3
"""frontend1: hedef programların ürettiği HeavyIR'da opt_unwrap/opt_is ve retain/release komut sayıları.
Kullanım: scripts/fe1_hir_stats.py [saqut-yolu] [--emit-hir-bayrağı]   (varsayılan build/saqut, --emit-hir)
Çıktı: markdown tablosu."""
import re, subprocess, sys, os
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
saqut = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "build", "saqut")
flag = sys.argv[2] if len(sys.argv) > 2 else "--emit-hir"
progs = ["fib", "sort", "list", "calc", "words", "rc_strings", "rc_values", "rc_flow", "rc_more"]
print("| program | opt_unwrap | opt_is | retain | release |")
print("|---|---|---|---|---|")
tot = [0, 0, 0, 0]
for p in progs:
    out = subprocess.run([saqut, "run", f"{root}/tests/sqt/{p}.sqt", flag], capture_output=True, text=True).stdout
    c = [0, 0, 0, 0]
    for line in out.splitlines():
        t = line.strip()
        t = re.sub(r"^[%$]\S+ = ", "", t)
        if t.startswith("opt_unwrap "): c[0] += 1
        elif t.startswith("opt_is "): c[1] += 1
        elif t.startswith("retain "): c[2] += 1
        elif t.startswith("release "): c[3] += 1
    tot = [a + b for a, b in zip(tot, c)]
    print(f"| {p} | {c[0]} | {c[1]} | {c[2]} | {c[3]} |")
print(f"| **toplam** | {tot[0]} | {tot[1]} | {tot[2]} | {tot[3]} |")
