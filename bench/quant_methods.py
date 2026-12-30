"""Custo ponta a ponta em Linux. Cada processo inclui painel, CLI e gravação."""
import argparse
import csv
import os
import random
import subprocess
import sys
import tempfile
import time
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("exe", type=Path)
args = parser.parse_args()
out = csv.writer(sys.stdout, lineterminator="\n")
out.writerow(["papers", "command", "strategy", "seconds", "peak_kib"])
with tempfile.TemporaryDirectory() as folder:
    tmp = Path(folder)
    rng = random.Random(42)
    factors = tmp/"factors.csv"
    factors.write_text("date,available,rf,MKT,SMB,HML,RMW,CMA\n" +
                       "".join(f"{t},{t},0," + ",".join(str(rng.uniform(-.02, .02)) for _ in range(5))
                               + "\n" for t in range(2, 506)))
    monthly = tmp/"months.csv"
    monthly.write_text("month,price_raw,volume,shares\n" +
                       "".join(f"{2000+t//12}{1+t%12:02},{rng.randrange(80000,150000)},20,100\n"
                               for t in range(180)))
    for i, (paper, command, strategy, flags) in enumerate([
        ("01", "optimize", "", []),
        ("01", "backtest", "minimum-variance", []),
        ("02", "backtest", "shrinkage", []),
        ("03", "compare", "equal-weight,buy-hold", []),
        ("04+07", "compare", "momentum,absolute,losers", []),
        ("05", "analyze", "", ["--factors", factors]),
        ("06", "walk-forward", "", []),
        ("08", "backtest", "multi", []),
        ("09+10", "research", "", []),
        ("11", "risk", "downside", []),
        ("12", "analyze", "", ["--monthly", monthly]),
        ("ensemble", "experts", "", []),
    ]):
        cmd = [args.exe.resolve(), command, "--fees", "10,20,10,100,50,100,0",
               "--out", tmp/str(i), *flags]
        if strategy:
            cmd.extend(["--strategies", strategy])
        start = time.perf_counter()
        with subprocess.Popen(cmd, stdout=subprocess.DEVNULL) as proc:
            _, status, usage = os.wait4(proc.pid, 0)
            proc.returncode = os.waitstatus_to_exitcode(status)
            if proc.returncode:
                raise SystemExit(proc.returncode)
        out.writerow([paper, command, strategy, time.perf_counter()-start, usage.ru_maxrss])
