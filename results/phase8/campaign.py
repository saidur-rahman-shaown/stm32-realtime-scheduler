"""Frozen Phase 8C campaign controller. All output uses a new final directory."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import platform
import random
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "results/phase8/pilot"))
import phase8
import pilot

OUT = ROOT / "results/phase8/final"


def schedule():
    rows = phase8.matrix()
    seeds = []
    template = next(row for row in rows if row["id"] == "C-poisson-ssa")
    for seed in range(phase8.SEED, phase8.SEED + 1000):
        try:
            phase8.validate(dict(template, seed=seed))
        except ValueError:
            continue
        seeds.append(seed)
        if len(seeds) == 10:
            break
    assert len(seeds) == 10
    blocks = {}
    for row in rows:
        blocks.setdefault(row["id"].rsplit("-", 1)[0] if not row["id"].startswith("D-") else row["id"], []).append(row)
    rng = random.Random(0x8c2026)
    cases = []
    for point, configs in blocks.items():
        rng.shuffle(configs)
        if point == "C-poisson":
            for repetition, seed in enumerate(seeds, 1):
                ordered = configs.copy()
                rng.shuffle(ordered)
                for row in ordered:
                    case = dict(row, seed=seed)
                    case["preflight"] = phase8.validate(case)
                    cases.append((point, repetition, case))
        else:
            for row in configs:
                for repetition in range(1, 11):
                    cases.append((point, repetition, row))
    assert len(cases) == 550
    return rows, seeds, cases


def source_tree():
    paths = [path for dirname in ("Application", "Core", "cmake", "Drivers", "Middlewares", "tools", "tests")
             for path in (ROOT / dirname).rglob("*") if path.is_file() and "__pycache__" not in path.parts]
    paths += [path for path in ROOT.iterdir() if path.is_file()]
    paths += [Path(__file__).resolve(), ROOT / "results/phase8/pilot/pilot.py"]
    return {path.relative_to(ROOT).as_posix(): phase8.digest(path) for path in sorted(paths)}


def json_read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def save_csv(path, rows):
    with path.open("x", newline="", encoding="utf8") as stream:
        if rows:
            keys = list(dict.fromkeys(key for row in rows for key in row))
            writer = csv.DictWriter(stream, keys)
            writer.writeheader()
            writer.writerows(rows)


def command_version(command):
    result = subprocess.run(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return result.stdout.strip()


def prepare():
    matrix, seeds, cases = schedule()
    paths = OUT / "freeze"
    OUT.mkdir(parents=True, exist_ok=True)
    manifest_path = OUT / "experiment-manifest.json"
    current = source_tree()
    fingerprints = hashlib.sha256(json.dumps(current, sort_keys=True).encode()).hexdigest()
    if manifest_path.exists():
        manifest = json_read(manifest_path)
        if manifest["source_tree_sha256"] != fingerprints:
            raise RuntimeError("frozen source differs from current source")
        if len(json_read(OUT / "execution-plan.json")) != len(cases):
            raise RuntimeError("execution plan mismatch")
        return cases
    paths.mkdir()
    for name in ("Core/Inc/FreeRTOSConfig.h", "Core/Src/main.c", "Realtime_Project.ioc",
                 "Application/workload_calibration.c", "Application/sporadic_runtime.h"):
        shutil.copyfile(ROOT / name, paths / Path(name).name)
    git = subprocess.run(["git", "rev-parse", "--show-toplevel"], cwd=ROOT, capture_output=True, text=True)
    git_info = (dict(commit=command_version(["git", "rev-parse", "HEAD"]),
                     status=command_version(["git", "status", "--porcelain=v1", "--untracked-files=normal"]))
                if git.returncode == 0 else dict(commit=None, status="No Git metadata available; frozen by content hashes."))
    phase8.write_json(paths / "source-files.json", current)
    phase8.write_json(paths / "phase8a-matrix.json", matrix)
    phase8.write_json(OUT / "execution-plan.json", [
        dict(sequence=i, point=point, repetition=repetition, **row)
        for i, (point, repetition, row) in enumerate(cases, 1)
    ])
    save_csv(OUT / "experiment-matrix.csv", [
        dict(sequence=i, point=point, repetition=repetition, identifier=row["id"], family=row["id"][0],
             policy=row["policy"], seed=row["seed"], arrival=row["arrival"], interval_us=row["interval_us"],
             periodic=row["periodic"], aperiodic_us=row["aperiodic_us"], reservation_us=row["server_budget_us"],
             server_period_us=row["server_period_us"], duration_us=row["duration_us"], drain_us=row["drain_us"],
             trace_sha256=row["preflight"]["trace_sha256"])
        for i, (point, repetition, row) in enumerate(cases, 1)
    ])
    phase8.write_json(manifest_path, dict(
        source_tree_sha256=fingerprints, git=git_info, created_at=time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        start_unix_s=time.time(), planned_configurations=55, planned_captures=550, poisson_seeds=seeds,
        ordering_seed="0x8c2026", ordering="Familiar fixed point order, randomized policy grouping; Poisson policies interleaved within each seed",
        compiler=command_version(["arm-none-eabi-gcc", "--version"]),
        cmake=command_version(["cmake", "--version"]), ninja=command_version(["ninja", "--version"]),
        programmer=command_version(["STM32_Programmer_CLI", "--version"]), python=platform.python_version(),
        decoder_sha256={name: current["tools/" + name] for name in ("decode_background.py", "decode_rms.py", "sporadic_audit_v2.py")},
        freertos="V10.3.1; exact configuration archived", clock="HSE bypass from 8 MHz MCO; PLL 4/180/2; SYSCLK 180 MHz nominal; TIM2 1 MHz",
        guard_cycles=32768, minimum_grant_cycles=98304,
        calibration="Existing isolated integer fixed-iteration boot calibration, DWT, 32 final samples, 0.5% mean tolerance",
        board="NUCLEO-F446RE", uart="115200 8N1"))
    return cases


def directory_for(sequence, repetition, config):
    return (OUT / "captures" / config["id"][0] / config["id"] /
            f'{config["policy"]}-seed-{config["seed"]}' / f"rep-{repetition:02d}-seq-{sequence:03d}")


def run(args, cases):
    fingerprint = phase8.source_fingerprint()
    stopped_points = set()
    for sequence, (point, repetition, config) in enumerate(cases, 1):
        folder = directory_for(sequence, repetition, config)
        previous = sorted(folder.glob("attempt-*"))
        if previous:
            existing = previous[-1] / "result.json"
            if existing.exists():
                outcome = json_read(existing)
                if outcome["classification"] not in ("complete_valid", "complete_overload"):
                    stopped_points.add(point)
                continue
            stopped_points.add(point)
            print(f"{sequence}: retained interrupted capture; hold {point}", flush=True)
            continue
        if point in stopped_points:
            continue
        attempt = folder / "attempt-01"
        attempt.mkdir(parents=True)
        phase8.write_json(attempt / "manifest.json", dict(config, repetition=repetition, sequence=sequence,
                                                         point=point, preset="Release", source_sha256=fingerprint))
        try:
            build = OUT / "firmware" / config["id"] / str(config["seed"])
            build_image = build / "build/Realtime_Project.elf"
            if not build_image.exists():
                build.mkdir(parents=True, exist_ok=True)
                build_image = phase8.build(config, build, "Release")
            phase8.write_json(attempt / "image-selection.json", dict(path=str(build_image), sha256=phase8.digest(build_image)))
            decoded = phase8.hardware(config, build_image, attempt, args)
            result = phase8.summarize(config, attempt, decoded)
            audit_path = attempt / "sporadic-audit.json"
            if audit_path.exists():
                audit = json_read(audit_path)
                if (audit["config"]["guard"], audit["config"]["min_grant"], audit["config"]["budget"],
                    audit["config"]["period"]) != (32768, 98304, 180*config["server_budget_us"], 180*config["server_period_us"]):
                    raise ValueError("server guard, budget, or period mismatch")
            first_live = build / "live-evidence.json"
            if not first_live.exists():
                pilot.verify_live(config, attempt, build_image, args)
                phase8.write_json(first_live, dict(capture=str(attempt.relative_to(OUT)), image_sha256=phase8.digest(build_image)))
            phase8.write_json(attempt / "result.json", dict(result, sequence=sequence, point=point,
                                                            repetition=repetition, seed=config["seed"]))
            print(f'{sequence:03d}/550 {config["id"]} rep {repetition}: {result["classification"]}', flush=True)
        except (OSError, ValueError, KeyError, IndexError, subprocess.SubprocessError) as error:
            audit_path = attempt / "sporadic-audit.json"
            diagnostic = json_read(audit_path).get("classification") if audit_path.exists() else None
            phase8.write_json(attempt / "result.json", dict(id=config["id"], classification="verification_failed",
                                                            diagnostic=diagnostic, error=str(error), sequence=sequence,
                                                            point=point, repetition=repetition, seed=config["seed"]))
            print(f"{sequence:03d}/550 {config['id']}: failed, hold point {point}: {error}", flush=True)
            # Isolate storage failures to the matched point. Other defects require investigation.
            if diagnostic != "incomplete_or_overflowed" or not json_read(audit_path).get("status", {}).get("dropped"):
                raise
            stopped_points.add(point)


def main():
    global OUT
    parser = argparse.ArgumentParser()
    parser.add_argument("--approve-flash", action="store_true")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--probe")
    parser.add_argument("--serial")
    parser.add_argument("--programmer", default="STM32_Programmer_CLI")
    parser.add_argument("--timeout", type=float, default=65)
    args = parser.parse_args()
    if args.approve_flash and not (args.probe and args.serial):
        parser.error("--approve-flash requires a local --probe and --serial")
    OUT = args.output.resolve()
    if OUT == ROOT / "results/phase8/final":
        parser.error("choose an output directory outside the archived final dataset")
    cases = prepare()
    if args.approve_flash:
        run(args, cases)


if __name__ == "__main__":
    main()
