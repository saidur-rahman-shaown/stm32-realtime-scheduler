"""Build and run reproducible Phase 8 mixed scheduling experiments."""

import argparse
import csv
import hashlib
import itertools
import json
import math
from pathlib import Path
import re
import statistics
import subprocess
import time

import decode_background
import sporadic_audit_v2

ROOT = Path(__file__).resolve().parents[1]
POLICIES = {"bg": 0, "ssa": 2000, "ssb": 2500}
BASE = ((1000, 10000, 10000, 0), (3000, 20000, 20000, 0), (5000, 50000, 50000, 0))
SEED = 0x13579BDF
MASK = 0xffffffff


def spec(identity, policy, **updates):
    return dict(dict(id=identity, policy=policy, periodic=BASE, aperiodic_us=2000,
                     arrival="deterministic", interval_us=10000, seed=SEED, burst_jobs=4,
                     burst_spacing_us=500, burst_period_us=40000,
                     server_budget_us=2000, server_period_us=10000,
                     duration_us=1000000, drain_us=1000000), **updates)


def offsets(config):
    now = index = 0
    seed = config["seed"]
    while now < config["duration_us"]:
        yield now
        model = config["arrival"]
        if model == "burst":
            spacing = config["burst_spacing_us"]
            now += (config["burst_period_us"] - (config["burst_jobs"] - 1) * spacing
                    if index % config["burst_jobs"] == config["burst_jobs"] - 1 else spacing)
        elif model == "poisson":
            seed ^= seed << 13 & MASK
            seed ^= seed >> 17
            seed ^= seed << 5 & MASK
            now += max(1, int(-math.log((seed + .5) / (1 << 32)) * config["interval_us"] + .5))
        else:
            now += config["interval_us"]
        index += 1


def analysis(config):
    periodic = list(config["periodic"])
    tasks = [(period, index, cost, deadline) for index, (cost, period, deadline, _) in enumerate(periodic, 1)]
    if config["policy"] == "sporadic":
        period = config["server_period_us"]
        tasks.append((period, 4, config["server_budget_us"], period))
    tasks.sort()
    bounds = {}
    for i, (_, job, cost, deadline) in enumerate(tasks):
        response = cost
        while response <= deadline:
            updated = cost + sum(((response + period - 1) // period) * c for period, _, c, _ in tasks[:i])
            if updated == response:
                break
            response = updated
        bounds[str(job)] = response if response <= deadline else None
    return dict(periodic_utilization=sum(c/t for c,t,_,_ in periodic),
                reserved_utilization=sum(c/t for t,_,c,_ in tasks),
                response_bound_us=bounds, ideal_schedulable=all(r is not None for r in bounds.values()))


def validate(config):
    required = set(spec("schema", "background"))
    if required - config.keys() or config.keys() - required - {"preflight"}:
        raise ValueError("missing or unknown experiment configuration fields")
    if not re.fullmatch(r"[a-zA-Z0-9_-]{1,60}", config["id"]) or config["policy"] not in ("background", "sporadic"):
        raise ValueError("invalid experiment identity or policy")
    values = [value for key, value in config.items() if key not in ("id", "policy", "arrival", "periodic", "preflight")]
    if any(type(value) is not int or value <= 0 for value in values):
        raise ValueError("configuration values must be positive integers")
    if (config["arrival"] not in ("deterministic", "poisson", "burst") or config["seed"] > MASK
            or config["interval_us"] > 90000000 or config["burst_period_us"] >= 1 << 31
            or (config["burst_jobs"] - 1) * config["burst_spacing_us"] >= config["burst_period_us"]):
        raise ValueError("invalid arrival process")
    if not 0 < config["duration_us"] + config["drain_us"] <= 5000000:
        raise ValueError("window plus drain exceeds supported horizon")
    if len(config["periodic"]) != 3 or any(len(t) != 4 or any(type(x) is not int for x in t) or
            not (0 < t[0] <= 10000 and 0 < t[2] <= t[1] <= 1000000 and 0 <= t[3] < t[1])
            for t in config["periodic"]):
        raise ValueError("invalid periodic task configuration")
    if not 0 < config["aperiodic_us"] <= 3000:
        raise ValueError("aperiodic budget exceeds supported calibration/encoding range")
    if config["policy"] == "sporadic" and not (
        98304 <= config["server_budget_us"] * 180 <= 1048575 and
        config["server_budget_us"] <= config["server_period_us"] <= 1000000
    ):
        raise ValueError("server reservation is incompatible with grant or clock limits")
    arrivals = list(itertools.islice(offsets(config), 1001))
    duration = config["duration_us"]
    periods = sum(max(0, (duration - offset + period - 1) // period) for _, period, _, offset in config["periodic"])
    estimate = dict(periodic_records=2 * periods, aperiodic_records=len(arrivals),
                    arrival_records=len(arrivals), job_record_capacity=448,
                    # Planning allowances, not formal worst-case event bounds.
                    audit_records_estimate=16 * len(arrivals) + 4 * periods,
                    refill_records_estimate=6 * len(arrivals) + periods, audit_capacity=3072)
    if (len(arrivals) > 255 or 2 * periods + len(arrivals) > 448 or
            config["policy"] == "sporadic" and estimate["audit_records_estimate"] > 3072):
        raise ValueError("capture capacity preflight failed; shorten the common comparison window")
    nominal_interval = (config["burst_period_us"] / config["burst_jobs"]
                        if config["arrival"] == "burst" else config["interval_us"])
    return dict(analysis(config), capacity=estimate, nominal_offered=config["aperiodic_us"] / nominal_interval,
                planned_offered=len(arrivals) * config["aperiodic_us"] / duration,
                trace_sha256=hashlib.sha256(json.dumps(arrivals).encode()).hexdigest())


def matrix():
    rows = []
    for interval in (40000, 20000, 10000, 8000, 5000, 4000, 3000, 2500):
        for label, budget in POLICIES.items():
            rows.append(spec(f"A-{interval}-{label}", "sporadic" if budget else "background",
                             server_budget_us=budget or 2000, interval_us=interval))
    for index, costs in enumerate(((1000, 3000, 5000), (2000, 4000, 5000), (2000, 6000, 10000),
                                  (3000, 7000, 10000), (4000, 9000, 10000)), 1):
        for label, budget in POLICIES.items():
            rows.append(spec(f"B-{index}-{label}", "sporadic" if budget else "background",
                             server_budget_us=budget or 2000,
                             periodic=tuple((cost, *task[1:]) for cost, task in zip(costs, BASE))))
    for model in ("deterministic", "poisson", "burst"):
        for label, budget in POLICIES.items():
            rows.append(spec(f"C-{model}-{label}", "sporadic" if budget else "background",
                             server_budget_us=budget or 2000, arrival=model))
    for budget in (1000, 1500, 2000, 2250, 2500, 3000, 4000):
        rows.append(spec(f"D-{budget}", "sporadic", server_budget_us=budget))
    # Compare all members of each point with the same window.
    for row in rows:
        for duration in (1000000, 500000, 250000, 125000):
            row["duration_us"] = duration
            conservative = dict(row, policy="sporadic")
            try:
                validate(conservative)
            except ValueError:
                continue
            break
        row["preflight"] = validate(row)
    return rows


def write_json(path, value):
    with path.open("x", encoding="utf8") as stream:
        json.dump(value, stream, indent=2)
        stream.write("\n")


def run_command(args, log):
    with log.open("xb") as stream:
        subprocess.run(args, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT, check=True)


def header(config):
    lines = [f'#define MIXED_ID "{config["id"]}"']
    for index, task in enumerate(config["periodic"], 1):
        lines.append(f"#define MIXED_TASK{index} " + ", ".join(f"{value}U" for value in task))
    for name in ("aperiodic_us", "interval_us", "seed", "burst_jobs", "burst_spacing_us",
                 "burst_period_us", "server_budget_us", "server_period_us", "duration_us", "drain_us"):
        lines.append(f"#define MIXED_{name.upper()} {config[name]}U")
    return "\n".join(lines) + "\n"


def build(config, directory, preset):
    settings = directory / "config.h"
    settings.write_text(header(config), encoding="ascii")
    binary = directory / "build"
    build_args = ["cmake", "--preset", preset, "-B", str(binary), f"-DREALTIME_PHASE8_CONFIG={settings}",
                  f'-DREALTIME_EXPERIMENT={config["policy"]}', f'-DREALTIME_ARRIVAL_MODEL={config["arrival"]}',
                  "-DREALTIME_BACKGROUND_CHUNKED=ON", "-DREALTIME_SPORADIC_MIN_USEFUL_CYCLES=65536"]
    write_json(directory / "build-command.json", build_args)
    run_command(build_args, directory / "configure.log")
    run_command(["cmake", "--build", str(binary)], directory / "build.log")
    return binary / "Realtime_Project.elf"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def source_fingerprint():
    folders = ("Application", "Core", "cmake", "Drivers", "Middlewares")
    files = [path for folder in folders for path in (ROOT / folder).rglob("*") if path.is_file()]
    files += [ROOT / name for name in ("CMakeLists.txt", "CMakePresets.json", "Realtime_Project.ioc",
                                       "STM32F446XX_FLASH.ld", "startup_stm32f446xx.s")]
    files += sorted((ROOT / "tools").glob("*.py"))
    digestor = hashlib.sha256()
    for path in sorted(files):
        digestor.update(path.relative_to(ROOT).as_posix().encode() + b"\0")
        digestor.update(hashlib.sha256(path.read_bytes()).digest())
    return digestor.hexdigest()


def hardware(config, image, directory, args):
    import serial

    flash = image.with_suffix(".bin")
    hot = [args.programmer, "-c", "port=SWD", f"sn={args.probe}", "mode=HOTPLUG", "freq=1000"]
    under = ["mode=UR" if word == "mode=HOTPLUG" else word for word in hot]
    upload = directory / "flash-readback.bin"
    size = str(flash.stat().st_size)
    before = directory / "flash-before.bin"
    run_command(hot + ["-u", "0x08000000", size, str(before)], directory / "pre-readback.log")
    programmed = flash.read_bytes() != before.read_bytes()
    if programmed:
        run_command(under + ["-w", str(image), "-v"], directory / "programmer.log")
        if "Download verified successfully" not in (directory / "programmer.log").read_text(errors="replace"):
            raise ValueError("programmer did not confirm verification")
        run_command(hot + ["-u", "0x08000000", size, str(upload)], directory / "readback.log")
        if flash.read_bytes() != upload.read_bytes():
            raise ValueError("independent flash readback mismatch")
    write_json(directory / "firmware.json", dict(elf_sha256=digest(image), flash_sha256=digest(flash),
                                               independent_match=True, programmed=programmed, serial=args.serial))
    # Open the UART before asserting NRST for the run of record.
    marker = (rb"audit_end=\d+,hash=\d+,dma_errors=\d+,dma_rows_at_risk=\d+\r?\n"
              if config["policy"] == "sporadic" else rb"periodic_unoffered=\d+\r?\n")
    tail = b""
    complete = False
    with serial.Serial(args.serial, 115200, timeout=.15) as port, (directory / "raw-telemetry.bin").open("xb") as stream:
        port.reset_input_buffer()
        run_command(hot + ["-hardRst"], directory / "reset.log")
        end = time.monotonic() + args.timeout
        while time.monotonic() < end:
            data = port.read(port.in_waiting or 1)
            stream.write(data)
            tail = (tail + data)[-8192:]
            if re.search(rb"(?:Mixed|Background) experiment setup failed", tail):
                raise ValueError("firmware reported a startup calibration or capture setup failure")
            if re.search(marker, tail):
                complete = True
                break
    if not complete:
        raise ValueError("UART capture timed out before the footer")
    raw = (directory / "raw-telemetry.bin").read_bytes()
    if f'Phase 8 experiment={config["id"]}\r\n'.encode() not in raw:
        raise ValueError("experiment identity mismatch in UART capture")
    run_command(hot + ["-r32", "0xE000ED24", "12"], directory / "fault-registers.log")
    regs = re.search(r"0xE000ED24\s*:\s*([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8})\s+([0-9a-fA-F]{8})",
                     (directory / "fault-registers.log").read_text(errors="replace"))
    if regs is None or any(int(value, 16) for value in regs.groups()[1:]):
        raise ValueError("fault registers unavailable or nonzero")
    if config["policy"] == "sporadic":
        if not sporadic_audit_v2.validate(raw, directory, decode_background.decode, decode_background.pairs,
                                          allow_overload=True):
            raise ValueError("independent budget audit failed")
    elif not decode_background.decode(raw, directory):
        raise ValueError("mixed telemetry accounting failed")
    decoded = json.loads((directory / "run.json").read_text())
    captured = decoded["config"]
    expected_arrivals = list(offsets(config))
    with (directory / "arrivals.csv").open(newline="") as stream:
        arrival_offsets = [(int(row["scheduled_arrival_us"]) - captured["epoch_us"]) & MASK
                           for row in csv.DictReader(stream)]
    timing_fields = ("seed", "interval_us", "burst_jobs", "burst_spacing_us", "burst_period_us")
    if (any(captured[name] != config[name] for name in timing_fields) or
            captured["model"] != ("deterministic", "poisson", "burst").index(config["arrival"]) or
            ((captured["cutoff_us"] - captured["epoch_us"]) & MASK) != config["duration_us"] or
            decoded["counts"]["planned"] != len(expected_arrivals) or
            arrival_offsets != expected_arrivals[:len(arrival_offsets)]):
        raise ValueError("capture configuration mismatch")
    calibration = [line for line in (directory / "boot-report.txt").read_text(errors="replace").splitlines()
                   if re.fullmatch(r"[0-9.]+,(?:[^,]+,){7}(?:OK|OUT_OF_TOLERANCE)", line)]
    if not calibration or any(not line.endswith(",OK") for line in calibration):
        raise ValueError("startup calibration unavailable or failed")
    (directory / "calibration.csv").write_text(
        "budget_ms,target_cycles,iterations,min_cycles,mean_cycles,max_cycles,stddev_cycles,error_pct,status\n"
        + "\n".join(calibration) + "\n", encoding="ascii")
    return decoded


def summarize(config, directory, run):
    counts, health = run["counts"], run["health"]
    audit = directory / "sporadic-audit.json"
    audit = json.loads(audit.read_text()) if audit.exists() else {}
    stats = audit.get("stats", {})
    drain = (run["config"]["drain_observed_us"] - run["config"]["cutoff_us"]) & MASK
    with (directory / "aperiodic-jobs.csv").open(newline="") as stream:
        jobs = list(csv.DictReader(stream))
    with (directory / "periodic-jobs.csv").open(newline="") as stream:
        periodic = list(csv.DictReader(stream))
    timely = counts["completed_at_cutoff"]
    completed = counts["completed_final"]
    unfinished = counts["admitted"] - completed - counts["cancelled"]
    drops = sum(health.get("periodic_" + key, 0) for key in ("stale", "overruns", "unavailable", "unoffered"))
    result = dict(id=config["id"], classification=audit.get("classification",
                  "complete_overload" if unfinished or counts["rejected"] or drops or health["periodic_misses"] else "complete_valid"),
                  **counts, unfinished=unfinished, drain_us=drain,
                  periodic_deadline_misses=health["periodic_misses"], periodic_release_drops=drops,
                  planned_offered_load=validate(config)["planned_offered"],
                  realized_offered_load=counts["offered"] * config["aperiodic_us"] / config["duration_us"],
                  window_jobs_per_sec=timely * 1000000 / config["duration_us"],
                  drain_jobs_per_sec=(completed - timely) * 1000000 / drain if drain else None,
                  completion_ratio=completed / max(1, counts["offered"]),
                  admission_ratio=counts["admitted"] / max(1, counts["offered"]),
                  rejection_ratio=counts["rejected"] / max(1, counts["offered"]),
                  scheduled_cycles=sum(int(row["scheduled_in_cycles"]) for row in jobs),
                  periodic_scheduled_cycles=sum(int(row["scheduled_in_cycles"]) for row in periodic if row["event"] == "complete"),
                  aperiodic_dispatches=sum(int(row["dispatches"]) for row in jobs),
                  periodic_dispatches=sum(int(row["dispatches"]) for row in periodic if row["event"] == "complete"),
                  aperiodic_preemptions=sum(int(row["preemptions"]) for row in jobs),
                  charged_cycles=stats.get("charged"), computational_sample_cycles=stats.get("chunk_cycles"),
                  calibrated_aperiodic_iterations=run["config"]["iterations"],
                  background_workload_bracket_cycles=sum(int(row["scheduled_in_cycles"]) for row in jobs)
                  if config["policy"] == "background" else None,
                  budget_suspensions=stats.get("suspensions"), audit_records=audit.get("config", {}).get("events"))
    for name in ("heap_min", "reporter_stack_words", "server_stack_words", "background_stack_words",
                 "task1_stack_words", "task2_stack_words", "task3_stack_words"):
        result[name] = audit.get("status", {}).get(name, run.get("resources", {}).get(name))
    def distribution(name, data):
        data = sorted(data)
        for key, value in zip(("min", "mean", "max", "stddev", "p95", "p99"),
                              (data[0], statistics.mean(data), data[-1], statistics.pstdev(data),
                               data[math.ceil(.95 * len(data)) - 1], data[math.ceil(.99 * len(data)) - 1]) if data else (None,) * 6):
            result[f"{name}_{key}"] = value
    for name in ("response_from_actual_us", "initial_wait_us", "scheduled_in_us"):
        distribution(name, (float(row[name]) for row in jobs))
    for task in ("1", "2", "3"):
        complete = [row for row in periodic if row["event"] == "complete" and row["task_id"] == task]
        for name in ("response_us", "release_to_start_us", "scheduled_in_cycles"):
            distribution(f"task{task}_{name}", (float(row[name]) for row in complete))
    audit_file = directory / "sporadic-audit.csv"
    if audit_file.exists():
        with audit_file.open() as stream:
            opcodes = [int(row["payload"], 16) >> 28 for row in csv.DictReader(stream)]
        result.update(grants=opcodes.count(1), guard_stops=opcodes.count(3), preemptions=opcodes.count(2),
                      refill_batches=opcodes.count(6), replenishment_peak=stats["peak_replenishments"],
                      replenishment_merges=stats["merges"])
    return result


def aggregate(root, path):
    rows = []
    for attempt in sorted(root.glob("*/*/attempt-*")):
        manifest = json.loads((attempt / "manifest.json").read_text()) if (attempt / "manifest.json").exists() else {}
        result = attempt / "result.json"
        rows.append(dict(attempt=str(attempt.relative_to(root)), **(
            json.loads(result.read_text()) if result.exists() else dict(id=manifest.get("id"), classification="interrupted"))))
    with path.open("x", newline="", encoding="utf8") as stream:
        fields = list(dict.fromkeys(key for row in rows for key in row))
        if fields:
            writer = csv.DictWriter(stream, fields)
            writer.writeheader()
            writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("dry-run", "build", "run", "summarize"))
    parser.add_argument("--output", type=Path, required=True)
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--id", action="append")
    selection.add_argument("--config", type=Path)
    parser.add_argument("--repeats", type=int, default=1)
    parser.add_argument("--preset", choices=("Debug", "Release"), default="Release")
    parser.add_argument("--approve-flash", action="store_true")
    parser.add_argument("--probe")
    parser.add_argument("--serial")
    parser.add_argument("--programmer", default="STM32_Programmer_CLI")
    parser.add_argument("--timeout", type=float, default=90)
    args = parser.parse_args()
    if args.repeats < 1 or args.timeout <= 0:
        parser.error("repeats and timeout must be positive")
    if args.command == "run" and not (args.approve_flash and args.probe and args.serial and (args.id or args.config)):
        parser.error("run requires explicit flash approval, probe, serial port, and experiment selection")
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=True)
    if args.command == "summarize":
        aggregate(root, root / f"summary-{time.time_ns()}.csv")
        return
    rows = [json.loads(args.config.read_text())] if args.config else matrix()
    if args.id:
        rows = [row for row in rows if row["id"] in args.id]
        if set(args.id) != {row["id"] for row in rows}:
            parser.error("unknown experiment id")
    for row in rows:
        row["preflight"] = validate(row)
    if args.command == "dry-run":
        write_json(root / "matrix.json", rows)
        with (root / "matrix.csv").open("x", newline="", encoding="utf8") as stream:
            fields = ("id", "policy", "arrival", "interval_us", "seed", "server_budget_us", "server_period_us",
                      "duration_us", "drain_us", "periodic", "aperiodic_us")
            writer = csv.writer(stream)
            writer.writerow((*fields, "reserved_utilization", "ideal_schedulable", "response_bound_us",
                             "nominal_offered", "planned_offered", "audit_records_estimate"))
            for row in rows:
                plan = row["preflight"]
                writer.writerow([row[key] for key in fields] + [plan[key] for key in (
                    "reserved_utilization", "ideal_schedulable", "response_bound_us", "nominal_offered", "planned_offered"
                )] + [plan["capacity"]["audit_records_estimate"]])
        return
    fingerprint = source_fingerprint()
    for config in rows:
        manifest = json.loads(json.dumps(dict(config, preset=args.preset, source_sha256=fingerprint)))
        for repeat in range(1, args.repeats + 1):
            slot = root / config["id"] / f"{args.command}-{repeat:03d}"
            previous = sorted(slot.glob("attempt-*"))
            for attempt in previous:
                prior = attempt / "manifest.json"
                if prior.exists() and json.loads(prior.read_text()) != manifest:
                    parser.error(f"configuration differs from existing attempt {attempt}")
            if any((attempt / "result.json").exists() and
                   json.loads((attempt / "result.json").read_text())["classification"] in (
                       "built", "complete_valid", "complete_overload") for attempt in previous):
                continue
            attempt = slot / f"attempt-{len(previous)+1:03d}"
            attempt.mkdir(parents=True)
            write_json(attempt / "manifest.json", manifest)
            try:
                elf = build(config, attempt, args.preset)
                result = (summarize(config, attempt, hardware(config, elf, attempt, args))
                          if args.command == "run" else
                          dict(id=config["id"], classification="built", elf_sha256=digest(elf)))
                write_json(attempt / "result.json", result)
            except (OSError, ImportError, ValueError, KeyError, subprocess.SubprocessError) as error:
                audit = attempt / "sporadic-audit.json"
                classification = json.loads(audit.read_text())["classification"] if audit.exists() else "verification_failed"
                if classification in ("complete_valid", "complete_overload"):
                    classification = "verification_failed"
                write_json(attempt / "result.json", dict(id=config["id"], classification=classification, error=str(error)))
                parser.exit(1, f"{attempt}: {error}\n")


if __name__ == "__main__":
    main()
