# Phase 9A reproducibility and measurement

## Reproduce the deliverables

Run from the repository root in a Python 3.13 environment. The requirements file pins the versions used for analysis and plotting.

~~~powershell
python -m pip install -r results/phase9/scripts/requirements.txt
python -B results/phase9/scripts/analyze.py
python -B results/phase9/scripts/plot.py
~~~

The analysis opens Phase 8 input files read-only. It verifies the exact filename set and every SHA-256 digest in the frozen manifest, reconstructs the job and admission ledgers, recomputes the ideal response times, and replays the decoded server events with the archived independent auditor. The verification JSON records discrepancies between archived and reconstructed counts. The 60 pilot captures were counted for separation and excluded from every estimate. The restored Profile A capture was also outside the 550-run matrix.

## Observations and time bases

The 55 configurations each have ten resets and contain one independently verified firmware image or matched firmware variant per run. A periodic response measures scheduled release to completion. An aperiodic response measures actual arrival to completion. The analysis uses unsigned TIM2 offset arithmetic from the firmware epoch, with nominal microsecond scaling. It counts a periodic deadline event once per task/job identity and reports release drops separately using the four decoded firmware counters. These two event classes can coincide in an overload run and a sum would double-count some scheduling effects.

Three views are retained in the run and configuration tables:

- **Window** uses the full half-open interval from epoch to cutoff. Matching comparisons within a point use the same duration. Admission counts come from actual arrival timestamps and completion counts use the job completion timestamps. Rejected and outstanding admitted jobs enter the offered denominator but have no response observation.
- **Prefix** uses the first 250 ms. It is the primary comparison across points with different measurement durations. Pending and executing split stays blank where an uncompleted job's earliest dispatch cannot be recovered. The prefix cannot resolve periodic release-drop counts or exact pure computational utilization. Deadline counts in this view refer to jobs with absolute deadlines in the prefix.
- **Drain** counts completions at or after the cutoff and retains final unfinished jobs, cancellations, reporter-observed duration and timeout where identifiable. No new aperiodic arrivals belong to drain. Scheduled-in and charged cycles can span both phases. The separately named eventual response statistics use all recorded completed jobs, including in drain, with the original actual arrival time.

A reset establishes an empty FIFO and full initial server credit. In a 250 ms prefix a backlog has relatively little time to accumulate, and a server can use startup credit before any replenishment is due. The prefix is useful for comparison of transients. Full-window and drain tables show how much work moved beyond cutoff.

## Statistics

The basic experimental unit is a reset run. Configuration summaries average run-level means and run-level nearest-rank p95 and p99. The separately labeled pooled percentiles weight runs by their completed job counts and summarize only the displayed observation interval. At small job counts the per-run p99 is often the maximum. Sample standard deviations use an n−1 denominator. Run counts and metric-specific sample counts appear alongside the estimates.

The stochastic comparisons use the ten distinct Poisson seeds and verify a common planned trace hash for all three policies per seed. A policy contrast subtracts two within-seed run metrics. Two-sided 95% Student-t intervals describe uncertainty of the run-level mean or paired difference, conditional on the selected traffic, horizon and completed cohort. The intervals are marginal and exploratory, with no multiplicity adjustment. A zero-width interval for an observed constant gives no population guarantee. Deterministic and burst repetitions characterize repeatability of the fixed traffic patterns. Their tables report dispersion without treating them as stochastic traffic replications.

Response time is conditional on completion. At overload the slowest admitted jobs can leave the window without an observed completion, and rejected jobs never start. Therefore response tables and figures must be read with completion, rejection and unfinished ratios. The pipeline excludes missing estimates from each metric and reports the remaining sample count. It never imputes latency.

## Audit and resources

The hardware and capture procedures, tool versions, GPIO mapping and flags remain documented in the frozen Phase 8 artifacts. Replay checks grant eligibility, credit conservation, replenishment rules and audit event totals as supported by the records. Scheduled-in, charged, and sampled chunk DWT cycles have different scopes. Chunk samples can include interrupt time. The arithmetic gaps between counters are telemetry-supported accounting differences without a causal decomposition into kernel, instrumentation and interrupt components.
