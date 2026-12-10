"""Generate Phase 8B tables and standalone SVG figures from retained evidence."""

from collections import defaultdict
import csv
import hashlib
import html
import json
import math
import statistics

import pilot


def rows(path):
    with path.open(newline="", encoding="utf8") as stream:
        return list(csv.DictReader(stream))


def write(name, records):
    if not records:
        return
    keys = list(dict.fromkeys(key for row in records for key in row))
    with (pilot.OUT / name).open("w", newline="", encoding="utf8") as stream:
        writer = csv.DictWriter(stream, keys)
        writer.writeheader()
        writer.writerows(records)


def describe(data):
    data = sorted(data)
    if not data:
        return {}
    return dict(min=data[0], mean=statistics.mean(data), max=data[-1], stddev=statistics.pstdev(data),
                p95=data[math.ceil(.95 * len(data)) - 1], p99=data[math.ceil(.99 * len(data)) - 1])


def prefix(run, arrivals, jobs, periodic):
    origin = run["config"]["epoch_us"]
    window = (run["config"]["cutoff_us"] - origin) & 0xffffffff
    if window < 250000:
        return dict(prefix_status="window shorter than 250 ms")

    def offset(value):
        return (int(value) - origin) & 0xffffffff

    offered = [row for row in arrivals if offset(row["actual_arrival_us"]) < 250000]
    accepted = {int(row["job_id"]) for row in offered if int(row["status"]) == 1}
    completed = [job for job in jobs if offset(job["completion_us"]) < 250000 and int(job["job_id"]) in accepted]
    completed_ids = {int(job["job_id"]) for job in completed}
    known = {int(job["job_id"]): job for job in jobs}
    executing = sum(offset(known[job]["first_dispatch_us"]) < 250000 for job in accepted - completed_ids if job in known)
    ambiguous = (accepted - completed_ids) - known.keys()
    pending_at_cutoff = set(run["pending_ids_at_cutoff"])
    if (window == 250000 and run["config"]["cutoff_observed_us"] == run["config"]["cutoff_us"]
            and len(completed) == run["counts"]["completed_at_cutoff"]):
        pending, executing = run["counts"]["pending_at_cutoff"], run["counts"]["executing_at_cutoff"]
    elif ambiguous - pending_at_cutoff:
        pending = executing = None
    else:
        pending = len(accepted) - len(completed) - executing
    missed = {(row["task_id"], row["job_id"]) for row in periodic
              if row["deadline_missed"] == "1" and offset(row["absolute_deadline_us"]) < 250000}
    return dict(prefix_status="available", prefix_us=250000, offered=len(offered), admitted=len(accepted),
                rejected=len(offered)-len(accepted), completed=len(completed),
                pending=pending, executing=executing, unfinished=len(accepted)-len(completed),
                completion_ratio=len(completed)/len(offered) if offered else None, periodic_deadline_misses=len(missed),
                **{f"response_us_{key}": value for key, value in
                   describe(float(job["response_from_actual_us"]) for job in completed).items()})


def svg(name, title, values, units):
    if not values:
        return
    width = 1100
    height = 140 + 29 * len(values)
    largest = max((abs(value) for _, value in values), default=1.0) or 1.0
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}">',
             '<rect width="100%" height="100%" fill="#ffffff"/>',
             f'<text x="24" y="38" font-size="24" font-family="sans-serif">{html.escape(title)}</text>',
             '<text x="24" y="64" font-size="14" fill="#465565" font-family="sans-serif">Phase 8B pilot observations</text>']
    for index, (label, value) in enumerate(values):
        y = 90 + index * 29
        color = "#3674a5" if "bg" in label else "#147d70" if "ssb" in label else "#9a541f"
        parts.extend([
            f'<text x="24" y="{y+15}" font-size="14" font-family="sans-serif">{html.escape(label)}</text>',
            f'<rect x="230" y="{y}" width="{max(1, 700 * value / largest):.2f}" height="19" fill="{color}"/>',
            f'<text x="950" y="{y+15}" font-size="14" font-family="sans-serif">{value:.3f} {html.escape(units)}</text>',
        ])
    parts.append("</svg>")
    (pilot.OUT / name).write_text("\n".join(parts), encoding="utf8")


def main():
    runs, verifies, capacities, prefix_rows, theory = [], [], [], [], []
    pools = defaultdict(list)
    seeds = defaultdict(list)
    for group, policy, repeat, slot, config in pilot.cases():
        identity = dict(group=group, policy=policy, repeat=repeat, id=config["id"])
        paths = sorted(pilot.slot(config, slot).glob("attempt-*"))
        if not paths:
            verifies.append(dict(identity, classification="not_run"))
        for path in paths:
            status_file = path / "result.json"
            status = pilot.read(status_file) if status_file.exists() else {"classification": "incomplete"}
            firmware = pilot.read(path / "firmware.json") if (path / "firmware.json").exists() else {}
            verifies.append(dict(identity, attempt=str(path.relative_to(pilot.OUT)),
                                  independent_readback=firmware.get("independent_match"), **status))
            if not (path / "run.json").exists():
                continue
            run = pilot.read(path / "run.json")
            preflight = config["preflight"]
            budget_valid = status["classification"] in ("complete_valid", "complete_overload")
            arrivals = rows(path / "arrivals.csv")
            jobs = rows(path / "aperiodic-jobs.csv")
            periodic = rows(path / "periodic-jobs.csv")
            origin = run["config"]["epoch_us"]
            actual_trace = [(int(row["scheduled_arrival_us"]) - origin) & 0xffffffff for row in arrivals]
            trace_hash = hashlib.sha256(json.dumps(actual_trace).encode()).hexdigest()
            misses = {(row["task_id"], row["job_id"]) for row in periodic if row["deadline_missed"] == "1"}
            details = dict(identity, **{k:v for k,v in status.items() if k != "id"},
                           deadline_miss_ids=len(misses),
                           deadline_dedup_matches=len(misses) == run["health"]["periodic_misses"],
                           **{f"release_{name}": run["health"][f"periodic_{name}"]
                              for name in ("stale", "overruns", "unavailable", "unoffered")})
            runs.append(details)
            audit_path = path / "sporadic-audit.json"
            audit = pilot.read(audit_path) if audit_path.exists() else {}
            audit_meta = audit.get("config", {})
            audit_state = audit.get("status", {})
            audit_stats = audit.get("stats", {})
            batches = None
            matured = None
            if (path / "sporadic-audit.csv").exists():
                bits = audit_meta.get("value_bits", 19)
                events = [int(row["payload"], 16) for row in rows(path / "sporadic-audit.csv")]
                batches = sum(word >> 28 == 6 for word in events)
                matured = sum((word & 0x0fffffff) >> bits for word in events if word >> 28 == 6)
            actual_records = run["health"]["metrics_peak"]
            planned = preflight["capacity"]
            rejected = [row for row in arrivals if row["status"] == "2"]
            capacities.append(dict(identity, classification=status["classification"],
                                   predicted_periodic_records=planned["periodic_records"],
                                   predicted_aperiodic_records=planned["aperiodic_records"],
                                   predicted_arrivals=planned["arrival_records"],
                                   predicted_audit=planned["audit_records_estimate"] if policy != "bg" else None,
                                   predicted_refills=planned["refill_records_estimate"] if policy != "bg" else None,
                                   actual_job_peak=actual_records, job_headroom=448-actual_records,
                                   actual_arrivals=len(arrivals), arrival_headroom=1000-len(arrivals),
                                   fifo_peak=run["counts"]["peak_pending"],
                                   rejects_at_capacity=all(int(row["occupancy"]) == 64 for row in rejected),
                                   replenishment_peak=audit_stats.get("peak_replenishments"),
                                   mature_replenishment_batches=batches, matured_replenishments=matured,
                                   actual_audit=audit_meta.get("events"),
                                   audit_headroom=3072-audit_meta["events"] if "events" in audit_meta else None,
                                   terminal_available=bool(audit.get("snapshots")) if policy != "bg" else None,
                                   heap_min=audit_state.get("heap_min", run.get("resources", {}).get("heap_min")),
                                   reporter_stack_words=audit_state.get("reporter_stack_words",
                                                                       run.get("resources", {}).get("reporter_stack_words")),
                                   aperiodic_stack_words=audit_state.get("server_stack_words",
                                                                          run.get("resources", {}).get("background_stack_words")),
                                   **{f"task{i}_stack_words": run.get("resources", {}).get(f"task{i}_stack_words") for i in (1,2,3)}))
            theory.append(dict(identity, classification=status["classification"], seed=config["seed"],
                               trace_sha256=trace_hash, planned_trace_sha256=preflight["trace_sha256"],
                               periodic_utilization=preflight["periodic_utilization"],
                               aperiodic_nominal_offered=preflight["nominal_offered"],
                               aperiodic_realized_offered=run["counts"]["offered"] * config["aperiodic_us"] / config["duration_us"],
                               server_reserved=config["server_budget_us"]/config["server_period_us"] if policy != "bg" else 0,
                               ideal_response_us=preflight["response_bound_us"],
                               ideal_schedulable=preflight["ideal_schedulable"],
                               observed_misses=status.get("periodic_deadline_misses"),
                               observed_drops=status.get("periodic_release_drops"),
                               observed_window_jobs_per_sec=status.get("window_jobs_per_sec")))
            if budget_valid:
                prefix_rows.append(dict(identity, **prefix(run, arrivals, jobs, periodic)))
                pools[group, policy].append((status, jobs))
                if group == "P5":
                    seeds[config["seed"]].append(trace_hash)
    config_summary = []
    charts = defaultdict(list)
    for (group, policy), captured in pools.items():
        label = f"{group} {policy}"
        totals = {field: sum(status[field] for status, _ in captured) for field in (
            "offered", "admitted", "rejected", "completed_at_cutoff", "completed_final", "unfinished",
            "periodic_deadline_misses", "periodic_release_drops")}
        response = describe(float(job["response_from_actual_us"]) for _, jobs in captured for job in jobs)
        fifo = max(status["peak_pending"] for status, _ in captured)
        audit = [status["audit_records"] for status, _ in captured if status["audit_records"] is not None]
        denominator = totals["offered"] or 1
        config_summary.append(dict(group=group, policy=policy, scope="policy",
                                   configuration=captured[0][0]["id"] if group != "P5" else "three seeds",
                                   captures=len(captured), **totals,
                                   cutoff_completion_ratio=totals["completed_at_cutoff"]/denominator,
                                   final_completion_ratio=totals["completed_final"]/denominator,
                                   rejection_ratio=totals["rejected"]/denominator, fifo_peak=fifo,
                                   audit_peak=max(audit) if audit else None,
                                   mean_window_service_jobs_s=statistics.mean(status["window_jobs_per_sec"] for status, _ in captured),
                                   mean_drain_us=statistics.mean(status["drain_us"] for status, _ in captured),
                                   **{f"initial_wait_us_{key}": value for key, value in describe(
                                       float(job["initial_wait_us"]) for _, jobs in captured for job in jobs).items()},
                                   **{f"response_us_{key}": value for key, value in response.items()}))
        if group == "P5":
            for status, jobs in captured:
                final = {field: status[field] for field in totals}
                config_summary.append(dict(group=group, policy=policy, scope="seed", configuration=status["id"],
                                           captures=1, **final, cutoff_completion_ratio=final["completed_at_cutoff"]/final["offered"],
                                           final_completion_ratio=final["completed_final"]/final["offered"],
                                           rejection_ratio=final["rejected"]/final["offered"], fifo_peak=status["peak_pending"],
                                           audit_peak=status["audit_records"], mean_window_service_jobs_s=status["window_jobs_per_sec"],
                                           mean_drain_us=status["drain_us"],
                                           **{f"response_us_{key}": value for key, value in describe(
                                               float(job["response_from_actual_us"]) for job in jobs).items()}))
        for stat in ("mean", "p99"):
            if response:
                charts[f"response-{stat}"].append((label, response[stat]/1000))
        charts["completion-ratio"].append((label, 100*totals["completed_at_cutoff"]/denominator))
        charts["deadline-misses"].append((label, totals["periodic_deadline_misses"]/len(captured)))
        charts["release-drops"].append((label, totals["periodic_release_drops"]/len(captured)))
        charts["rejection-ratio"].append((label, 100*totals["rejected"]/denominator))
        charts["fifo-peak"].append((label, fifo))
        if audit:
            charts["audit-utilization"].append((label, 100*max(audit)/3072))
    write("run-summary.csv", runs)
    write("configuration-summary.csv", config_summary)
    write("theory-comparison.csv", theory)
    write("capacity-comparison.csv", capacities)
    write("prefix-summary.csv", prefix_rows)
    write("verification-status.csv", verifies)
    write("poisson-trace-verification.csv", [
        dict(seed=seed, captures=len(hashes), distinct_scheduled_sequences=len(set(hashes)),
             trace_hashes=" ".join(sorted(set(hashes)))) for seed, hashes in sorted(seeds.items())
    ])
    for metric, values in charts.items():
        unit = "ms" if metric.startswith("response") else "%" if metric.endswith(("ratio", "utilization")) else "jobs"
        svg(metric + ".svg", metric.replace("-", " ").capitalize(), values, unit)
    print(dict((status, sum(row["classification"] == status for row in verifies))
               for status in sorted({row["classification"] for row in verifies})))


if __name__ == "__main__":
    main()
