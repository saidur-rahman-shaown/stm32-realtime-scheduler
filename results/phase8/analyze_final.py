"""Analyze sealed Phase 8C captures. This module never accesses the board."""

from collections import Counter, defaultdict
import csv
import html
import json
import math
from pathlib import Path
import statistics as stat
import sys

import campaign
OUT = campaign.OUT
sys.path.insert(0, str(campaign.ROOT / "results/phase8/pilot"))
from report import prefix

SUCCESS = ("complete_valid", "complete_overload")
MASK = (1 << 32) - 1
CRITICAL_95 = (None, 12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262)


def read(path):
    return campaign.json_read(path)


def csv_rows(path):
    with path.open(newline="", encoding="utf8") as stream:
        return list(csv.DictReader(stream))


def write(name, records):
    if not records:
        return
    # Derived tables can be refreshed. Raw captures and manifest are immutable.
    temporary = OUT / (name + ".tmp")
    temporary.unlink(missing_ok=True)
    campaign.save_csv(temporary, records)
    temporary.replace(OUT / name)


def summary(values, ci=False):
    values = sorted(value for value in values if value is not None)
    n = len(values)
    if not n:
        return dict(n=0)
    mean = stat.mean(values)
    sd = stat.stdev(values) if n > 1 else None
    critical = CRITICAL_95[n-1] if 2 <= n <= 10 else None
    margin = critical * sd / math.sqrt(n) if ci and critical else None
    return dict(n=n, mean=mean, median=stat.median(values), stddev=sd, min=values[0], max=values[-1],
                p95=values[math.ceil(n * .95)-1], p99=values[math.ceil(n * .99)-1],
                ci95_low=mean-margin if margin is not None else None,
                ci95_high=mean+margin if margin is not None else None)


def clip_time(raw, origin):
    return (int(raw)-origin) & MASK


def audit_metrics(directory):
    file = directory / "sporadic-audit.json"
    if not file.exists():
        return {}
    audit = read(file)
    status, config, stats = (audit.get(key, {}) for key in ("status", "config", "stats"))
    sizes, charges, chunks = [], [], []
    mature_count = 0
    event_file = directory / "sporadic-audit.csv"
    if event_file.exists():
        bits = config.get("value_bits", 19)
        for row in csv_rows(event_file):
            word = int(row["payload"], 16)
            op, value, more = word >> 28, word & ((1 << bits) - 1), (word & 0x0fffffff) >> bits
            if op == 1:
                sizes.append(value)
            elif 2 <= op <= 5:
                charges.append(value)
                chunks.append(more)
            elif op == 6:
                mature_count += more
    charged = stats.get("charged")
    sampled = stats.get("chunk_cycles")
    scheduled = stats.get("scheduled")
    return dict(audit_classification=audit["classification"], audit_events=config.get("events"),
                audit_dropped=status.get("dropped"), terminal_available=bool(audit.get("snapshots")),
                terminal_snapshots=len(audit.get("snapshots", [])),
                terminal_cohorts=sum(len(snapshot[1]) for snapshot in audit.get("snapshots", [])),
                replenishment_capacity=config.get("capacity"),
                peak_replenishments=stats.get("peak_replenishments"), replenishments=mature_count,
                merges=stats.get("merges"), drain_timeout=status.get("timeout"),
                budget_overruns=status.get("overruns"), guard_stops=sum(
                    int(row["payload"], 16) >> 28 == 3 for row in csv_rows(event_file)) if event_file.exists() else None,
                max_chunk_cycles=status.get("max_chunk"), max_alarm_late_us=status.get("max_alarm_late_us"),
                max_alarm_to_stop_cycles=status.get("max_alarm_to_stop"),
                server_chunk_samples_cycles=sampled, server_charged_cycles=charged,
                server_window_charged_cycles=stats.get("charged_window"),
                server_scheduled_cycles=scheduled, server_window_scheduled_cycles=stats.get("scheduled_window"),
                chunk_to_charged_ratio=sampled/charged if charged else None,
                charged_outside_chunk_cycles=charged-sampled if charged is not None and sampled is not None else None,
                scheduled_outside_grant_cycles=scheduled-charged if scheduled is not None and charged is not None else None,
                higher_priority_preemptions=stats.get("preemptions"), budget_suspensions=stats.get("suspensions"),
                grants=len(sizes), heap_min=status.get("heap_min"), reporter_stack_words=status.get("reporter_stack_words"),
                aperiodic_stack_words=status.get("server_stack_words"),
                **{f"grant_{key}": value for key, value in summary(sizes).items()},
                **{f"grant_charge_{key}": value for key, value in summary(charges).items()},
                **{f"grant_chunks_{key}": value for key, value in summary(chunks).items()})


def figure(metric, points, title, yunit, xunit):
    if not points:
        return
    # Group by series and window. Markers avoid implying steady-state interpolation.
    xs = [point[1] for point in points]
    ys = [point[2] for point in points]
    xmax, xmin = max(xs), min(xs)
    ymax = max(ys) or 1
    width, height = 960, 480
    left, right, top, bottom = 88, 655, 86, 405
    colors = ("#306998", "#ad541f", "#157566", "#75498d", "#66633d", "#277890", "#982f50", "#515a70")
    labels = dict.fromkeys(point[0] for point in points)
    palette = dict(zip(labels, (colors[i % len(colors)] for i in range(len(labels)))))
    xloc = lambda x: left + (right-left)*(x-xmin)/(xmax-xmin) if xmax != xmin else (left+right)/2
    yloc = lambda y: bottom - (bottom-top)*y/ymax

    def label(x, y, text, size=13):
        return f'<text x="{x}" y="{y}" font-size="{size}" font-family="sans-serif">{html.escape(str(text))}</text>'

    document = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}">',
                '<rect width="100%" height="100%" fill="white"/>', label(24, 33, title, 22),
                label(24, 58, "Phase 8C preliminary · point labels show independent runs"),
                f'<path d="M{left},{top} V{bottom} H{right}" fill="none" stroke="#465565"/>',
                label(12, top-10, yunit), label(270, 465, xunit)]
    for fraction in (0, .25, .5, .75, 1):
        y = yloc(ymax*fraction)
        document.extend((f'<path d="M{left},{y} H{right}" stroke="#dce3e8"/>',
                         label(13, y+4, f"{ymax*fraction:.3g}")))
    for x in sorted(set(xs)):
        document.append(label(xloc(x)-10, bottom+20, f"{x:g}"))
    for index, (series, color) in enumerate(palette.items()):
        y = 100 + index*23
        document.append(f'<circle cx="680" cy="{y-4}" r="4" fill="{color}"/>')
        document.append(label(691, y, series, 11))
    for series, x, y, n in points:
        px, py = xloc(x), yloc(y)
        document.append(f'<circle cx="{px}" cy="{py}" r="5" fill="{palette[series]}" stroke="white"/>')
        document.append(label(px+7, py-6, n, 10))
    (OUT / (metric+".svg")).write_text("\n".join(document + ["</svg>"]), encoding="utf8")


def analyze():
    verification, runs, aperiodic, task_rows, prefix_rows, drain_rows, theory, capacity, resources = ([] for _ in range(9))
    pools = defaultdict(list)
    paired = defaultdict(dict)
    plans = read(OUT / "execution-plan.json")
    for cfg in plans:
        seq, rep = cfg["sequence"], cfg["repetition"]
        home = campaign.directory_for(seq, rep, cfg)
        identity = dict(sequence=seq, family=cfg["id"][0], identifier=cfg["id"], point=cfg["point"],
                        policy=cfg["policy"], repetition=rep, seed=cfg["seed"], window_us=cfg["duration_us"])
        attempts = sorted(home.glob("attempt-*"))
        if not attempts:
            verification.append(dict(identity, classification="not_run"))
        for directory in attempts:
            file = directory / "result.json"
            result = read(file) if file.exists() else {"classification": "interrupted"}
            manifest = read(directory / "firmware.json") if (directory / "firmware.json").exists() else {}
            verification.append(dict(identity, attempt=str(directory.relative_to(OUT)), classification=result["classification"],
                                     error=result.get("error"), diagnostic=result.get("diagnostic"),
                                     independent_match=manifest.get("independent_match"), programmed=manifest.get("programmed"),
                                     image=manifest.get("elf_sha256"), raw_present=(directory/"raw-telemetry.bin").exists()))
            if result["classification"] not in SUCCESS:
                continue
            run = read(directory / "run.json")
            config, counts, health = (run[key] for key in ("config", "counts", "health"))
            jobs = csv_rows(directory / "aperiodic-jobs.csv")
            periodic = csv_rows(directory / "periodic-jobs.csv")
            arrivals = csv_rows(directory / "arrivals.csv")
            audit = audit_metrics(directory)
            origin, duration = config["epoch_us"], cfg["duration_us"]
            in_window_periodic = [j for j in periodic if j["event"] == "complete" and clip_time(j["completion_us"], origin) < duration]
            all_periodic = [j for j in periodic if j["event"] == "complete"]
            misses = {(j["task_id"], j["job_id"]) for j in periodic if j["deadline_missed"] == "1"}
            window_misses = {(j["task_id"], j["job_id"]) for j in periodic if j["deadline_missed"] == "1"
                             and clip_time(j["absolute_deadline_us"], origin) < duration}
            if len(misses) != health["periodic_misses"]:
                raise ValueError(f"deadline-miss deduplication mismatch at {seq}")
            if any(int(j["occupancy"]) != 64 for j in arrivals if j["status"] == "2"):
                raise ValueError(f"rejection below FIFO capacity at {seq}")
            window_ap = sum(int(j["window_scheduled_in_cycles"]) for j in jobs)
            if counts["executing_id"] and counts["executing_id"] not in {int(j["job_id"]) for j in jobs}:
                window_ap += counts["executing_cycles_at_cutoff"]
            window_tick = duration * 180
            periodic_cycles = sum(int(j["scheduled_in_cycles"]) for j in in_window_periodic)
            periodic_window_exact = len(in_window_periodic) == len(all_periodic)
            combined = dict(identity, classification=result["classification"], **counts,
                            window_completed_jobs_per_s=counts["completed_at_cutoff"]*1e6/duration,
                            window_completion_ratio=counts["completed_at_cutoff"]/max(1, counts["offered"]),
                            final_completion_ratio=counts["completed_final"]/max(1, counts["offered"]),
                            admission_ratio=counts["admitted"]/max(1, counts["offered"]),
                            rejection_ratio=counts["rejected"]/max(1, counts["offered"]),
                            window_deadline_misses=len(window_misses), total_deadline_misses=len(misses),
                            release_drops=result["periodic_release_drops"],
                            **{name: health.get("periodic_" + name) for name in ("stale", "overruns", "unavailable", "unoffered")},
                            window_periodic_utilization=periodic_cycles/window_tick if periodic_window_exact else None,
                            whole_periodic_scheduled_cycles=sum(int(j["scheduled_in_cycles"]) for j in all_periodic),
                            window_aperiodic_job_utilization=window_ap/window_tick,
                            window_computational_utilization=None,
                            window_server_utilization=(audit["server_window_scheduled_cycles"]/window_tick) if audit else None,
                            window_charged_utilization=(audit["server_window_charged_cycles"]/window_tick) if audit else None,
                            **audit)
            unfinished = counts["admitted"]-counts["completed_final"]-counts["cancelled"]
            drain_timeout = audit.get("drain_timeout")
            timeout_evidence = "server terminal record" if audit else "unavailable"
            if not audit and unfinished:
                drain_timeout, timeout_evidence = True, "background terminal unfinished ledger"
            elif not audit and result["drain_us"] < cfg["drain_us"]:
                drain_timeout, timeout_evidence = False, "background report before drain boundary"
            drain = dict(identity, additional_completed=counts["completed_final"]-counts["completed_at_cutoff"],
                         remaining_unfinished=unfinished, cancelled=counts["cancelled"], drain_us=result["drain_us"],
                         timeout=drain_timeout, timeout_evidence=timeout_evidence)
            drain_rows.append(drain)
            ap_row = dict(identity, completed=len(jobs), admitted=counts["admitted"], rejected=counts["rejected"],
                          window_completion_ratio=combined["window_completion_ratio"],
                          final_completion_ratio=combined["final_completion_ratio"], rejection_ratio=combined["rejection_ratio"],
                          dispatches=sum(int(j["dispatches"]) for j in jobs), preemptions=sum(int(j["preemptions"]) for j in jobs))
            for field in ("response_from_actual_us", "initial_wait_us", "scheduled_in_us"):
                ap_row.update({f"{field}_{key}": value for key, value in summary(float(j[field]) for j in jobs).items()})
            aperiodic.append(ap_row)
            combined.update(metric_peak=health["metrics_peak"], arrival_count=len(arrivals))
            combined.update(nominal_offered=cfg["preflight"]["nominal_offered"],
                            realized_offered=counts["offered"]*cfg["aperiodic_us"]/duration,
                            aperiodic_job_dispatches=ap_row["dispatches"],
                            aperiodic_job_preemptions=ap_row["preemptions"],
                            periodic_job_dispatches=sum(int(j["dispatches"]) for j in all_periodic),
                            periodic_job_preemptions=sum(int(j["preemptions"]) for j in all_periodic))
            runs.append(dict(combined, **{key: value for key, value in ap_row.items()
                                         if key.startswith(("response_", "initial_", "scheduled_"))}))
            for task in ("1", "2", "3"):
                complete = [j for j in all_periodic if j["task_id"] == task]
                item = dict(identity, task=task, completed=len(complete),
                            misses=sum(key[0] == task for key in misses), dispatches=sum(int(j["dispatches"]) for j in complete),
                            preemptions=sum(int(j["preemptions"]) for j in complete))
                for field in ("response_us", "release_to_start_us", "scheduled_in_cycles"):
                    item.update({f"{field}_{key}": value for key, value in summary(float(j[field]) for j in complete).items()})
                task_rows.append(item)
            prefix_rows.append(dict(identity, **prefix(run, arrivals, jobs, periodic),
                                    periodic_release_drops_status="unavailable",
                                    computational_utilization_status="unavailable"))
            plan = cfg["preflight"]
            ideal = (cfg["server_budget_us"]/cfg["server_period_us"] if cfg["policy"] == "sporadic"
                     else max(0, 1-plan["periodic_utilization"]))
            theory.append(dict(identity, periodic_utilization=plan["periodic_utilization"],
                               server_reservation=ideal if cfg["policy"] == "sporadic" else 0,
                               reserved_utilization=plan["reserved_utilization"], nominal_offered=plan["nominal_offered"],
                               realized_offered=counts["offered"]*cfg["aperiodic_us"]/duration,
                               ideal_service_ceiling=ideal, response_bounds_us=plan["response_bound_us"],
                               ideally_schedulable=plan["ideal_schedulable"], observed_deadline_misses=len(misses),
                               observed_release_drops=result["periodic_release_drops"],
                               observed_window_service=combined["window_completed_jobs_per_s"]))
            estimate = plan["capacity"]
            capacity.append(dict(identity, planned_arrivals=estimate["arrival_records"], actual_arrivals=len(arrivals),
                                 arrival_headroom=1000-len(arrivals), planned_metrics=estimate["periodic_records"]+estimate["aperiodic_records"],
                                 metric_peak=health["metrics_peak"], metric_headroom=448-health["metrics_peak"],
                                 fifo_peak=counts["peak_pending"], fifo_headroom=64-counts["peak_pending"],
                                 estimated_audit=estimate["audit_records_estimate"] if audit else None,
                                 audit_events=audit.get("audit_events"), audit_headroom=3072-audit["audit_events"] if audit else None,
                                 estimated_refills=estimate["refill_records_estimate"] if audit else None,
                                 replenishments=audit.get("replenishments"), replenishment_peak=audit.get("peak_replenishments"),
                                 replenishment_capacity=audit.get("replenishment_capacity"),
                                 terminal_available=audit.get("terminal_available"), terminal_snapshots=audit.get("terminal_snapshots"),
                                 terminal_cohorts=audit.get("terminal_cohorts"), dma_errors=health["dma_errors"]))
            resources.append(dict(identity, **run.get("resources", {}),
                                  server_stack_words=audit.get("aperiodic_stack_words"), fault_status="clear",
                                  live_register_log=(directory / "live-registers.log").exists()))
            pools[cfg["id"]].append((cfg, combined, ap_row, jobs, drain))
            if cfg["arrival"] == "poisson":
                paired[cfg["seed"]][cfg["id"].rsplit("-",1)[-1]] = (plan["trace_sha256"], combined, ap_row)
    config_rows, figures = [], defaultdict(list)
    for identifier, values in sorted(pools.items()):
        cfg = values[0][0]
        group = cfg["id"][0]
        base = cfg["preflight"]
        policy_label = identifier.rsplit("-", 1)[-1] if group != "D" else "ss"
        item = dict(identifier=identifier, family=group, policy=policy_label, window_us=cfg["duration_us"], runs=len(values),
                    inherently_stochastic=cfg["arrival"] == "poisson", nominal_offered=base["nominal_offered"],
                    periodic_utilization=base["periodic_utilization"], server_reservation_us=cfg["server_budget_us"])
        measures = {
            "run_mean_response_us": [x[2].get("response_from_actual_us_mean") for x in values],
            "run_p99_response_us": [x[2].get("response_from_actual_us_p99") for x in values],
            "pooled_response_us": [float(j["response_from_actual_us"]) for x in values for j in x[3]],
            "window_completion_ratio": [x[1]["window_completion_ratio"] for x in values],
            "window_completed_jobs_per_s": [x[1]["window_completed_jobs_per_s"] for x in values],
            "final_completion_ratio": [x[1]["final_completion_ratio"] for x in values],
            "admission_ratio": [x[1]["admission_ratio"] for x in values],
            "rejection_ratio": [x[1]["rejection_ratio"] for x in values],
            "fifo_peak": [x[1]["peak_pending"] for x in values],
            "deadline_misses": [x[1]["window_deadline_misses"] for x in values],
            "release_drops": [x[1]["release_drops"] for x in values],
            "audit_occupancy": [x[1].get("audit_events") for x in values],
            "metric_occupancy": [x[1]["metric_peak"] for x in values],
            "efficiency": [x[1].get("chunk_to_charged_ratio") for x in values],
            "grant_overhead_cycles": [x[1].get("charged_outside_chunk_cycles") for x in values],
            "scheduled_outside_grant_cycles": [x[1].get("scheduled_outside_grant_cycles") for x in values],
            "drain_us": [x[4]["drain_us"] for x in values],
        }
        for name, data in measures.items():
            item.update({f"{name}_{k}": v for k,v in summary(data, cfg["arrival"]=="poisson" and not name.startswith("pooled")).items()})
        config_rows.append(item)
        xaxis = {"A": 100*base["nominal_offered"], "B": 100*base["periodic_utilization"],
                 "C": ("deterministic", "poisson", "burst").index(cfg["arrival"]), "D": cfg["server_budget_us"]/1000}[group]
        series = f'{policy_label} · {cfg["duration_us"]/1000:g} ms'
        for metric, scale in {
            "run_mean_response_us": .001, "run_p99_response_us": .001, "window_completed_jobs_per_s": 1,
            "admission_ratio": 100, "rejection_ratio": 100, "fifo_peak": 1, "deadline_misses": 1,
            "release_drops": 1, "window_completion_ratio": 100, "efficiency": 100,
            "grant_overhead_cycles": 1/180, "scheduled_outside_grant_cycles": 1/180,
            "audit_occupancy": 100/3072, "metric_occupancy": 100/448,
        }.items():
            mean = item.get(metric+"_mean")
            if mean is not None:
                figures[group, metric].append((series, xaxis, mean*scale, len(values)))
    pairs = []
    for seed, entries in sorted(paired.items()):
        for left,right in (("ssa","bg"), ("ssb","bg"), ("ssb","ssa")):
            if left not in entries or right not in entries:
                continue
            lhash,lrun,la = entries[left]
            rhash,rrun,ra = entries[right]
            if lhash != rhash:
                raise ValueError("unmatched Poisson trace")
            pairs.append(dict(seed=seed, contrast=f"{left}-{right}", trace_sha256=lhash,
                              mean_response_difference_us=(la["response_from_actual_us_mean"]-ra["response_from_actual_us_mean"]
                                                         if la.get("response_from_actual_us_mean") is not None and ra.get("response_from_actual_us_mean") is not None else None),
                              completion_ratio_difference=lrun["window_completion_ratio"]-rrun["window_completion_ratio"],
                              rejection_ratio_difference=lrun["rejection_ratio"]-rrun["rejection_ratio"]))
    for contrast in sorted({row["contrast"] for row in pairs}):
        for metric in ("mean_response_difference_us","completion_ratio_difference","rejection_ratio_difference"):
            values = [row[metric] for row in pairs if row["contrast"]==contrast and "seed" in row]
            pairs.append(dict(contrast=contrast, aggregate_metric=metric, **summary(values, ci=True)))
    for name, records in (
        ("run-summary",runs),("configuration-summary",config_rows),("task-summary",task_rows),
        ("aperiodic-summary",aperiodic),("prefix-summary",prefix_rows),("drain-summary",drain_rows),
        ("theory-comparison",theory),("capacity-comparison",capacity),("paired-poisson-comparison",pairs),
        ("verification-status",verification),("failed-runs",[r for r in verification if r["classification"] not in SUCCESS+("not_run",)]),
        ("resource-summary",resources),
    ):
        if name == "failed-runs" and not records:
            # An explicit header communicates an empty failure ledger.
            (OUT / "failed-runs.csv").write_text("sequence,identifier,repetition,seed,classification,error\n", encoding="ascii")
        else:
            write(name+".csv",records)
    for group, metrics in {
        "A": ("run_mean_response_us","run_p99_response_us","window_completed_jobs_per_s","admission_ratio","rejection_ratio","fifo_peak","metric_occupancy"),
        "B": ("deadline_misses","release_drops","run_mean_response_us"), "C": ("run_mean_response_us",),
        "D": ("run_mean_response_us","window_completion_ratio","efficiency","grant_overhead_cycles","scheduled_outside_grant_cycles","audit_occupancy"),
    }.items():
        for metric in metrics:
            y = ("ms" if "response" in metric else "%" if "ratio" in metric or metric in ("efficiency","audit_occupancy","metric_occupancy")
                 else "jobs/s" if "per_s" in metric else "µs" if metric.endswith("_cycles") else "jobs")
            figure(group+"-"+metric, figures[group,metric], metric.replace("_"," ").capitalize(), y,
                   {"A":"Nominal aperiodic offered load (%)","B":"Nominal periodic load (%)",
                    "C":"Arrival model (0 deterministic, 1 Poisson, 2 burst)", "D":"Reservation budget (ms)"}[group])
    print(Counter(row["classification"] for row in verification))


if __name__ == "__main__":
    analyze()
