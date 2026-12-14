#!/usr/bin/env python3
"""frontend0: hedef programların HeavyIR'ındaki retain/release sayısı ve -O3 sonrası LLVM IR'da kalan RC işlemleri.

Kullanım: scripts/fe0_rc_stats.py [saqut-yolu]   (varsayılan build/saqut)

HeavyIR: `saqut run X.sqt --emit-hir` çıktısında `retain`/`release` komutları (fonksiyon başına dökülür).
LLVM IR: `saqut run X.sqt --dump-llvm` (JIT, -O3) stderr'indeki IR. RC açılımı `%rcN = load i64`, `add i64 %rcN, 1|-1`,
`store`; sayaç 0'a inerse `call @rt_release_dead`. Sayılanlar: artırma (+1), azaltma (-1), ölü çağrısı (rt_release_dead).
Ayrıca yalnızca kullanıcı fonksiyonlarındaki (u_*) ve drop.* fonksiyonlarındaki sayılar ayrı gösterilir.
"""
import re, subprocess, sys, os

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
saqut = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "build", "saqut")
progs = [
    ("fib", []), ("sort", []), ("list", []), ("calc", []),
    ("words", ["merhaba dünya foo", "  bar   baz  ", "tek", ""]),
    ("rc_strings", []), ("rc_values", []), ("rc_flow", []), ("rc_more", []),
]

def unwrap_counts(src, args):
    """opt_unwrap (null olmayan referans yerelleri opt<T> slotundan okumak için) HIR'da kaç, O3 LLVM'de kaç panic(4) kaldı."""
    hir = subprocess.run([saqut, "run", src, "--emit-hir"], capture_output=True, text=True).stdout
    n_hir = sum(1 for l in hir.splitlines() if re.search(r"= opt_unwrap ", l))
    ir = subprocess.run([saqut, "run", src] + args + ["--dump-llvm"], capture_output=True, text=True).stderr
    n_ll = len(re.findall(r"@rt_panic\(i32 4,", ir))
    return n_hir, n_ll

def hir_counts(src):
    out = subprocess.run([saqut, "run", src, "--emit-hir"], capture_output=True, text=True).stdout
    ret = rel = 0
    per = {}
    fn = None
    for line in out.splitlines():
        m = re.match(r"func \S+ @(\S+)\(", line)
        if m: fn = m.group(1)
        t = line.strip()
        if t.startswith("retain "): ret += 1; per[fn] = per.get(fn, [0, 0]); per[fn][0] += 1
        elif t.startswith("release "): rel += 1; per[fn] = per.get(fn, [0, 0]); per[fn][1] += 1
    return ret, rel, per

def llvm_counts(src, args):
    r = subprocess.run([saqut, "run", src] + args + ["--dump-llvm"], capture_output=True, text=True)
    ir = r.stderr
    tot = {"inc": 0, "dec": 0, "dead": 0}
    user = {"inc": 0, "dec": 0, "dead": 0}
    fn = None
    for line in ir.splitlines():
        m = re.match(r"define .*@(\S+?)\(", line)
        if m: fn = m.group(1)
        if re.search(r"= add (nsw )?i64 %rc\w*, 1$", line.strip()): k = "inc"
        elif re.search(r"= add (nsw )?i64 %rc\w*, -1$", line.strip()): k = "dec"
        elif "call void @rt_release_dead" in line: k = "dead"
        else: continue
        tot[k] += 1
        if fn and (fn.startswith("u_") or fn.startswith("drop.") or fn == "main"): user[k] += 1
    return tot, user, r.returncode

print("| program | HIR retain | HIR release | LLVM -O3 retain (+1) | LLVM -O3 release (-1) | LLVM -O3 rt_release_dead çağrısı |")
print("|---|---|---|---|---|---|")
for name, args in progs:
    src = os.path.join(root, "tests", "sqt", name + ".sqt")
    ret, rel, per = hir_counts(src)
    tot, user, rc = llvm_counts(src, args)
    print(f"| {name} | {ret} | {rel} | {tot['inc']} | {tot['dec']} | {tot['dead']} |")

print()
print("| program | HIR opt_unwrap | LLVM -O3 unwrap panic (kod 4) kontrolü |")
print("|---|---|---|")
for name, args in progs:
    src = os.path.join(root, "tests", "sqt", name + ".sqt")
    a, b = unwrap_counts(src, args)
    print(f"| {name} | {a} | {b} |")
