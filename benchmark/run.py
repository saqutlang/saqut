#!/usr/bin/env python3
"""Builds the 60 programs, checks that all languages agree, measures them and writes RESULTS.md.

  run.py --check                 build and compare the checksums only
  run.py                         full measurement
  run.py --only fib,sieve        some algorithms
  run.py --langs v2,cpp          some languages
  run.py --launches 5            processes per program (default 3)
  run.py --wait 600              seconds to wait for a quiet machine, in total
  run.py --max-foreign 0.5       CPU cores other programs may use during a measurement
  run.py --report                only rewrite RESULTS.md and the charts from results/raw.json

New measurements replace the old ones of the same program in results/raw.json, the others stay.
"""
import argparse, datetime, hashlib, json, math, os, platform, statistics, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(ROOT, "build")
RAW = os.path.join(ROOT, "results", "raw.json")
V1 = os.environ.get("SAQUT_V1", os.path.join(ROOT, "toolchain", "v1-build", "saqut"))
V2 = os.environ.get("SAQUT_V2", os.path.join(ROOT, "toolchain", "saqut-v2"))
CPU_HEAVY = ["fib", "collatz", "nqueens", "mandelbrot", "nbody"]
MEMORY_HEAVY = ["matmul", "sieve", "mergesort", "hashmap", "binarytrees"]
ALGORITHMS = CPU_HEAVY + MEMORY_HEAVY
LANGS = ["cpp", "rust", "go", "java", "v2", "v1", "v1vm"]
NAMES = {"cpp": "C++", "rust": "Rust", "go": "Go", "java": "Java",
         "v2": "saQut v2", "v1": "saQut v1 (JIT)", "v1vm": "saQut v1 (VM)"}
WARMUP = 2      # rounds that are dropped
ROUNDS = 7
TIMEOUT = 180


def source(algorithm, name):
    return os.path.join(ROOT, "algorithms", algorithm, name)


def command(algorithm, lang):
    out = os.path.join(OUT, algorithm)
    return {"cpp": [out + "/cpp"], "rust": [out + "/rust"], "go": [out + "/go"],
            "java": ["java", "-Xshare:auto", "-cp", out, "Main"],
            "v2": [V2, "run", source(algorithm, "v2.sqt")],
            "v1": [V1, "run", "--jit", source(algorithm, "v1.sqt")],
            "v1vm": [V1, "run", source(algorithm, "v1.sqt")]}[lang]


def build(job):
    algorithm, lang = job
    out = os.path.join(OUT, algorithm)
    os.makedirs(out, exist_ok=True)
    env = dict(os.environ)
    if lang == "cpp":
        cmd = [os.environ.get("CXX", "clang++"), "-std=c++20", "-O3", "-march=native", "-ffp-contract=off",
               source(algorithm, "main.cpp"), "-o", out + "/cpp"]
    elif lang == "rust":
        cmd = ["rustc", "--edition=2021", "-C", "opt-level=3", "-C", "target-cpu=native",
               "-C", "codegen-units=1", source(algorithm, "main.rs"), "-o", out + "/rust"]
    elif lang == "go":
        env["GOAMD64"] = "v3"
        cmd = ["go", "build", "-o", out + "/go", source(algorithm, "main.go")]
    elif lang == "java":
        cmd = ["javac", "-d", out, source(algorithm, "Main.java")]
    else:
        return None
    done = subprocess.run(cmd, capture_output=True, text=True, env=env)
    return None if done.returncode == 0 else f"{algorithm}/{lang}: {done.stderr.strip()[:600]}"


def busy_seconds():
    """CPU seconds all programs of the machine have used so far."""
    v = [int(x) for x in open("/proc/stat").readline().split()[1:]]
    return (sum(v[:3]) + sum(v[5:8])) / os.sysconf("SC_CLK_TCK")


def peak_kb(pid):
    """The peak memory so far. ru_maxrss would not do: it starts from the size of this Python process."""
    try:
        for line in open(f"/proc/{pid}/status"):
            if line.startswith("VmHWM"):
                return int(line.split()[1])
    except (OSError, ValueError):
        pass
    return 0


def launch(algorithm, lang):
    with tempfile.TemporaryFile("w+") as out, tempfile.TemporaryFile("w+") as err:
        busy, start = busy_seconds(), time.monotonic()
        child = subprocess.Popen(command(algorithm, lang), stdout=out, stderr=err, start_new_session=True)
        pid, status, peak = 0, 0, 0
        while pid == 0:
            pid, status, usage = os.wait4(child.pid, os.WNOHANG)
            if pid == 0:
                peak = peak_kb(child.pid) or peak  # the last value: the first may precede exec
                if time.monotonic() - start > TIMEOUT:
                    child.kill()
                time.sleep(0.002)
        wall = time.monotonic() - start
        child.returncode = os.waitstatus_to_exitcode(status)
        cpu = usage.ru_utime + usage.ru_stime
        foreign = max(0.0, busy_seconds() - busy - cpu) / wall
        out.seek(0), err.seek(0)
        rounds = [line.split() for line in out.read().splitlines() if line.startswith("round ")]
        if child.returncode != 0 or len(rounds) != ROUNDS:
            return {"error": f"exit {child.returncode}, {len(rounds)} rounds: {err.read().strip()[:300]}"}
        return {"checks": [int(r[2]) for r in rounds], "nanos": [int(r[3]) for r in rounds],
                "wall": wall, "cpu": cpu, "rss_mb": peak / 1024, "foreign": round(foreign, 2)}


def foreign_load(seconds=1.0):
    busy = busy_seconds()
    time.sleep(seconds)
    return (busy_seconds() - busy) / seconds


def quiet_launch(algorithm, lang, limit, tries, budget):
    """Waits for a quiet machine and measures again while other programs disturb; keeps the least
    disturbed measurement. `budget` holds the seconds of waiting left for the whole run."""
    best = None
    for _ in range(tries):
        begin = time.monotonic()
        while foreign_load() > limit and time.monotonic() - begin < budget[0]:
            pass
        budget[0] = max(0.0, budget[0] - (time.monotonic() - begin))
        run = launch(algorithm, lang)
        if "error" in run:
            return run
        if best is None or run["foreign"] < best["foreign"]:
            best = run
        if best["foreign"] <= limit or budget[0] == 0:
            break
    return best


def text(cmd):
    done = subprocess.run(cmd, capture_output=True, text=True)
    lines = (done.stdout + done.stderr).strip().splitlines()
    return lines[0] if lines else "?"


def environment():
    cpu = next((l.split(":")[1].strip() for l in open("/proc/cpuinfo") if l.startswith("model name")), "?")
    sha = hashlib.sha256(open(V2, "rb").read()).hexdigest()[:16]
    return {"date": datetime.datetime.now().strftime("%Y-%m-%d %H:%M"), "cpu": cpu,
            "threads": os.cpu_count(), "kernel": platform.release(),
            "memory_gb": round(os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") / 2**30),
            "C++": text([os.environ.get("CXX", "clang++"), "--version"]), "Rust": text(["rustc", "--version"]),
            "Go": text(["go", "version"]), "Java": text(["java", "-version"]),
            "saQut v1": text([V1, "--version"]), "saQut v2": f"{text([V2, '--version'])} (SHA-256 {sha})"}


# ── evaluation ────────────────────────────────────────────────────────────────

def summary(runs):
    def steady(run):
        return statistics.median(run["nanos"][WARMUP:]) / 1e6
    return {"steady": statistics.median(steady(r) for r in runs),
            "first": statistics.median(r["nanos"][0] for r in runs) / 1e6,
            "wall": statistics.median(r["wall"] for r in runs) * 1e3,
            "start": statistics.median(r["wall"] * 1e3 - sum(r["nanos"]) / 1e6 for r in runs),
            "cpu": statistics.median(r["cpu"] for r in runs) * 1e3,
            "rss": statistics.median(r["rss_mb"] for r in runs),
            "spread": max(steady(r) for r in runs) / max(1e-9, min(steady(r) for r in runs)) - 1,
            "foreign": max(r["foreign"] for r in runs)}


def geomean(values):
    values = [v for v in values if v]
    return math.exp(sum(math.log(v) for v in values) / len(values)) if values else None


def number(x):
    return "-" if x is None else f"{x:.0f}" if x >= 100 else f"{x:.1f}" if x >= 10 else f"{x:.2f}"


def table(head, rows):
    lines = ["| " + " | ".join(head) + " |", "|" + "---|" + "---:|" * (len(head) - 1)]
    return "\n".join(lines + ["| " + " | ".join(r) + " |" for r in rows]) + "\n"


def report(data):
    runs, limit = data["runs"], data["max_foreign"]
    s = {a: {l: summary(runs[a][l]) for l in LANGS if runs.get(a, {}).get(l)} for a in ALGORITHMS if runs.get(a)}
    algorithms = [a for a in ALGORITHMS if s.get(a)]
    langs = [l for l in LANGS if any(l in s[a] for a in algorithms)]

    def ratios(lang, base, group, key="steady"):
        return [s[a][lang][key] / s[a][base][key] for a in group if a in s and lang in s[a] and base in s[a]]

    def grid(key):
        return table(["Algoritma"] + [NAMES[l] for l in langs],
                     [[f"`{a}`"] + [number(s[a][l][key]) if l in s[a] else "-" for l in langs] for a in algorithms])

    noisy = [(a, l) for a in algorithms for l in langs if l in s[a] and s[a][l]["foreign"] > limit]
    shaky = [(a, l) for a in algorithms for l in langs if l in s[a] and s[a][l]["spread"] > 0.10 and s[a][l]["steady"] > 20]
    part = ["# Sonuçlar\n", "Bu dosyayı `run.py` üretir, elle değiştirmeyin. Ölçülerin tanımı [README.md](README.md) içindedir.\n"]
    part.append("## Hız, C++'a göre yüzde\n\nC++ = %100. Büyük değer daha hızlıdır: %50 yarı hız, %200 iki kat hız demektir.\n")
    percent = lambda x: f"%{x:.0f}" if x >= 10 else f"%{x:.1f}".replace(".", ",")
    part.append(table(["Dil"] + algorithms,
                      [[NAMES[l]] + [percent(100 / ratios(l, "cpp", [a])[0]) if ratios(l, "cpp", [a]) else "-"
                                     for a in algorithms] for l in langs]))
    part.append("![Genel sıralama](results/overall.svg)\n\n![Algoritma başına C++'a oran](results/ratio.svg)\n")
    if "v2" in langs and "v1" in langs:
        rows = [[f"`{a}`"] + [number(s[a][l]["steady"] / s[a]["v2"]["steady"]) + "x" if l in s[a] else "-"
                              for l in ("v1", "v1vm")] for a in algorithms if "v2" in s[a]]
        rows.append(["**geometrik ortalama**"] + [f"**{number(geomean(ratios(l, 'v2', algorithms)))}x**" for l in ("v1", "v1vm")])
        part.append("## v2, v1'den kaç kat hızlı\n")
        part.append(table(["Algoritma", "v1 JIT'e göre", "v1 VM'e göre"], rows))
        part.append("![v1 ve v2](results/v1-v2.svg)\n")
    part.append("## Kararlı süre (tur başına ms)\n\n" + grid("steady"))
    part.append("## İlk tur (ms)\n\n" + grid("first"))
    part.append("## Başlangıç (ms)\n\nDerleme ya da JVM açılışı ile süre dışında tutulan veri hazırlığı.\n\n" + grid("start"))
    part.append("## Toplam süre, 7 tur (ms)\n\n" + grid("wall"))
    part.append("## CPU süresi, bütün çekirdekler (ms)\n\n" + grid("cpu"))
    part.append("## En yüksek bellek (MB)\n\n" + grid("rss") + "\n![Bellek](results/memory.svg)\n")
    part.append("## Ölçümün güvenilirliği\n")
    part.append(f"Program başına süreç sayısı: {data['launches']} (v1 VM: 1). Ölçüm sırasında başka programların "
                f"kullanmasına izin verilen CPU: en çok {limit} çekirdek.\n")
    name = lambda pairs: ", ".join(f"`{a}`/{NAMES[l]}" for a, l in pairs) or "yok"
    part.append(f"- Bu sınırı aşan ölçümler: {name(noisy)}\n- Süreçler arasında %10'dan fazla oynayanlar: {name(shaky)}\n")
    part.append("## Ortam\n\n" + "\n".join(f"- **{k}:** {v}" for k, v in data["environment"].items()) + "\n")
    open(os.path.join(ROOT, "RESULTS.md"), "w").write("\n".join(part))
    try:
        import plot
        plot.draw(s, algorithms, langs, NAMES, geomean, os.path.join(ROOT, "results"))
    except ImportError as e:
        print("grafikler atlandı:", e)
    print(f"RESULTS.md yazıldı; sınırı aşan {len(noisy)}, oynak {len(shaky)}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--check", action="store_true")
    p.add_argument("--report", action="store_true")
    p.add_argument("--only", default=",".join(ALGORITHMS))
    p.add_argument("--langs", default=",".join(LANGS))
    p.add_argument("--launches", type=int, default=3)
    p.add_argument("--max-foreign", type=float, default=0.5)
    p.add_argument("--tries", type=int, default=4)
    p.add_argument("--wait", type=float, default=600, help="seconds to wait for a quiet machine, in total")
    o = p.parse_args()
    algorithms, langs = o.only.split(","), o.langs.split(",")
    if set(algorithms) - set(ALGORITHMS) or set(langs) - set(LANGS):
        sys.exit("bilinmeyen algoritma ya da dil")
    data = json.load(open(RAW)) if os.path.exists(RAW) else {"runs": {}}
    if o.report:
        return report(data)

    with ThreadPoolExecutor(4) as pool:
        errors = [e for e in pool.map(build, [(a, l) for a in algorithms for l in langs]) if e]
    if errors:
        sys.exit("\n".join(errors))

    found, failed, budget = {}, False, [o.wait]
    for number_ in range(1 if o.check else o.launches):      # languages take turns, so drift hits all of them
        for a in algorithms:
            for l in langs:
                if l == "v1vm" and number_ > 0:
                    continue
                run = launch(a, l) if o.check else quiet_launch(a, l, o.max_foreign, o.tries, budget)
                if "error" in run:
                    print(f"{a:12} {l:5} HATA {run['error']}", flush=True)
                    failed = True
                    continue
                found.setdefault(a, {}).setdefault(l, []).append(run)
                print(f"{a:12} {l:5} {statistics.median(run['nanos'][WARMUP:]) / 1e6:10.1f} ms   toplam {run['wall']:6.2f} s"
                      f"   {run['rss_mb']:6.0f} MB   dış yük {run['foreign']}", flush=True)
    for a in algorithms:
        results = {tuple(run["checks"]): l for l in langs for run in found.get(a, {}).get(l, [])}
        if len(results) != 1:
            failed = True
            print(f"{a}: SAĞLAMA TOPLAMLARI FARKLI {results}")
            found.pop(a, None)
    print("sağlama toplamları:", "HATA VAR" if failed else "hepsi aynı")
    if not o.check:
        for a in found:
            data["runs"].setdefault(a, {}).update(found[a])
        data.update(environment=environment(), launches=o.launches, max_foreign=o.max_foreign)
        os.makedirs(os.path.dirname(RAW), exist_ok=True)
        json.dump(data, open(RAW, "w"), indent=1)
        report(data)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
