"""Verify the public dataset files from a release checkout."""
import hashlib
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def main():
    for name, base in (("final", "results/phase8/final"), ("pilot", "results/phase8/pilot"), ("earlier", "results")):
        manifest = ROOT / f"docs/manifests/public-{name}.sha256"
        entries = [line.split("  ", 1) for line in manifest.read_text(encoding="utf-8").splitlines()]
        for expected, relative in entries:
            with (ROOT / base / relative).open("rb") as stream:
                actual = hashlib.file_digest(stream, "sha256").hexdigest()
            if actual != expected:
                raise SystemExit(f"Checksum mismatch for {base}/{relative}")
        print(f"{name}: {len(entries)} files match")


if __name__ == "__main__":
    main()
