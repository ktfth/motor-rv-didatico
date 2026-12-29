"""Ensaio de integração em Linux com io_uring. Execute da raiz com o diretório de build."""

import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile


def run(*cmd, expected=0):
    result = subprocess.run(cmd, text=True, capture_output=True, timeout=60)
    if result.returncode != expected:
        raise RuntimeError(f"{cmd} -> {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout


def status(output):
    return next(line for line in output.splitlines() if "last_lsn=" in line)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check(apps, directory):
    motor = apps / "motor-rv"
    inspect = apps / "motor-rv-wal-inspect"
    args = [motor, "--particoes", "1", "--metrics-port", "0", "--dir-wal", directory]
    original = status(run(*args, "--negocios", "5000"))
    wal, = directory.glob("*.wal")
    before = digest(wal)
    run(*args, expected=2)
    resumed = status(run(*args, "--retomar"))
    if original != resumed or digest(wal) != before:
        raise RuntimeError("A retomada alterou o estado ou o WAL")
    print(resumed)

    # Simula um grupo perdido antes de outro já escrito. Só toca o diretório do ensaio.
    if wal.stat().st_size < 4 * 4096:
        raise RuntimeError("Carga insuficiente para simular três grupos")
    with wal.open("r+b") as stream:
        stream.seek(8192)
        stream.write(bytes(4096))
    damaged = digest(wal)
    run(*args, "--retomar", expected=2)
    dest = directory / "prefixo"
    dest.mkdir()
    run(inspect, wal, "--exportar-prefixo", dest, expected=13)
    copy = dest / wal.name
    saved = digest(copy)
    run(inspect, wal, "--exportar-prefixo", dest, expected=5)
    run(inspect, copy)
    prefix = status(run(*args[:-1], dest, "--retomar"))
    if digest(wal) != damaged or digest(copy) != saved or prefix == original:
        raise RuntimeError("A exportação ou a retomada modificou um arquivo existente")
    print(prefix)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="motor-rv-retomada-") as tmp:
        check(options.build.resolve() / "src/app", Path(tmp))
