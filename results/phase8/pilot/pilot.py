"""Execute only the approved Phase 8B cases, retaining every attempt."""

import argparse
import csv
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[3]
OUT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "tools"))
import phase8


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def cases():
    matrix = {row["id"]: row for row in phase8.matrix()}
    groups = [
        ("P1", "A-10000"), ("P2", "A-2500"), ("P3", "B-3"), ("P4", "B-5"),
        ("P5", "C-poisson"), ("P6", "C-burst"),
    ]
    seeds = [phase8.SEED]
    for offset in range(1, 100):
        candidate = phase8.SEED + offset
        cfg = dict(matrix["C-poisson-ssa"], seed=candidate)
        try:
            phase8.validate(cfg)
        except ValueError:
            continue
        seeds.append(candidate)
        if len(seeds) == 3:
            break
    assert len(seeds) == 3
    for group, base in groups:
        for label in phase8.POLICIES:
            original = matrix[f"{base}-{label}"]
            if group == "P5":
                for repeat, seed in enumerate(seeds, 1):
                    row = dict(original, id=f"{base}-{label}-seed{repeat}", seed=seed)
                    row["preflight"] = phase8.validate(row)
                    yield group, label, repeat, 1, row
            else:
                for repeat in range(1, 4):
                    yield group, label, repeat, repeat, original
    for group, budget in (("P7", 4000), ("P8", 1000)):
        for repeat in range(1, 4):
            yield group, "ss", repeat, repeat, matrix[f"D-{budget}"]


def slot(config, repeat):
    return OUT / "captures" / config["id"] / f"run-{repeat:03d}"


def emit_matrix(rows):
    path = OUT / "pilot-matrix.csv"
    if path.exists():
        return
    with path.open("x", newline="", encoding="utf8") as stream:
        writer = csv.writer(stream)
        writer.writerow(("group", "policy", "repeat", "id", "seed", "duration_us", "drain_us", "arrival",
                         "interval_us", "trace_sha256", "server_budget_us", "server_period_us",
                         "periodic", "aperiodic_us"))
        for group, policy, repeat, _, config in rows:
            writer.writerow((group, policy, repeat, config["id"], config["seed"], config["duration_us"],
                             config["drain_us"], config["arrival"], config["interval_us"],
                             config["preflight"]["trace_sha256"], config["server_budget_us"],
                             config["server_period_us"], config["periodic"], config["aperiodic_us"]))


def verify_live(config, directory, elf, args):
    hot = [args.programmer, "-c", "port=SWD", f"sn={args.probe}", "mode=HOTPLUG", "freq=1000"]
    phase8.run_command(hot + ["-r32", "0x40023800", "12", "-r32", "0x40000024", "12",
                             "-r32", "0xE0001000", "8", "-r32", "0xE000ED24", "12",
                             "-r32", "0xE000EDF0", "4", "-r32", "0xE0042008", "4",
                             "-r32", "0xE0001000", "8"], directory / "live-registers.log")
    log = (directory / "live-registers.log").read_text(errors="replace")
    reads = {}
    for address, words in re.findall(r"(0x[0-9A-Fa-f]+)\s*:\s*((?:[0-9A-Fa-f]{8}\s*)+)", log):
        reads.setdefault(int(address, 16), []).append([int(word, 16) for word in words.split()])
    cr, pll, cfgr = reads[0x40023800][0]
    if (cr & 0x02070000 != 0x02070000 or pll & 0x00437fff != 0x00402d04 or cfgr & 0xfc != 8 or
            reads[0x40000024][0][1:] != [89, 0xffffffff] or
            reads[0xe0001000][0][1] == reads[0xe0001000][1][1] or
            not reads[0xe0001000][0][0] & 1 or
            any(reads[0xe000ed24][0][1:]) or reads[0xe000edf0][0][0] & 0x20001 or reads[0xe0042008][0][0]):
        raise ValueError("live clock, timer, debugger or fault check failed")
    ram = directory / "sram-readback.bin"
    phase8.run_command(hot + ["-u", "0x20000000", "131072", str(ram)], directory / "sram-readback.log")
    phase8.run_command(["arm-none-eabi-nm", "-a", "-S", str(elf)], directory / "symbols.txt")
    import subprocess
    subprocess.run([sys.executable, "-B", str(ROOT / "results/phase7/corrected/read_resources.py"), str(directory)],
                   check=True, cwd=ROOT, capture_output=True)
    state = read(directory / "resource-snapshot.json")
    expected = dict(task1=10, task2=9, task3=8, reporter=1, idle=0, background=2) if config["policy"] == "background" else dict(
        task1=11, task2=9, task3=8, reporter=1, idle=0, server=10)
    if state["scheduler_running"] != 1 or {name: task["priority"] for name, task in state["tasks"].items()} != expected:
        raise ValueError("live worker priority or scheduler verification failed")


def terminal_attempts(config, repeat):
    return [(path, read(path / "result.json")) for path in sorted(slot(config, repeat).glob("attempt-*"))
            if (path / "result.json").exists()]


def capture(config, repeat, args, fingerprint):
    directory = slot(config, repeat)
    previous = terminal_attempts(config, repeat)
    if previous:
        attempt, result = previous[-1]
        if result["classification"] not in ("complete_valid", "complete_overload"):
            raise ValueError(f"failed capture retained at {attempt}; investigate before retry")
        print(f"Resume skip {config['id']} run {repeat}, UART SHA256 {phase8.digest(attempt / 'raw-telemetry.bin')}", flush=True)
        return
    attempt = directory / f"attempt-{len(list(directory.glob('attempt-*'))) + 1:03d}"
    attempt.mkdir(parents=True)
    phase8.write_json(attempt / "manifest.json", dict(config, preset="Release", source_sha256=fingerprint))
    try:
        cached = list((OUT / "captures" / config["id"]).glob("run-*/attempt-*/build/Realtime_Project.elf"))
        elf = cached[0] if cached else phase8.build(config, attempt, "Release")
        if cached and read(elf.parents[1] / "manifest.json")["source_sha256"] != fingerprint:
            raise ValueError("cached firmware source differs from the current runner")
        phase8.write_json(attempt / "image-selection.json", dict(elf=str(elf), elf_sha256=phase8.digest(elf)))
        run = phase8.hardware(config, elf, attempt, args)
        result = phase8.summarize(config, attempt, run)
        resource_seen = any((old / "resource-snapshot.json").exists()
                            for old in (OUT / "captures" / config["id"]).glob("run-*/attempt-*") if old != attempt)
        if not resource_seen:
            verify_live(config, attempt, elf, args)
        if config["policy"] == "sporadic":
            audit = read(attempt / "sporadic-audit.json")
            if (audit["config"]["guard"], audit["config"]["min_grant"], audit["config"]["budget"]) != (
                    32768, 98304, 180 * config["server_budget_us"]):
                raise ValueError("server verification configuration mismatch")
        phase8.write_json(attempt / "result.json", result)
        print(f"{config['id']} run {repeat}: {result['classification']}", flush=True)
    except (OSError, ValueError, KeyError, IndexError, __import__('subprocess').SubprocessError) as error:
        audit = attempt / "sporadic-audit.json"
        classification = read(audit)["classification"] if audit.exists() else "verification_failed"
        if classification in ("complete_overload", "complete_valid"):
            classification = "verification_failed"
        phase8.write_json(attempt / "result.json", dict(id=config["id"], classification=classification, error=str(error)))
        raise


def verify_baseline(rows):
    refs = {"ssa": (78, 143320, 273198), "ssb": (100, 4521, 5813), "bg": (100, 5740, 12075)}
    gate = []
    for group, label, repeat, slot_number, config in rows:
        if group != "P1":
            continue
        attempts = terminal_attempts(config, slot_number)
        if not attempts or attempts[-1][1]["classification"] != "complete_valid":
            raise ValueError("P1 baseline needs three complete_valid runs per policy")
        path, result = attempts[-1]
        reference = refs[label]
        observed = (result["completed_at_cutoff"], result["response_from_actual_us_mean"], result["response_from_actual_us_p99"])
        passed = abs(observed[0] - reference[0]) <= 2 and all(
            abs(actual - expected) / expected <= .10 for actual, expected in zip(observed[1:], reference[1:]))
        gate.append(dict(policy=label, repeat=repeat, reference=reference, observed=observed, passed=passed))
    path = OUT / "p1-gate.json"
    if not path.exists():
        phase8.write_json(path, gate)
    if not all(row["passed"] for row in gate):
        raise ValueError("material P1 difference; inspect p1-gate.json before continuing")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--group", action="append", choices=[f"P{i}" for i in range(1, 9)])
    parser.add_argument("--approve-flash", action="store_true")
    parser.add_argument("--matrix-only", action="store_true")
    parser.add_argument("--probe", default="REDACTED-STLINK")
    parser.add_argument("--serial", default="COM_PORT")
    parser.add_argument("--programmer", default="STM32_Programmer_CLI")
    parser.add_argument("--timeout", type=float, default=60)
    args = parser.parse_args()
    rows = list(cases())
    emit_matrix(rows)
    if args.matrix_only:
        return
    if not args.group or not args.approve_flash:
        parser.error("select approved pilot groups and give explicit flash approval")
    if "P1" not in args.group:
        verify_baseline(rows)
    fingerprint = phase8.source_fingerprint()
    for group, _, _, repeat, config in rows:
        if group in args.group:
            if group != "P1":
                verify_baseline(rows)
            capture(config, repeat, args, fingerprint)
    if "P1" in args.group:
        verify_baseline(rows)


if __name__ == "__main__":
    main()
