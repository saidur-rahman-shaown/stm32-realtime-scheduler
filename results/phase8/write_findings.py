"""Generate the Phase 8C findings from the decoded run and verification tables."""

from collections import Counter
import campaign
from seal_final import OUT, read_csv


def fmt(value, scale=1):
    return f"{float(value)*scale:,.2f}" if value != "" else "Unavailable"


def main():
    verification = read_csv("verification-status.csv")
    counts = Counter(row["classification"] for row in verification)
    ran = sum(bool(row["attempt"]) for row in verification)
    resources = read_csv("resource-summary.csv")
    capacity = read_csv("capacity-comparison.csv")
    runs = read_csv("run-summary.csv")
    theory = read_csv("theory-comparison.csv")
    configurations = read_csv("configuration-summary.csv")
    paired = read_csv("paired-poisson-comparison.csv") if (OUT / "paired-poisson-comparison.csv").exists() else []
    successful_audits = Counter(row["audit_classification"] for row in runs if row.get("audit_classification"))
    elapsed_files = [(OUT / row["attempt"] / "result.json") for row in verification if row["attempt"]]
    start = campaign.json_read(OUT / "experiment-manifest.json")["start_unix_s"]
    elapsed = max(file.stat().st_mtime for file in elapsed_files if file.exists()) - start
    text = [
        "# Phase 8C preliminary findings",
        "",
        f"The NUCLEO-F446RE campaign attempted **{ran} of {len(verification)} captures** over {elapsed/60:.2f} minutes.",
        "",
        "| Verification outcome | Captures |",
        "| --- | ---: |",
    ]
    text.extend(f"| {label} | {counts[label]} |" for label in
                ("complete_valid", "complete_overload", "verification_failed", "interrupted", "not_run"))
    text.extend(["", "Expected overload is accepted when the underlying telemetry and accounting pass. "
                 "Individual failures and any held or unattempted repetitions remain listed in verification-status.csv.", "",
                 "## Independent verification and resource headroom", "",
                 f"Independent flash readback matched in {sum(row['independent_match'].lower() == 'true' for row in verification)} captures. "
                 f"Server audit classification counts were {', '.join(f'{key} {value}' for key, value in sorted(successful_audits.items()))}.", "",
                 "| Resource | Observed peak or minimum |",
                 "| --- | ---: |"])
    for label, column in (("Arrival records, peak", "actual_arrivals"), ("Job metrics, peak", "metric_peak"),
                          ("Server audit records, peak", "audit_events"), ("FIFO jobs, peak", "fifo_peak"),
                          ("Replenishment queue, peak", "replenishment_peak")):
        cells = [int(row[column]) for row in capacity if row.get(column)]
        if cells:
            text.append(f"| {label} | {max(cells):,} |")
    for label, column in (("Minimum free heap, bytes", "heap_min"), ("Reporter stack margin, words", "reporter_stack_words"),
                          ("Task 1 stack margin, words", "task1_stack_words"), ("Task 2 stack margin, words", "task2_stack_words"),
                          ("Task 3 stack margin, words", "task3_stack_words"), ("Background stack margin, words", "background_stack_words"),
                          ("Server stack margin, words", "server_stack_words")):
        cells = [int(row[column]) for row in resources if row.get(column) and
                 (column != "background_stack_words" or not row.get("server_stack_words"))]
        if cells:
            text.append(f"| {label} | {min(cells):,} |")
    text.extend(["", "## Run-level outcomes by configuration", "",
                 "Response statistics describe completed jobs. The p99 column pools completed jobs while the mean column "
                 "averages run means. Window completion and rejection ratios use all offered arrivals.", "",
                 "| Configuration | Window (ms) | Runs | Mean response (µs) | Pooled p99 (µs) | Completion in window (%) | Rejected (%) |",
                 "| --- | ---: | ---: | ---: | ---: | ---: | ---: |"])
    for row in configurations:
        text.append("| " + " | ".join((row["identifier"], fmt(row["window_us"], 0.001), row["runs"],
            fmt(row.get("run_mean_response_us_mean", "")), fmt(row.get("pooled_response_us_p99", "")),
            fmt(row.get("window_completion_ratio_mean", ""), 100), fmt(row.get("rejection_ratio_mean", ""), 100))) + " |")
    by_config = {row["identifier"]: row for row in configurations}
    if all(f"A-4000-{p}" in by_config for p in ("bg", "ssa", "ssb")):
        rates = [fmt(by_config[f"A-4000-{p}"]["window_completion_ratio_mean"], 100)
                 for p in ("bg", "ssa", "ssb")]
        text.extend(["", f"At 50% nominal offered aperiodic load, background completed {rates[0]}% of offered jobs "
                     f"within the matched window. Server A completed {rates[1]}% and Server B completed {rates[2]}%."])
    if all(f"B-4-{p}" in by_config for p in ("bg", "ssa", "ssb")):
        misses = [fmt(by_config[f"B-4-{p}"]["deadline_misses_mean"]) for p in ("bg", "ssa", "ssb")]
        text.extend(["", f"At 85% nominal periodic utilization, mean within-window periodic deadline misses per run "
                     f"were {misses[0]} for background, {misses[1]} for Server A and {misses[2]} for Server B."])
    ideally_schedulable_misses = [row for row in theory if row["ideally_schedulable"] == "True" and
                                 (int(row["observed_deadline_misses"]) or int(row["observed_release_drops"]))]
    unschedulable_without_misses = [row for row in theory if row["ideally_schedulable"] == "False" and
                                   not (int(row["observed_deadline_misses"]) or int(row["observed_release_drops"]))]
    text.extend(["", "## Fixed-priority model and observed service", "",
                 f"The model classified {sum(row['ideally_schedulable'] == 'True' for row in theory)} runs as schedulable. "
                 f"{len(ideally_schedulable_misses)} of those runs recorded a periodic miss or release drop. "
                 f"{len(unschedulable_without_misses)} runs classified unschedulable finished without either flag during their finite capture.",
                 "", f"Across all retained captures, the periodic deadline ledger recorded "
                 f"{sum(int(row['total_deadline_misses']) for row in runs):,} unique misses and "
                 f"{sum(int(row['release_drops']) for row in runs):,} dropped releases.",
                 "", f"The Poisson comparison contains {sum(bool(row['seed']) for row in paired)} seed-paired contrasts. "
                 "See paired-poisson-comparison.csv for the direction, uncertainty and completed sample count of each policy contrast.",
                 "", "## Limitations and follow-up", "",
                 "The dataset uses a single board and nominal HSE clock scaling. Scheduled-in cycles can include interrupt and scheduler activity. "
                 "The audit separates grant charging and sampled workload chunks, but it cannot recover exact pure computational utilization for each window. "
                 "Drain timing and unfinished work are reported separately. Small per-run samples make p99 sensitive to individual jobs.",
                 "", "A follow-up could use matched longer windows with additional storage, independent clock calibration and more Poisson seeds. "
                 "These measurements establish finite-window behavior under the tested profiles.", ""])
    (OUT / "findings.md").write_text("\n".join(text), encoding="utf-8")


if __name__ == "__main__":
    main()
