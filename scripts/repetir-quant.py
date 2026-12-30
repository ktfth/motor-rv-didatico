"""Reexecuta uma pasta RVQ1 local com o mesmo executável e entradas."""
import argparse
import csv
import hashlib
import subprocess
from pathlib import Path


def metadata(folder):
    return dict(line.split("=", 1) for line in
                (folder / "manifest.txt").read_text().splitlines() if "=" in line)


def digest(path):
    if path.name not in {"solver.csv", "models.csv"}:
        return hashlib.sha256(path.read_bytes()).hexdigest()
    with path.open() as stream:
        return [[v for k, v in row.items() if k != "micros" and not k.endswith("_us")]
                for row in csv.DictReader(stream)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("run", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    m = metadata(args.run)
    if m["schema"] != "RVQ1" or m["status"] != "ok":
        parser.error("experimento incompleto ou incompatível")
    cmd = [args.exe.resolve(), m["command"], "--out", args.out]
    keys = list(m)
    for key in keys[keys.index("command")+1:keys.index("data_sha256")]:
        if key != "out" and m[key]:
            cmd.extend(["--" + key, m[key]])
    subprocess.run(cmd, check=True)
    new = metadata(args.out)
    for key in m:
        if (key == "code" or key.endswith("_sha256")) and m[key] != new.get(key):
            parser.error("divergência em " + key)
    files = {p.name for p in args.run.iterdir() if p.suffix in {".csv", ".model"}}
    if files != {p.name for p in args.out.iterdir() if p.suffix in {".csv", ".model"}}:
        parser.error("conjunto de saídas diferente")
    for name in sorted(files):
        if digest(args.run/name) != digest(args.out/name):
            parser.error("resultado diferente em " + name)
    print("Reprodução confirmada")


if __name__ == "__main__":
    main()
