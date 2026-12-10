"""Check the grant and replenishment audit in a Phase 7B UART capture."""

import argparse
import csv
import io
import json
from collections import deque
from pathlib import Path

from decode_background import decode, pairs
import sporadic_audit_v2


MARKER = b"\r\nSporadic audit v1\r\n"
MASK = (1 << 32) - 1
GRANT, PREEMPT, CHECKPOINT, COMPLETE, ABORT, REFILL, ALARM, PARK, DONE, FAILURE, CUTOFF, PENDING, END = range(1, 14)
FIELDS = ("seq", "kind", "cycles", "job", "value", "detail", "depth")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def checksum(rows):
    result = 2166136261
    for row in rows:
        for name in FIELDS:
            for byte in row[name].to_bytes(4, "little"):
                result = ((result ^ byte) * 16777619) & MASK
    return result


def replay(rows, budget, period, capacity, min_grant, iterations):
    """Each cohort has an original activation and a count of indistinguishable units."""
    require(0 < min_grant < budget <= period < 1 << 31 and 1 <= capacity <= 16 and iterations > 0,
            "invalid audit profile")
    free = deque([(None, budget)])
    outstanding = {}
    active = None
    cutoff_pending = None
    cutoff_observed = []
    completes = []
    peak = merges = charges = preemptions = parks = alarm_latency = 0
    alarm = None
    last_raw = time = 0
    refill_batch = None
    job_done = False
    ended = False
    failed = False

    def available():
        return sum(amount for _, amount in free)

    def conserved():
        return available() + sum(amount for cohorts in outstanding.values() for _, amount in cohorts)

    def audited_pending():
        return [(due, sum(amount for _, amount in outstanding[due])) for due in sorted(outstanding)]

    for index, row in enumerate(rows):
        kind, raw, job, value, detail, depth = (row[name] for name in FIELDS[1:])
        require(row["seq"] == index and not ended, f"event sequence at row {index}")
        delta = (raw - last_raw) & MASK
        require(index == 0 or delta < 1 << 31, f"clock order at row {index}")
        time = raw if index == 0 else time + delta
        last_raw = raw
        require(conserved() == budget, f"budget conservation at row {index}")
        if kind != REFILL:
            refill_batch = None
        if kind == GRANT:
            require(active is None and job > 0 and value > min_grant, f"ineligible grant at row {index}")
            require(not outstanding or min(outstanding) > time, f"overdue credit at grant {index}")
            require(value == available() and detail == budget - value and depth == len(outstanding),
                    f"grant credit at row {index}")
            active = (time, job, value)
            job_done = False
        elif kind in (PREEMPT, CHECKPOINT, COMPLETE, ABORT):
            require(active is not None and active[1] == job, f"orphan stop at row {index}")
            start, _, grant = active
            require(value == time - start and value <= grant, f"unaccounted execution at row {index}")
            require(job_done == (kind == COMPLETE), f"completion/stop mismatch at row {index}")
            require(not outstanding or min(outstanding) > time, f"overdue credit at stop {index}")
            remaining = value
            while remaining:
                prior, amount = free.popleft()
                require(prior is None or start - prior >= period,
                        f"unit activated before a full period at row {index}")
                spent = min(remaining, amount)
                if spent != amount:
                    free.appendleft((prior, amount - spent))
                remaining -= spent
            if value:
                due = time + period - value
                if due == time:
                    free.append((start, value))
                else:
                    if due not in outstanding and len(outstanding) == capacity:
                        latest = max(outstanding)
                        due = max(latest, due)
                        outstanding[due] = outstanding.pop(latest)
                        merges += 1
                    outstanding.setdefault(due, []).append((start, value))
            require(detail == available() and depth == len(outstanding), f"stop balance at row {index}")
            peak = max(peak, depth)
            charges += value
            preemptions += kind == PREEMPT
            if alarm is not None:
                alarm_latency = max(alarm_latency, time - alarm)
            active = alarm = None
        elif kind == REFILL:
            if refill_batch is None:
                refill_batch = (time, len(outstanding))
            require(refill_batch == (time, depth), f"replenishment batch depth at row {index}")
            require(outstanding, f"unexpected replenishment at row {index}")
            due = min(outstanding)
            require(due & MASK == value and due <= time, f"premature or wrong replenishment at row {index}")
            cohorts = outstanding.pop(due)
            require(sum(amount for _, amount in cohorts) == detail, f"replenishment amount at row {index}")
            for activation, amount in cohorts:
                require(due >= activation + period, f"unit credited before its period at row {index}")
                free.append((activation, amount))
        elif kind == ALARM:
            require(active is not None and active[1] == job and alarm is None and detail == time - active[0],
                    f"stale or mismatched budget alarm at row {index}")
            alarm = time
        elif kind == PARK:
            require(active is None and value == available() <= min_grant and outstanding,
                    f"spurious park at row {index}")
            parks += 1
        elif kind == DONE:
            require(active is not None and active[1] == job and not job_done and value == iterations,
                    f"unexpected completion or iteration count at row {index}")
            require(not completes or job > completes[-1], f"completion FIFO at row {index}")
            completes.append(job)
            job_done = True
        elif kind == CUTOFF:
            require(cutoff_pending is None, "duplicate cutoff")
            cutoff_pending = [(due & MASK, amount) for due, amount in audited_pending()]
            require(value == (time - active[0] if active else 0) and detail == available()
                    and depth == len(outstanding), f"cutoff snapshot at row {index}")
        elif kind == PENDING:
            cutoff_observed.append((value, detail))
        elif kind == END:
            require(value == charges and detail == available(), f"final balance at row {index}")
            require(active is None or failed, "grant still open at end")
            ended = True
        elif kind == FAILURE:
            failed = True
        else:
            raise ValueError(f"unknown event {kind} at row {index}")

    require(ended and cutoff_pending is not None and cutoff_observed == cutoff_pending,
            "incomplete cutoff or end snapshot")
    return dict(charged=charges, peak_replenishments=peak, merges=merges, preemptions=preemptions,
                suspensions=parks, max_alarm_to_stop=alarm_latency, completed_ids=completes, failed=failed)


def validate(raw, output):
    if sporadic_audit_v2.MARKER in raw or MARKER not in raw:
        return sporadic_audit_v2.validate(raw, output, decode, pairs)
    mixed, delimiter, section = raw.partition(MARKER)
    require(delimiter, "missing Sporadic audit marker")
    lines = section.decode("ascii").splitlines()
    require(len(lines) >= 5, "truncated audit")
    config, stats, status = map(pairs, lines[:3])
    header = lines.index(",".join(FIELDS))
    footer = pairs(lines[-1])
    unfinished = ([status["executing"]] if status["executing"] else []) + [
        pairs(line)["unfinished_id"] for line in lines[3:header]
    ]
    require(len(lines[3:header]) == status["pending"], "unfinished FIFO snapshot incomplete")
    rows = [{name: int(row[name]) for name in FIELDS}
            for row in csv.DictReader(io.StringIO("\n".join(lines[header:-1])))]
    require(len(rows) == config["events"] == footer["audit_end"], "missing audit rows")
    require(checksum(rows) == footer["hash"], "audit checksum mismatch")
    replayed = replay(rows, config["budget"], config["period"], config["capacity"],
                     config["min_grant"], config["iterations"])
    require(all(replayed[field] == stats[field] for field in (
        "charged", "peak_replenishments", "merges", "preemptions", "suspensions")), "replay totals mismatch")
    require(replayed["max_alarm_to_stop"] == status["max_alarm_to_stop"], "alarm latency mismatch")
    mixed_ok = decode(mixed, output, unfinished_ids=unfinished)
    periodic_health = json.loads((output / "run.json").read_text(encoding="utf-8"))["health"]
    periodic_ok = not any(periodic_health.get(name, 0) for name in (
        "periodic_misses", "periodic_stale", "periodic_overruns", "periodic_unavailable", "periodic_unoffered"
    ))
    with (output / "aperiodic-jobs.csv").open(newline="") as jobs:
        require([int(row["job_id"]) for row in csv.DictReader(jobs)] == replayed["completed_ids"],
                "audit and job telemetry disagree")
    (output / "sporadic-audit.csv").write_text("\n".join(lines[header:-1]) + "\n", encoding="ascii")
    (output / "sporadic-audit.json").write_text(json.dumps(dict(
        config=config, stats=stats, status=status, footer=footer, replay=replayed,
        unfinished_ids=unfinished), indent=2) + "\n", encoding="utf-8")
    return mixed_ok and periodic_ok and not replayed["failed"] and not any(
        status[key] for key in ("failure", "overruns", "dropped", "timeout", "periodic_active")
    ) and not any(footer[key] for key in ("dma_errors", "dma_rows_at_risk")) and not unfinished


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        ok = validate(args.capture.read_bytes(), args.output)
    except (ValueError, KeyError, OverflowError) as error:
        parser.exit(1, f"Invalid Sporadic Server capture: {error}\n")
    if not ok:
        parser.exit(1, "Capture contains verification failures. See sporadic-audit.json.\n")


if __name__ == "__main__":
    main()
