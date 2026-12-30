"""Campanha reproduzível da CLI quantitativa. Somente dados sintéticos."""
import argparse
import csv
import hashlib
import itertools
import json
import math
import random
import statistics
import subprocess
import tempfile
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

GROUPS = ("ledger", "risk", "causal", "models", "solver", "paths", "cscv",
          "invalid_panel", "invalid_args", "benchmark", "cgo", "factors")
HEADER = ("event_time,available_time,ingestion_time,id,ticker,sector,close_raw,"
          "volume,lot,income_raw,split,group,state,member\n")


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def close(a, b, name):
    check(math.isclose(float(a), b, abs_tol=1e-10, rel_tol=1e-9), f"{name}: {a} != {b}")


def rows(path):
    with path.open() as stream:
        return list(csv.DictReader(stream))


def metrics(folder):
    return {(r["strategy"], r["metric"]): r["value"] for r in rows(folder/"metrics.csv")}


def panel(path, prices, volumes, lot=1, mutation=None):
    lines = [HEADER]
    for t, day in enumerate(prices, 1):
        for i, price in enumerate(day):
            fields = [t, t, t, f"A{i}", f"T{i}", "S", price, volumes[t-1][i],
                      lot, 0, 1, 1, "live", 1]
            if mutation and t == 4 and not i:
                col, value = mutation
                fields[col] = value
            lines.append(",".join(map(str, fields))+"\n")
    path.write_text("".join(lines), encoding="utf-8")


def exercise(exe, group, index, root, log):
    seed = 42000000 + GROUPS.index(group)*100000 + index
    rng = random.Random(seed)
    days = rng.randrange(27, 51)
    n = rng.randrange(2, 7)
    k = rng.randrange(3, 10)
    hold = rng.randrange(1, 8)

    def run(cmd, *args, reject=False):
        folder = root/f"out{len(log)}"
        options = [cmd, "--seed", str(seed), "--out", folder.name, *map(str, args)]
        log.append(options)
        proc = subprocess.run([exe, *options], cwd=root, capture_output=True, text=True,
                              timeout=15, encoding="utf-8", errors="replace")
        check(proc.returncode == int(reject), f"exit={proc.returncode} {proc.stderr[:400]}")
        if reject:
            check(bool(proc.stderr.strip()), "rejection without diagnostic")
            check("Sanitizer" not in proc.stderr and "runtime error:" not in proc.stderr, proc.stderr[:400])
            return
        check("status=ok\n" in (folder/"manifest.txt").read_text(), "manifest")
        if (folder/"metrics.csv").exists():
            for v in metrics(folder).values():
                check(v == "NA" or math.isfinite(float(v)), "nonfinite metric")
        return folder

    base = ["--days", days, "--assets", n, "--lookback", k, "--hold", hold]
    local = ["--data", "p.csv", "--source", "fixture", "--lookback", k, "--hold", hold]
    if group in ("ledger", "causal", "models", "invalid_panel"):
        if group == "models":
            k, days = 52, 82
            local[5], local[7] = k, 14
        prices = [[rng.randrange(50000, 180000) for _ in range(n)] for _ in range(days)]
        volumes = [[rng.randrange(1000, 200000) for _ in range(n)] for _ in range(days)]
        if group == "invalid_panel":
            edits = [(0, 1), (1, 6), (2, 1), (3, "A1"), (6, -seed), (6, "NaN"),
                     (7, -seed), (8, 0), (9, -1), (10, 0), (11, 0), (12, "bad"),
                     (13, 2), (6, 0), (6, 10**21), (13, "1,")]
            panel(root/"p.csv", prices, volumes, mutation=edits[index % len(edits)])
            run("validate-data", *local, reject=True)
            return
        lot = rng.choice([1, 10, 100])
        panel(root/"p.csv", prices, volumes, lot)
        if group == "ledger":
            rate = rng.randrange(1, 5000)
            fee = f"{rate},0,0,0,0,0,0"
            folder = run("backtest", *local, "--strategies", "equal-weight", "--fees", fee)
            cash, qty = 10**9, [0]*n
            records = rows(folder/"equal-weight.csv")
            check(len(records) == days-k, "ledger length")
            for t, r in enumerate(records, k):
                fills = list(map(int, r["fills"].split("|")))
                paid = 0
                for i, q in enumerate(fills):
                    check(q % lot == 0 and abs(q) <= volumes[t][i]//10, "lot/participation")
                    qty[i] += q
                    amount = prices[t][i]*q
                    paid += (abs(amount)*rate+500000)//1000000
                    cash -= amount
                cash -= paid
                check(paid == int(r["broker"]), "broker")
                check(cash == int(r["cash_raw"]) >= 0 and min(qty) >= 0, "cash")
                check(qty == list(map(int, r["units"].split("|"))), "positions")
                check(cash+sum(a*b for a, b in zip(prices[t], qty)) == int(r["equity_raw"]), "NAV")
        else:
            kinds = (["linear", "ridge", "elastic", "tree", "boost", "neural"]
                     if group == "models" else ["momentum", "absolute", "losers", "buy-hold",
                                                 "defensive", "liquidity", "uniform", "regime",
                                                 "lagged", "risk", "minimum-variance", "shrinkage"])
            name = kinds[index % len(kinds)]
            cut = days-10
            first = run("backtest", *local, "--strategies", name)
            for t in range(cut, days):
                prices[t] = [rng.randrange(50000, 180000) for _ in range(n)]
                volumes[t] = [rng.randrange(100, 20000) for _ in range(n)]
            panel(root/"p.csv", prices, volumes, lot)
            second = run("backtest", *local, "--strategies", name)
            a, b = [rows(x/(name+".csv")) for x in [first, second]]
            check(len(a) == len(b) == days-k and a[:cut-k] == b[:cut-k], "future affected past")
            if group == "models":
                model = f"{name}-{k}.model"
                check((first/model).read_bytes() == (second/model).read_bytes(), "training leakage")
    elif group == "risk":
        level = rng.choice([.9, .95, .99])
        folder = run("risk", *base, "--confidence", level)
        m = metrics(folder)
        daily = [float(r["net"]) for r in rows(folder/"momentum.csv")[1:]]
        losses = sorted((-v for v in daily), reverse=True)
        mass = round(len(daily)*(1-level), 10)
        es = sum(x*min(1, max(0, mass-i)) for i, x in enumerate(losses))/mass
        for name, expected in [("var", losses[int(mass)]), ("es", es),
                               ("vol", statistics.stdev(daily)*math.sqrt(252)),
                               ("net", math.prod(1+x for x in daily)-1)]:
            close(m["momentum", name], expected, name)
    elif group == "solver":
        cap = rng.uniform(1/n, 1)
        folder = run("optimize", *base, "--cap", cap)
        frontier = rows(folder/"frontier.csv")
        states = rows(folder/"solver.csv")
        check(len(states) == 8 and all(r["status"] == "converged" for r in states),
              "solver did not converge")
        check(len(frontier) == 8, "incomplete frontier")
        for r in frontier:
            w = list(map(float, r["weights"].split("|")))
            close(sum(w), 1, "budget")
            check(len(w) == n and min(w) >= 0 and max(w) <= cap+1e-10, "bounds")
            check(float(r["variance"]) >= 0, "variance")
    elif group == "paths":
        method = ["normal", "student", "block", "bootstrap", "skew"][index % 5]
        args = [*base, "--method", method, "--paths", rng.randrange(25, 100),
                "--horizon", rng.randrange(10, 100), "--block", rng.randrange(1, 12)]
        a, b = [metrics(run("monte-carlo", *args)) for _ in range(2)]
        check(a == b, "seed mismatch")
        vals = [float(a["momentum", x]) for x in ["worst", "p05", "median", "p95"]]
        check(vals == sorted(vals) and vals[0] >= -1, "percentiles")
        check(0 <= float(a["momentum", "loss_probability"]) <= 1, "probability")
    elif group == "cscv":
        names = ["momentum", "equal-weight", "buy-hold", "losers"]
        blocks = rng.choice([4, 6, 8])
        folder = run("research", *base, "--blocks", blocks, "--strategies", ",".join(names))
        splits = rows(folder/"cscv.csv")
        check(len(splits) == math.comb(blocks, blocks//2), "combinations")
        series = [[float(r["net"]) for r in rows(folder/(name+".csv"))[1:]] for name in names]
        length = len(series[0])//blocks
        logits = []
        for subset in itertools.combinations(range(blocks), blocks//2):
            def scores(train):
                return [statistics.fmean(v for j, v in enumerate(col[:length*blocks])
                                         if (j//length in subset) == train) for col in series]
            train, test = scores(True), scores(False)
            best = train.index(max(train))
            rank = sum(x < test[best] for x in test)+(1+test.count(test[best]))/2
            logits.append(math.log(rank/(len(names)+1-rank)))
        for a, b in zip(sorted(logits), sorted(float(r["logit"]) for r in splits)):
            close(a, b, "logit")
        close(metrics(folder)["all", "pbo"], sum(x <= 0 for x in logits)/len(logits), "pbo")
    elif group == "invalid_args":
        bad = [("days", -seed), ("hold", 0), ("lookback", 1), ("assets", 0), ("cap", "nan"),
               ("rf", "inf"), ("confidence", 1), ("entry", .8), ("planning", 0),
               ("fees", "1,2"), ("tax-ppm", 1000001), ("participation", 1000001),
               ("fallback", "bad"), ("strategies", "x"), ("turnover", 2), ("capital", 0)]
        key, value = bad[index % len(bad)]
        run("backtest", "--"+key, value, reject=True)
    elif group == "benchmark":
        lines = ["date,return"]+[f"{t},{rng.uniform(-.02, .02)}" for t in range(k+2, days+1)]
        mode = index % 4
        if mode == 1:
            lines.append(lines[-1])
        if mode == 2:
            lines.pop()
        if mode == 3:
            lines[1] = "0,0"
        (root/"b.csv").write_bytes((("\r\n" if mode == 0 else "\n").join(lines)+"\n").encode())
        run("backtest", *base, "--benchmark", "b.csv", reject=mode != 0)
    elif group == "cgo":
        prices = [rng.randrange(1000, 10000) for _ in range(37)]
        v = [rng.randrange(1, 100) for _ in prices]
        mode = index % 5
        if mode == 1:
            v[-1] = -1
        if mode == 2:
            v[-1] = 105
        lines = ["month,price_raw,volume,shares"]+[
            f"{2000+j//12}{1+j%12:02},{price},{v[j]},100" for j, price in enumerate(prices)]
        (root/"m.csv").write_bytes((("\r\n" if mode == 3 else "\n").join(lines)+"\n").encode())
        folder = run("analyze", *base, "--monthly", "m.csv", reject=mode in (1, 2))
        if folder:
            w = [v[i]/100*math.prod(1-x/100 for x in v[i+1:-1]) for i in range(36)]
            ref = 1-sum(x*y for x, y in zip(prices, w))/sum(w)/prices[-1]
            close(rows(folder/"analysis.csv")[-1]["value"], ref, "CGO")
    elif group == "factors":
        lines = ["date,available,rf,MKT,SMB,HML,RMW,CMA"]+[
            f"{t},{t},"+",".join(str(rng.uniform(-.01, .01)) for _ in range(6))
            for t in range(2, days+1)]
        mode = index % 4
        if mode == 1:
            lines.append(lines[-1])
        if mode == 2:
            lines[1] = lines[1].replace("2,2,", f"2,{days+1},")
        (root/"f.csv").write_bytes((("\r\n" if mode == 3 else "\n").join(lines)+"\n").encode())
        folder = run("analyze", *base, "--factors", "f.csv", reject=mode in (1, 2))
        if folder:
            data = {(r["series"], r["metric"]): float(r["value"])
                    for r in rows(folder/"analysis.csv") if r["series"] != "CGO"}
            check(len(data) == 20 and all(map(math.isfinite, data.values())), "FF5 estimates")
            for key in ["alpha", "MKT", "SMB", "HML", "RMW", "CMA"]:
                check(data[key, "lower95"] <= data[key, "beta"] <= data[key, "upper95"], "FF5 CI")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--group", choices=GROUPS)
    parser.add_argument("--start", type=int, default=0)
    parser.add_argument("--count", type=int, default=1000)
    parser.add_argument("--workers", type=int, default=4)
    args = parser.parse_args()
    if not 0 <= args.start < args.start+args.count <= 100000 or not 1 <= args.workers <= 32:
        parser.error("intervalo ou paralelismo inválido")
    exe = args.exe.resolve(strict=True)
    args.out.mkdir(parents=True, exist_ok=False)
    start = time.monotonic()

    def case(pair):
        group, index = pair
        log = []
        error = ""
        with tempfile.TemporaryDirectory() as tmp:
            try:
                exercise(exe, group, index, Path(tmp), log)
            except Exception as exc:
                error = f"{type(exc).__name__}: {exc}"
        return group, index, error, log

    stats = {}
    with ThreadPoolExecutor(args.workers) as pool, (args.out/"cases.csv").open("w", newline="") as f, (
            args.out/"failures.jsonl").open("w") as errors:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(["group", "index", "status", "processes"])
        for name in ([args.group] if args.group else GROUPS):
            totals = Counter()
            for group, index, error, log in pool.map(
                    case, ((name, i) for i in range(args.start, args.start+args.count))):
                status = "fail" if error else "pass"
                writer.writerow([group, index, status, len(log)])
                totals[status] += 1
                totals["processes"] += len(log)
                if error:
                    print(json.dumps(dict(group=group, index=index, error=error, commands=log)),
                          file=errors)
            errors.flush()
            f.flush()
            stats[name] = dict(totals)
            print(name, stats[name], flush=True)
    failed = sum(x.get("fail", 0) for x in stats.values())
    summary = dict(groups=stats, failures=failed, count=args.count*len(stats),
                   processes=sum(x["processes"] for x in stats.values()),
                   seconds=time.monotonic()-start, sha256=hashlib.sha256(exe.read_bytes()).hexdigest())
    (args.out/"summary.json").write_text(json.dumps(summary, indent=2)+"\n")
    raise SystemExit(int(bool(failed)))


if __name__ == "__main__":
    main()
