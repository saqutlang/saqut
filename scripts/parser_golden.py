#!/usr/bin/env python3
# Ayrıştırıcı altın testi (issue #310): tests/ altındaki .hir dosyalarından deterministik olarak bozulmuş
# varyantlar (satır silme/kopyalama/takas, token silme) üretir, `saqut fmt` çıktısının (stdout+stderr+çıkış kodu,
# geçici yol normalleştirilmiş) SHA-256 özetini tests/parser-golden/variants.txt ile karşılaştırır.
# Ek olarak başarılı her çıktıda fmt(fmt(x)) == fmt(x) denetlenir (print->parse->print kararlılığı).
# Ayrıştırıcı/Builder davranışı değişirse düşer; bilerek değiştiyse: scripts/parser_golden.py --update <saqut>
# Eski bir ikiliyle doğrudan karşılaştırma: scripts/parser_golden.py --compare <eski-saqut> <yeni-saqut>
import concurrent.futures as cf, glob, hashlib, os, random, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(ROOT, "tests", "parser-golden", "variants.txt")


def variants(text, rng):
    lines = text.split("\n")
    for i in range(len(lines)):
        yield "del", i, "\n".join(lines[:i] + lines[i + 1:])
        yield "dup", i, "\n".join(lines[:i + 1] + lines[i:])
        if i + 1 < len(lines):
            swapped = lines[:]
            swapped[i], swapped[i + 1] = swapped[i + 1], swapped[i]
            yield "swap", i, "\n".join(swapped)
        tokens = lines[i].split(" ")
        if len(tokens) > 2:
            j = rng.randrange(len(tokens))
            yield "tok", i, "\n".join(lines[:i] + [" ".join(tokens[:j] + tokens[j + 1:])] + lines[i + 1:])


def corpus():
    rng = random.Random(310)
    files = []
    for pattern in ("tests/hir/*.hir", "tests/neg-hir/*.hir", "tests/rcopt/*.hir", "bench/*.hir"):
        files += sorted(glob.glob(os.path.join(ROOT, pattern)))
    jobs = []
    for path in files:
        name = os.path.relpath(path, ROOT)
        with open(path, encoding="utf-8") as handle:
            text = handle.read()
        jobs.append((name, "orijinal", 0, text))
        jobs += [(name, kind, i, t) for kind, i, t in variants(text, rng)]
    return jobs


def run(binary, job):
    name, kind, index, text = job
    # Sabit dosya adı: çıktıdaki modül adı/yol koşudan koşuya değişmesin (dizin yolu <D> ile normalleştirilir)
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, "v.hir")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(text)
        proc = subprocess.run([binary, "fmt", path], capture_output=True, timeout=60)
        # Kararlılık: başarılı çıktı yeniden biçimlenince aynı kalmalı, fmt(fmt(x)) == fmt(x)
        stable = True
        if proc.returncode == 0:
            with open(path, "wb") as handle:
                handle.write(proc.stdout)
            again = subprocess.run([binary, "fmt", path], capture_output=True, timeout=60)
            stable = again.returncode == 0 and again.stdout == proc.stdout
        return (proc.returncode, proc.stdout.replace(directory.encode(), b"<D>"),
                proc.stderr.replace(directory.encode(), b"<D>"), stable)


def digest(binary, job):
    code, out, err, stable = run(binary, job)
    return hashlib.sha256(str(code).encode() + b"\0" + out + b"\0" + err).hexdigest()[:16], code, stable


def main():
    args = sys.argv[1:]
    if len(args) == 3 and args[0] == "--compare":
        old, new, jobs = args[1], args[2], corpus()
        with cf.ThreadPoolExecutor(8) as pool:
            a, b = list(pool.map(lambda j: digest(old, j), jobs)), list(pool.map(lambda j: digest(new, j), jobs))
        bad = [jobs[i][:3] for i in range(len(jobs)) if a[i][:2] != b[i][:2]]
        print(f"varyant={len(jobs)} aynı={len(jobs) - len(bad)} farklı={len(bad)}")
        for name, kind, index in bad[:30]:
            print("  fark:", name, kind, index)
        return 1 if bad else 0
    update = len(args) == 2 and args[0] == "--update"
    binary = args[-1]
    jobs = corpus()
    with cf.ThreadPoolExecutor(8) as pool:
        results = list(pool.map(lambda j: digest(binary, j), jobs))
    lines = [f"{j[0]} {j[1]} {j[2]} {r[0]} {r[1]}" for j, r in zip(jobs, results)]
    unstable = [j[:3] for j, r in zip(jobs, results) if not r[2]]
    if unstable:
        print(f"fmt(fmt(x)) != fmt(x): {len(unstable)} varyant")
        for item in unstable[:5]:
            print("  kararsız:", *item)
        if not update:
            return 1
    if update:
        with open(MANIFEST, "w", encoding="utf-8") as handle:
            handle.write("\n".join(lines) + "\n")
        print(f"{len(lines)} varyant yazıldı: {MANIFEST}")
        return 0
    with open(MANIFEST, encoding="utf-8") as handle:
        expected = handle.read().split("\n")[:-1]
    bad = [(a, b) for a, b in zip(expected, lines) if a != b]
    if bad or len(expected) != len(lines):
        print(f"ayrıştırıcı altın testi BAŞARISIZ: {len(bad)} farklı, beklenen {len(expected)} varyant, üretilen {len(lines)}")
        for a, b in bad[:5]:
            print("  beklenen:", a, "\n  alınan:  ", b)
        return 1
    ok = sum(1 for line in lines if line.endswith(" 0"))
    print(f"ayrıştırıcı altın testi: {len(lines)}/{len(lines)} varyant aynı ({ok} başarılı, {len(lines) - ok} hata durumu); "
          f"fmt(fmt(x)) == fmt(x) {ok}/{ok}")
    return 0


sys.exit(main())
