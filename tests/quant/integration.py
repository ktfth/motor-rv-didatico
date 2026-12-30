"""Integração com arquivos locais e contabilidade independente em inteiros."""
import csv
import random
import subprocess
import sys
import tempfile
from pathlib import Path

exe, root = sys.argv[1:]


def run(name, command, *options, ok=True):
    result = subprocess.run([exe, command, "--out", name, *options], cwd=tmp,
                            text=True, capture_output=True)
    if (result.returncode == 0) != ok or result.returncode < 0:
        raise RuntimeError(result.stderr or name)
    return tmp / name


with tempfile.TemporaryDirectory() as folder:
    tmp = Path(folder)
    data = tmp / "prices.csv"
    header = "event_time,available_time,ingestion_time,id,ticker,sector,close_raw,volume,lot,income_raw,split,group,state,member\n"
    prices = {t: 100000 + 100*t for t in range(1, 111)}
    rows = [f"{t},{t},{t},A,A3,I,{price},10000000,1,0,1,1,live,1\n"
            for t, price in prices.items()]
    data.write_text(header + "".join(rows))
    args = ["--data", str(data), "--source", "fixture", "--lookback", "21"]
    run("ok", "validate-data", *args)
    run("ok", "validate-data", *args, ok=False)
    original = run("orig", "compare", *args, "--strategies", "equal-weight,buy-hold")
    subprocess.run([sys.executable, Path(root)/"scripts/repetir-quant.py", exe,
                    original, tmp/"replica"], check=True)
    single = run("single", "backtest", *args, "--strategies", "equal-weight")
    ledger = original / "equal-weight.csv"
    assert ledger.read_bytes() == (single/ledger.name).read_bytes()
    with ledger.open() as f:
        before = list(csv.DictReader(f))
    cash = 1000000000
    position = 0
    for row in before:
        date = int(row["date"])
        position += int(row["fills"])
        cash -= int(row["fills"]) * prices[date]
        assert cash == int(row["cash_raw"]) >= 0
        assert position == int(row["units"])
        assert cash + prices[date]*position == int(row["equity_raw"])
    assert before[0]["fills"] == "0" and int(before[1]["fills"]) == 1000000000//prices[23]
    data.write_text(header + "".join(rows[:75] + [r.replace(str(prices[t]), "210000")
                    for t, r in enumerate(rows[75:], 76)]))
    changed = run("changed", "backtest", *args, "--strategies", "equal-weight")
    with (changed/ledger.name).open() as f:
        after = list(csv.DictReader(f))
    assert before[:54] == after[:54] and before[-1] != after[-1]
    data.write_text(header + rows[0] + "".join(rows))
    run("duplicate", "validate-data", *args, ok=False)
    assert "status=failed" in (tmp/"duplicate/manifest.txt").read_text()
    data.write_text(header + "".join(rows))
    rng = random.Random(10)
    factors = tmp/"factors.csv"
    factors.write_text("date,available,rf,MKT,SMB,HML,RMW,CMA\n" +
                       "".join(f"{t},{t},0," + ",".join(str(rng.random()) for _ in range(5))
                               + "\n" for t in range(2, 111)))
    monthly = tmp/"months.csv"
    monthly.write_text("month,price_raw,volume,shares\n" +
                       "".join(f"{2000+t//12}{1+t%12:02},{1000+t*t},20,100\n" for t in range(60)))
    analysis = run("analysis", "analyze", *args, "--monthly", monthly, "--factors", factors)
    assert "monthly,cgo," in (analysis/"analysis.csv").read_text()
    for command in ["risk", "features", "optimize", "stress-test", "monte-carlo",
                    "walk-forward", "experts", "research"]:
        run(command, command, "--days", "130", "--paths", "50")
    run("bad", "backtest", "--cap", "nan", ok=False)
    run("empty-features", "features", "--lookback", "3", "--days", "20", ok=False)
    data.write_text(header + "".join(rows).replace("live,1", "live,1,"))
    run("trailing", "validate-data", *args, ok=False)
    data.write_text(header + "".join(rows))

    # Mesmas séries em CSV Windows. Cada entrada deve conter só as datas esperadas.
    def windows_csv(path):
        path.write_bytes(path.read_text().replace("\n", "\r\n").encode())

    windows_csv(factors)
    windows_csv(monthly)
    win = run("win", "analyze", *args, "--monthly", monthly, "--factors", factors)
    assert (win/"analysis.csv").read_bytes() == (analysis/"analysis.csv").read_bytes()
    factors.write_text(factors.read_text() + factors.read_text().splitlines()[-1] + "\n")
    run("extra-factors", "analyze", *args, "--factors", factors, ok=False)
    monthly.write_text(monthly.read_text().rstrip().rsplit(",", 2)[0] + ",-1,100\n")
    run("negative-volume", "analyze", *args, "--monthly", monthly, ok=False)
    benchmark = tmp/"bench.csv"
    benchmark.write_text("date,return\n" + "".join(f"{t},0\n" for t in range(23,111)))
    windows_csv(benchmark)
    run("win-bench", "risk", *args, "--benchmark", benchmark)
    benchmark.write_text(benchmark.read_text() + "110,0\n")
    run("extra-bench", "risk", *args, "--benchmark", benchmark, ok=False)

    # Referência escalar com produtos centrados observação a observação.
    from math import isclose, sqrt
    from statistics import mean

    levels = [100000]*3
    returns = []
    lines = [header]
    for t in range(1, 102):
        a, b, c = [rng.uniform(-.02, .02) for _ in levels]
        new = [round(p*(1+r)) for p, r in zip(levels, [a, .8*a+.2*b, c])]
        if t > 1:
            returns.append([p/q-1 for p, q in zip(new, levels)])
        levels = new
        lines.extend(f"{t},{t},{t},X{i},A3,I,{p},100000,1,0,1,1,live,1\n"
                     for i, p in enumerate(levels))
    data.write_text("".join(lines))
    result = run("delta", "optimize", *args)
    manifest = dict(x.split("=", 1) for x in (result/"manifest.txt").read_text().splitlines())
    y = [[v-mean(col) for v in col] for col in zip(*returns)]
    s = [[mean(a*b for a, b in zip(u, v)) for v in y] for u in y]
    pairs = [(i, j) for i in range(3) for j in range(3) if i != j]
    rho = mean(s[i][j]/sqrt(s[i][i]*s[j][j]) for i, j in pairs)
    top = bottom = 0
    for i, j in pairs:
        bottom += (s[i][j]-rho*sqrt(s[i][i]*s[j][j]))**2
        top += mean((a*b-s[i][j])**2 - rho*sqrt(s[j][j]/s[i][i]) *
                    (a*a-s[i][i])*(a*b-s[i][j]) for a, b in zip(y[i], y[j]))
    delta = top / (len(returns)*bottom)
    assert 0 < delta < 1 and isclose(float(manifest["delta"]), delta, rel_tol=1e-10)
