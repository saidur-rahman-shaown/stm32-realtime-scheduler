"""Record Phase 8C capture and restoration totals, and checksum the dataset."""

from collections import Counter
from datetime import datetime
import csv
import hashlib
import json
import sys

import campaign


OUT = campaign.OUT


def read_csv(name):
    with (OUT / name).open(newline="", encoding="utf-8") as stream:
        return list(csv.DictReader(stream))


def verify_source():
    actual = campaign.source_tree()
    frozen = campaign.json_read(OUT / "freeze/source-files.json")
    differences = sorted(name for name in actual.keys() | frozen.keys() if actual.get(name) != frozen.get(name))
    digest = hashlib.sha256(json.dumps(actual, sort_keys=True).encode()).hexdigest()
    campaign.phase8.write_json(OUT / "source-recheck-final.json", dict(sha256=digest, differences=differences))
    if differences:
        raise SystemExit(f"Frozen source files changed: {differences}")


def seal():
    verification = read_csv("verification-status.csv")
    assert len(verification) == len({row["sequence"] for row in verification}) == 550
    status = Counter(row["classification"] for row in verification)
    attempts = [(OUT / row["attempt"] / "result.json") for row in verification if row["attempt"]]
    end = max(path.stat().st_mtime for path in attempts if path.exists())
    start = campaign.json_read(OUT / "experiment-manifest.json")["start_unix_s"]
    restored = OUT / "default-restored/final-running-state.log"
    campaign.phase8.write_json(OUT / "run-completion.json", dict(
        planned=len(verification), attempted=len(attempts), outcomes=dict(status),
        started_unix_s=start, ended_unix_s=end, capture_campaign_elapsed_s=end-start,
        sealed_at=datetime.now().astimezone().isoformat(),
        restoration_log=restored.relative_to(OUT).as_posix() if restored.exists() else None,
    ))
    checksum = OUT / "checksums.sha256"
    files = sorted(path for path in OUT.rglob("*") if path.is_file() and path != checksum)
    with checksum.open("w", newline="\n", encoding="utf-8") as stream:
        for path in files:
            with path.open("rb") as data:
                digest = hashlib.file_digest(data, "sha256").hexdigest()
            stream.write(f"{digest}  {path.relative_to(OUT).as_posix()}\n")
    print(f"{status}, {end-start:.1f} s, {len(files)} hashed files")


if __name__ == "__main__":
    if sys.argv[1:] == ["--check-source"]:
        verify_source()
    else:
        seal()
