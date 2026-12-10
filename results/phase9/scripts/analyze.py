"""Reconstruct Phase 9 tables from immutable Phase 8 decoded captures."""
import argparse
from collections import Counter, defaultdict
import csv
from fractions import Fraction
import hashlib
import itertools
import json
import math
import os
from pathlib import Path
import statistics as st
import sys

from scipy.stats import t

PHASE9 = Path(__file__).resolve().parents[1]
OUT = Path(os.environ["STM32_PHASE9_OUTPUT"]).resolve() if "STM32_PHASE9_OUTPUT" in os.environ else PHASE9
ROOT = PHASE9.parents[1]
DATA = ROOT / "results/phase8/final"
sys.path.insert(0, str(ROOT / "tools"))
from sporadic_audit_v2 import replay

POLICIES = {"bg": "Background", "ssa": "Server A", "ssb": "Server B", "reservation": "Sporadic Server"}
MASK = (1 << 32) - 1


def read(name):
    with name.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def js(name):
    return json.loads(name.read_text(encoding="utf-8-sig"))


def write(name, rows):
    with (OUT / "tables" / (name + ".csv")).open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, list(dict.fromkeys(key for row in rows for key in row)))
        writer.writeheader()
        writer.writerows(rows)


def verify():
    entries = {}
    for line in (DATA / "checksums.sha256").read_text().splitlines():
        digest, name = line.split("  ", 1)
        if name in entries:
            raise ValueError(f"Duplicate checksum entry {name}")
        entries[name] = digest
    actual = {f.relative_to(DATA).as_posix() for f in DATA.rglob("*") if f.is_file()} - {"checksums.sha256"}
    if actual != entries.keys():
        raise ValueError(f"Manifest coverage differs: {actual ^ entries.keys()}")
    for name, digest in entries.items():
        with (DATA / name).open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
                raise ValueError(f"SHA-256 mismatch {name}")
    return len(entries)


def reference(cfg):
    # Observed firmware order for this matrix is T1 > server > T2 > T3.
    tasks = [(i, c, period, deadline) for i, (c, period, deadline, _) in enumerate(cfg["periodic"], 1)]
    up = sum(Fraction(c, period) for _, c, period, _ in tasks)
    reservation = Fraction(0)
    if cfg["policy"] == "sporadic":
        q, period = cfg["server_budget_us"], cfg["server_period_us"]
        reservation = Fraction(q, period)
        tasks.insert(1, (4, q, period, period))
    assert all(a[2] <= b[2] for a, b in itertools.pairwise(tasks))
    bounds = {}
    for index, (task, cost, _, deadline) in enumerate(tasks):
        work = cost
        while work <= deadline:
            demand = cost + sum(-(-work // period) * c for _, c, period, _ in tasks[:index])
            if demand == work:
                break
            work = demand
        bounds[task] = work if work <= deadline else None
    capacity = reservation if reservation else max(Fraction(0), 1-up)
    return bounds, dict(periodic_util=float(up), reservation=float(reservation), reserved_util=float(up+reservation),
                        ll_bound=len(tasks)*(2**(1/len(tasks))-1), ideal=all(v is not None for v in bounds.values()),
                        ideal_jobs_per_s=float(capacity*1_000_000/cfg["aperiodic_us"]))


def describe(values, ci=False):
    values = sorted(v for v in values if v is not None)
    n = len(values)
    if not n:
        return {"n": 0}
    average = st.mean(values)
    sd = st.stdev(values) if n > 1 else None
    margin = float(t.ppf(.975, n-1))*sd/math.sqrt(n) if ci and n > 1 else None
    return dict(n=n, mean=average, median=st.median(values), sd=sd, minimum=values[0], maximum=values[-1],
                p95=values[math.ceil(.95*n)-1], p99=values[math.ceil(.99*n)-1],
                lo=average-margin if margin is not None else None, hi=average+margin if margin is not None else None)


def series(prefix, values, ci=False):
    return {f"{prefix}_{k}": v for k, v in describe(values, ci).items()}


def offset(raw, epoch):
    return (int(raw)-epoch) & MASK


def reconstruct():
    configs = js(DATA / "execution-plan.json")
    verification = {int(r["sequence"]): r for r in read(DATA / "verification-status.csv")}
    archived_prefix = {int(r["sequence"]): r for r in read(DATA / "prefix-summary.csv")}
    runs, per_task, grants, discrepancies, audits = [], [], [], [], []
    jobs_by_point = defaultdict(list)
    for cfg in configs:
        seq = cfg["sequence"]
        status = verification[seq]
        directory = DATA / status["attempt"]
        capture = js(directory / "run.json")
        outcome = js(directory / "result.json")
        clock, counts, health = (capture[k] for k in ("config", "counts", "health"))
        arrivals = read(directory / "arrivals.csv")
        jobs = read(directory / "aperiodic-jobs.csv")
        periodic = read(directory / "periodic-jobs.csv")
        epoch, window = clock["epoch_us"], cfg["duration_us"]
        assert offset(clock["cutoff_us"], epoch) == window
        identifier = cfg["id"]
        family = identifier[0]
        policy = identifier.rsplit("-", 1)[1] if family != "D" else "reservation"
        bounds, ideal = reference(cfg)
        planned = cfg["preflight"]
        assert {str(k): v for k, v in bounds.items()} == planned["response_bound_us"]
        assert ideal["ideal"] == planned["ideal_schedulable"]
        assert all(health[k] == 0 for k in ("metrics_dropped", "metrics_unsent", "arrival_unsent", "dma_errors"))
        assert all(capture["checks"].values()) and not capture["frame_errors"]
        assert status["independent_match"] == "True"
        assert seq == outcome["sequence"] and outcome["classification"] == status["classification"]
        missed = {(j["task_id"], j["job_id"]): j for j in periodic if int(j["deadline_missed"])}
        drops = sum(health[f"periodic_{k}"] for k in ("stale", "overruns", "unavailable", "unoffered"))
        assert len(missed) == health["periodic_misses"] == outcome["periodic_deadline_misses"]
        assert drops == outcome["periodic_release_drops"]
        admitted = [int(j["job_id"]) for j in arrivals if j["status"] == "1"]
        assert len(arrivals) == counts["offered"] and len(admitted) == counts["admitted"]
        assert [int(j["job_id"]) for j in jobs] + capture["unfinished_ids"] == admitted
        assert counts["completed_final"] == len(jobs)
        assert counts["admitted"] == counts["completed_at_cutoff"]+counts["pending_at_cutoff"]+counts["executing_at_cutoff"]
        assert counts["admitted"] == len(jobs)+len(capture["unfinished_ids"])+counts["cancelled"]
        base = dict(sequence=seq, identifier=identifier, family=family, policy=policy, repetition=cfg["repetition"],
                    arrival=cfg["arrival"], seed=cfg["seed"], trace_sha256=planned["trace_sha256"], window_us=window,
                    nominal_offered=planned["nominal_offered"], outcome=status["classification"], **ideal)
        audit_path = directory / "sporadic-audit.json"
        audit = {}
        if audit_path.exists():
            audit = js(audit_path)
            info, hw, stats = (audit[k] for k in ("config", "status", "stats"))
            log = [(int(row["cycles"], 16), int(row["payload"], 16)) for row in read(directory / "sporadic-audit.csv")]
            snapshots = [(words, [tuple(pair) for pair in pairs]) for words, pairs in audit["snapshots"]]
            replayed = replay(log, snapshots, info, hw)
            assert len(log) == info["events"] == audit["footer"]["audit_end"]
            assert replayed["completed_ids"] == [int(j["job_id"]) for j in jobs]
            assert all(replayed[k] == stats[k] for k in ("charged", "merges", "peak_replenishments", "preemptions"))
            assert not any(hw[k] for k in ("failure", "overruns", "dropped", "periodic_active"))
            assert audit["classification"] == status["classification"]
            mask = (1 << info.get("value_bits", 19))-1
            sizes = [word & mask for _, word in log if word >> 28 == 1]
            grants.append(dict(base, grants=len(sizes), grants_per_final_completion=len(sizes)/len(jobs) if jobs else None,
                               minimum_usable=info["min_grant"], guard=info["guard"], **series("grant_cycles", sizes),
                               scheduled=stats["scheduled"], charged=stats["charged"], sampled_chunks=stats["chunk_cycles"],
                               charged_window=stats["charged_window"], scheduled_window=stats["scheduled_window"],
                               charged_outside_sample_ratio=1-stats["chunk_cycles"]/stats["charged"] if stats["charged"] else None,
                               scheduled_outside_charge_ratio=1-stats["charged"]/stats["scheduled"] if stats["scheduled"] else None,
                               suspensions=stats["suspensions"], unusable_credit_suspensions=stats["unusable"],
                               replenishment_merges=stats["merges"], replenishment_peak=stats["peak_replenishments"],
                               cutoff_available_cycles=snapshots[1][0][3], final_available_cycles=snapshots[2][0][3],
                               audit_events=len(log), terminal_snapshots=len(snapshots),
                               terminal_cohorts=sum(len(cohorts) for _, cohorts in snapshots),
                               max_alarm_to_stop_cycles=hw["max_alarm_to_stop"], max_chunk_cycles=hw["max_chunk"],
                               max_alarm_late_us=hw["max_alarm_late_us"]))
            audits.append(audit["classification"])
        else:
            assert cfg["policy"] == "background"
            overloaded = len(capture["unfinished_ids"]) or counts["rejected"] or drops or missed
            assert status["classification"] == ("complete_overload" if overloaded else "complete_valid")
        resources = capture["resources"]
        full_job_latencies = [int(j["response_from_actual_us"]) for j in jobs]
        strict_count = sum(offset(j["completion_us"], epoch) < window for j in jobs)
        if strict_count != counts["completed_at_cutoff"]:
            discrepancies.append(dict(sequence=seq, field="cutoff completed", archived=counts["completed_at_cutoff"], reconstructed=strict_count))
        for view, duration in (("window", window), ("prefix", 250000), ("drain", window)):
            offered = [j for j in arrivals if offset(j["actual_arrival_us"], epoch) < duration]
            accepted = {int(j["job_id"]) for j in offered if j["status"] == "1"}
            if view != "drain":
                selected = [j for j in jobs if offset(j["completion_us"], epoch) < duration and int(j["job_id"]) in accepted]
                completed_ids = {int(j["job_id"]) for j in selected}
                known_started = sum(int(j["job_id"]) in accepted-completed_ids and
                                    offset(j["first_dispatch_us"], epoch) < duration for j in jobs)
                ambiguous = accepted - {int(j["job_id"]) for j in jobs} - set(capture["pending_ids_at_cutoff"])
                executing = None if ambiguous else known_started
                if duration == window and strict_count == counts["completed_at_cutoff"] and clock["cutoff_us"] == clock["cutoff_observed_us"]:
                    executing = counts["executing_at_cutoff"]
                pending = len(accepted)-len(selected)-executing if executing is not None else None
                misses = sum(offset(j["absolute_deadline_us"], epoch) < duration for j in missed.values())
            else:
                selected = [j for j in jobs if offset(j["completion_us"], epoch) >= window]
                pending = executing = misses = None
            if view == "prefix":
                previous = archived_prefix[seq]
                for key, value in (("offered", len(offered)), ("admitted", len(accepted)), ("completed", len(selected))):
                    if int(previous[key]) != value:
                        discrepancies.append(dict(sequence=seq, field=f"prefix {key}", archived=previous[key], reconstructed=value))
            latency = [int(j["response_from_actual_us"]) for j in selected]
            jobs_by_point[identifier, view].extend(latency)
            rejected = len(offered)-len(accepted)
            drain_us = offset(clock["drain_observed_us"], clock["cutoff_us"])
            drain_unfinished = len(capture["unfinished_ids"])
            timeout = audit["status"]["timeout"] if audit else (True if drain_unfinished else False if drain_us < cfg["drain_us"] else None)
            runs.append(dict(base, view=view, interval_us=duration if view != "drain" else drain_us,
                             offered=len(offered) if view != "drain" else 0, admitted=len(accepted) if view != "drain" else 0,
                             rejected=rejected if view != "drain" else 0, completed=len(selected), pending=pending, executing=executing,
                             unfinished=len(accepted)-len(selected) if view != "drain" else drain_unfinished,
                             cancelled=counts["cancelled"] if view == "drain" else None, drain_timeout=timeout if view == "drain" else None,
                             completion_ratio=len(selected)/len(offered) if offered and view != "drain" else None,
                             rejected_ratio=rejected/len(offered) if offered and view != "drain" else None,
                             unfinished_ratio=(len(accepted)-len(selected))/len(offered) if offered and view != "drain" else None,
                             completed_jobs_per_s=len(selected)*1e6/(duration if view != "drain" else drain_us) if drain_us or view != "drain" else None,
                             realized_offered=len(offered)*cfg["aperiodic_us"]/duration if view != "drain" else None,
                             deadline_misses_due=misses, all_capture_misses=len(missed) if view == "window" else None,
                             all_capture_release_drops=drops if view == "window" else None,
                             fifo_peak=counts["peak_pending"], arrival_records=len(arrivals), metrics_peak=health["metrics_peak"],
                             heap_min=resources["heap_min"], reporter_stack_words=resources["reporter_stack_words"],
                             background_stack_words=resources["background_stack_words"] if not audit else None,
                             server_stack_words=audit["status"]["server_stack_words"] if audit else None,
                             task1_stack_words=resources["task1_stack_words"], task2_stack_words=resources["task2_stack_words"],
                             task3_stack_words=resources["task3_stack_words"], calibration_iterations=clock["iterations"],
                             **series("response_us", latency), **series("eventual_response_us", full_job_latencies),
                             **series("wait_us", (int(j["initial_wait_us"]) for j in selected))))
        for task, (_, _, deadline, _) in enumerate(cfg["periodic"], 1):
            records = [j for j in periodic if j["event"] == "complete" and int(j["task_id"]) == task]
            latencies = [offset(j["completion_us"], int(j["scheduled_release_us"])) for j in records]
            per_task.append(dict(base, task=task, deadline_us=deadline, ideal_response_us=bounds[task],
                                 misses=sum(int(k[0]) == task for k in missed), **series("scheduled_response_us", latencies)))
    counts = Counter(row["outcome"] for row in runs if row["view"] == "window")
    model = [r for r in runs if r["view"] == "window" and r["ideal"]]
    assert len(configs) == len(verification) == 550
    assert counts == {"complete_valid": 430, "complete_overload": 120}
    assert Counter(audits) == {"complete_valid": 280, "complete_overload": 110}
    assert len(model) == 500 and not any(r["all_capture_misses"] or r["all_capture_release_drops"] for r in model)
    assert sum(r["all_capture_misses"] or 0 for r in runs) == sum(r["all_capture_release_drops"] or 0 for r in runs) == 970
    return runs, per_task, grants, discrepancies, jobs_by_point


def aggregate(runs, pools):
    groups = defaultdict(list)
    for row in runs:
        groups[row["identifier"], row["view"]].append(row)
    result = []
    fields = ("response_us_mean", "response_us_p95", "response_us_p99", "eventual_response_us_mean", "completion_ratio",
              "rejected_ratio", "unfinished_ratio", "completed_jobs_per_s", "completed", "offered", "unfinished",
              "realized_offered", "deadline_misses_due", "all_capture_misses", "all_capture_release_drops")
    for (identifier, view), group in sorted(groups.items()):
        first = group[0]
        assert len(group) == 10
        row = {key: first[key] for key in ("identifier", "family", "policy", "arrival", "view", "window_us",
                                          "nominal_offered", "periodic_util", "reservation", "ideal_jobs_per_s", "ideal")}
        row["runs"] = len(group)
        for key in fields:
            row.update(series(key, [r.get(key) for r in group], ci=first["arrival"] == "poisson" and view != "drain"))
        row.update(series("pooled_response_us", pools[identifier, view]))
        result.append(row)
    return result


def paired(runs):
    groups = defaultdict(dict)
    for r in runs:
        if r["family"] == "C" and r["arrival"] == "poisson":
            groups[r["view"], r["seed"]][r["policy"]] = r
    differences = []
    for (view, seed), policies in sorted(groups.items()):
        assert set(policies) == {"bg", "ssa", "ssb"} and len({r["trace_sha256"] for r in policies.values()}) == 1
        for a, b in (("ssa", "bg"), ("ssb", "bg"), ("ssb", "ssa")):
            for metric in ("response_us_mean", "response_us_p99", "eventual_response_us_mean", "completion_ratio",
                           "rejected_ratio", "unfinished_ratio"):
                x, y = (policies[k].get(metric) for k in (a, b))
                differences.append(dict(view=view, seed=seed, contrast=f"{a}-{b}", metric=metric,
                                        difference=x-y if x is not None and y is not None else None,
                                        trace_sha256=policies[a]["trace_sha256"], n_a=policies[a]["completed"], n_b=policies[b]["completed"]))
    grouped = defaultdict(list)
    for row in differences:
        grouped[row["view"], row["contrast"], row["metric"]].append(row["difference"])
    summaries = [dict(view=v, contrast=c, metric=m, **describe(samples, ci=v != "drain"))
                 for (v, c, m), samples in sorted(grouped.items())]
    return differences, summaries


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skip-hashes", action="store_true", help="Skip only whole-directory byte verification.")
    args = parser.parse_args()
    for folder in ("analysis", "tables"):
        (OUT / folder).mkdir(parents=True, exist_ok=True)
    verified = None if args.skip_hashes else verify()
    runs, per_task, grants, discrepancies, pools = reconstruct()
    diffs, contrasts = paired(runs)
    for name, rows in (("runs", runs), ("configurations", aggregate(runs, pools)), ("periodic-response", per_task),
                       ("server-grants", grants), ("poisson-pairs", diffs), ("poisson-contrasts", contrasts)):
        write(name, rows)
    theory = {}
    for row in per_task:
        fields = ("identifier", "task", "periodic_util", "reserved_util", "reservation", "ll_bound", "ideal",
                  "ideal_jobs_per_s", "deadline_us", "ideal_response_us")
        theory.setdefault((row["identifier"], row["task"]), {key: row[key] for key in fields})
    for cfg in js(DATA / "execution-plan.json"):
        bounds,_ = reference(cfg)
        if 4 in bounds:
            key = (cfg["id"], 4)
            if key not in theory:
                theory[key] = dict(theory[cfg["id"], 1], task=4, deadline_us=cfg["server_period_us"], ideal_response_us=bounds[4])
    write("theory", list(theory.values()))
    audit = dict(verified_files=verified, captures=550, valid=430, expected_overload=120, server_audits_replayed=len(grants),
                 schedulable=500, schedulable_misses=0, schedulable_drops=0, otherwise_misses=970, otherwise_drops=970,
                 failed_or_incomplete=0, pilot_result_files=len(list((DATA.parent / "pilot").rglob("result.json"))),
                 discrepancies=discrepancies)
    (OUT / "analysis/verification.json").write_text(json.dumps(audit, indent=2)+"\n", encoding="utf-8")
    print(json.dumps(audit, indent=2))


if __name__ == "__main__":
    main()
