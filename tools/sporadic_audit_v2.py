"""Replay compact grants using cohorts with independent activation identities."""

from collections import deque
import csv
import json

MASK = 0xffffffff
VALUE = (1 << 19) - 1
MARKER = b"\r\nSporadic audit v2\r\n"


class InvalidBudget(ValueError):
    pass


def check(condition, message):
    if not condition:
        raise InvalidBudget(message)


def replay(events, snapshots, config, status):
    budget, period, capacity, minimum, limit, chunk = (
        config[name] for name in ("budget", "period", "capacity", "min_grant", "iterations", "chunk"))
    bits = config.get("value_bits", 19)
    check(bits in (19, 20), "invalid audit field width")
    value_mask, extra_mask = (1 << bits) - 1, (1 << (28 - bits)) - 1
    check(0 < minimum <= budget <= min(period, value_mask) and 0 < period < 1 << 31
          and 1 <= capacity <= 16 and 0 < limit <= chunk * extra_mask and chunk == 256, "invalid profile")
    free = deque([(None, budget)])
    pending = {}
    active = None
    last_job = index = charged = merges = peak = preemptions = 0
    completed = []
    stamp = last_raw = None
    failure = snapshots[0]
    anchor = events[0][0] if events else next((item[0][1] for item in snapshots if item[0][0]), 0)
    snapshots = sorted((snap for snap in snapshots if snap[0][0]),
                       key=lambda snap: (snap[0][2], ((snap[0][1] - anchor + (1 << 31)) & MASK) - (1 << 31)))

    def credit():
        return sum(amount for _, amount in free)

    def advance_clock(raw):
        nonlocal stamp, last_raw
        delta = (raw - last_raw) & MASK if last_raw is not None else 0
        check(delta < 1 << 31, "out of order DWT timestamp")
        stamp = raw if stamp is None else stamp + delta
        last_raw = raw

    def snapshot(item):
        words, cohorts = item
        _, raw, _, available, job, remaining, _, grant, used, steps, total, reported_merges, count = words
        advance_clock(raw)
        expected = [(due & MASK, sum(amount for _, amount in group)) for due, group in sorted(pending.items())]
        check(available == credit() and count == len(expected) and cohorts == expected
              and total == charged and reported_merges == merges, "snapshot ledger mismatch")
        failed = item is failure or (failure[0][0] and words[2] >= failure[0][2]
                                    and ((raw - failure[0][1]) & MASK) < 1 << 31)
        if active:
            start, identity, size = active
            expected_used = (failure[0][8] if failed else stamp - start)
            check(grant == size and used == expected_used and job == identity, "active grant snapshot mismatch")
            check(used <= size or (failed and status["failure"] == 2), "overflowed grant without an overrun record")
            expected_index = min(limit, index + steps * chunk)
        else:
            check(grant == used == steps == 0, "unexpected open grant")
            expected_index = index
        check((not job and remaining == 0) or (job >= last_job and remaining == limit - expected_index)
              or (not active and failed and job > last_job and remaining == limit),
              "remaining workload mismatch")

    for ordinal in range(len(events) + 1):
        for item in snapshots:
            if item[0][2] == ordinal:
                snapshot(item)
        if ordinal == len(events):
            break
        raw, payload = events[ordinal]
        advance_clock(raw)
        kind, value, extra = payload >> 28, payload & value_mask, (payload >> bits) & extra_mask
        if kind == 1:
            check(active is None and minimum <= value == credit() and extra > 0, "invalid grant")
            check(not pending or min(pending) > stamp, "overdue credit at grant")
            check(extra == last_job or (index == 0 and extra > last_job), "invalid job order")
            check(not completed or extra > completed[-1], "completed job reissued")
            active = stamp, extra, value
            last_job = extra
        elif kind == 6:
            due = sorted(key for key in pending if key <= stamp)
            groups = [cohort for key in due for cohort in pending.pop(key)]
            check(extra == len(due) > 0 and value == sum(amount for _, amount in groups), "invalid refill")
            free.extend(groups)
        elif 2 <= kind <= 5:
            check(active is not None, "settlement without grant")
            start, job, grant = active
            check(value == stamp - start <= grant, "unaccounted execution")
            check(not pending or min(pending) > stamp, "overdue credit at settlement")
            check(extra <= (limit - index + chunk - 1) // chunk and (not extra or value > 0),
                  "unaccounted workload steps")
            index = min(limit, index + extra * chunk)
            check((kind == 4) == (index == limit), "incorrect completion")
            if kind == 4:
                completed.append(job)
                index = 0
            remaining = value
            while remaining:
                prior, amount = free.popleft()
                check(prior is None or start - prior >= period, "unit reactivated before one period")
                used = min(remaining, amount)
                if amount > used:
                    free.appendleft((prior, amount - used))
                remaining -= used
            if value:
                due = start + period
                if due == stamp:
                    free.append((start, value))
                else:
                    if due not in pending and len(pending) == capacity:
                        tail = max(pending)
                        due = max(tail, due)
                        pending[due] = pending.pop(tail)
                        merges += 1
                    pending.setdefault(due, []).append((start, value))
            charged += value
            peak = max(peak, len(pending))
            preemptions += kind == 2
            active = None
        else:
            raise InvalidBudget("unknown event opcode")
        check(credit() + sum(amount for group in pending.values() for _, amount in group) == budget,
              "budget conservation")
    check(active is None or failure[0][0], "unclosed grant")
    return dict(charged=charged, merges=merges, peak_replenishments=peak, preemptions=preemptions,
                completed_ids=completed)


def hash_words(words):
    result = 2166136261
    for word in words:
        for byte in word.to_bytes(4, "little"):
            result = ((result ^ byte) * 16777619) & MASK
    return result


def validate(raw, output, decode, pairs, *, allow_overload=False):
    mixed, _, data = raw.partition(MARKER)
    report = {}
    classification = "incomplete_or_overflowed"
    try:
        lines = data.decode("ascii").splitlines()
        config, stats, status = map(pairs, lines[:3])
        header = lines.index("cycles,payload")
        footer = pairs(lines[-1])
        cursor = 3 + status["pending"]
        unfinished = ([status["executing"]] if status["executing"] else []) + [
            pairs(line)["unfinished_id"] for line in lines[3:cursor]]
        words = []
        snapshots = []
        for expected in range(3):
            label, payload = lines[cursor].split("=", 1)
            number, *snapshot = map(int, payload.split(","))
            if label != "snapshot" or number != expected or len(snapshot) != 13:
                raise ValueError("invalid terminal snapshot")
            words.extend(snapshot)
            cursor += 1
            cohorts = []
            for _ in range(snapshot[-1]):
                label, payload = lines[cursor].split("=", 1)
                due, amount = map(int, payload.split(","))
                if label != "cohort":
                    raise ValueError("invalid terminal cohort")
                cohorts.append((due, amount))
                words.extend((due, amount))
                cursor += 1
            snapshots.append((snapshot, cohorts))
        label, payload = lines[cursor].split("=", 1)
        terminal = list(map(int, payload.split(",")))
        if label != "terminal" or cursor + 1 != header or len(terminal) != 3 or terminal[2] != 1:
            raise ValueError("missing terminal end record")
        words.extend(terminal)
        events = [tuple(int(word, 16) for word in line.split(",")) for line in lines[header + 1:-1]]
        words.extend(word for event in events for word in event)
        if (not all(len(event) == 2 for event in events) or
                len(events) != config["events"] or len(events) != footer["audit_end"] or
                hash_words(words) != footer["hash"]):
            raise ValueError("incomplete or corrupt audit records")
        report.update(config=config, stats=stats, status=status, footer=footer, snapshots=snapshots,
                      timeout_cycles=terminal[1] if terminal[0] else None, unfinished_ids=unfinished)
        check(snapshots[0][0][0] == bool(status["failure"]) and snapshots[1][0][0] == snapshots[2][0][0] == 1
              and snapshots[2][0][2] == len(events) and terminal[0] == bool(status["timeout"])
              and all(0 <= item[0][2] <= len(events) for item in snapshots), "invalid terminal state")
        check(not status["failure"] or snapshots[0][0][2] == len(events), "ordinary events after fatal stop")
        result = replay(events, snapshots, config, status)
        check(all(result[field] == stats[field] for field in ("charged", "merges", "peak_replenishments", "preemptions")),
              "replay totals mismatch")
        report["replay"] = result
        mixed_ok = decode(mixed, output, unfinished_ids=unfinished)
        decoded = json.loads((output / "run.json").read_text(encoding="utf8"))
        health = decoded["health"]
        with (output / "aperiodic-jobs.csv").open(newline="") as stream:
            check([int(row["job_id"]) for row in csv.DictReader(stream)] == result["completed_ids"],
                  "job telemetry mismatch")
        if status["dropped"] or not mixed_ok or footer["dma_errors"] or footer["dma_rows_at_risk"]:
            classification = "incomplete_or_overflowed"
        elif status["failure"] or status["periodic_active"]:
            classification = "complete_runtime_failure"
        elif (status["timeout"] or unfinished or (allow_overload and decoded["counts"]["rejected"])
              or any(health.get("periodic_" + suffix, 0)
              for suffix in ("misses", "stale", "overruns", "unavailable", "unoffered"))):
            classification = "complete_overload" if allow_overload else "complete_runtime_failure"
        else:
            classification = "complete_valid"
        (output / "sporadic-audit.csv").write_text("\n".join(lines[header:-1]) + "\n", encoding="ascii")
    except InvalidBudget as error:
        report["error"] = str(error)
        classification = "invalid_budget_behavior"
    except (ValueError, IndexError, KeyError, OverflowError) as error:
        report["error"] = str(error)
    report["classification"] = classification
    output.mkdir(parents=True, exist_ok=True)
    (output / "sporadic-audit.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    return classification in ("complete_valid", "complete_overload")
