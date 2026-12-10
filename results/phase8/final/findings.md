# Phase 8C preliminary findings

The NUCLEO-F446RE campaign attempted **550 of 550 captures** over 68.36 minutes.

| Verification outcome | Captures |
| --- | ---: |
| complete_valid | 430 |
| complete_overload | 120 |
| verification_failed | 0 |
| interrupted | 0 |
| not_run | 0 |

Expected overload is accepted when the underlying telemetry and accounting pass. Individual failures and any held or unattempted repetitions remain listed in verification-status.csv.

## Independent verification and resource headroom

Independent flash readback matched in 550 captures. Server audit classification counts were complete_overload 110, complete_valid 280.

| Resource | Observed peak or minimum |
| --- | ---: |
| Arrival records, peak | 167 |
| Job metrics, peak | 270 |
| Server audit records, peak | 1,526 |
| FIFO jobs, peak | 64 |
| Replenishment queue, peak | 5 |
| Minimum free heap, bytes | 31,616 |
| Reporter stack margin, words | 108 |
| Task 1 stack margin, words | 165 |
| Task 2 stack margin, words | 165 |
| Task 3 stack margin, words | 165 |
| Background stack margin, words | 148 |
| Server stack margin, words | 206 |

## Run-level outcomes by configuration

Response statistics describe completed jobs. The p99 column pools completed jobs while the mean column averages run means. Window completion and rejection ratios use all offered arrivals.

| Configuration | Window (ms) | Runs | Mean response (µs) | Pooled p99 (µs) | Completion in window (%) | Rejected (%) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| A-10000-bg | 1,000.00 | 10 | 5,740.31 | 12,075.00 | 100.00 | 0.00 |
| A-10000-ssa | 1,000.00 | 10 | 143,322.68 | 273,205.00 | 78.00 | 0.00 |
| A-10000-ssb | 1,000.00 | 10 | 4,516.31 | 5,804.00 | 100.00 | 0.00 |
| A-20000-bg | 1,000.00 | 10 | 7,241.20 | 12,072.00 | 100.00 | 0.00 |
| A-20000-ssa | 1,000.00 | 10 | 11,450.48 | 11,757.00 | 100.00 | 0.00 |
| A-20000-ssb | 1,000.00 | 10 | 3,191.00 | 3,191.00 | 100.00 | 0.00 |
| A-2500-bg | 250.00 | 10 | 36,101.39 | 54,701.00 | 79.00 | 0.00 |
| A-2500-ssa | 250.00 | 10 | 424,474.96 | 812,293.00 | 20.00 | 16.00 |
| A-2500-ssb | 250.00 | 10 | 333,836.19 | 642,937.00 | 25.00 | 11.00 |
| A-3000-bg | 500.00 | 10 | 18,042.93 | 29,076.00 | 95.81 | 0.00 |
| A-3000-ssa | 500.00 | 10 | 483,169.68 | 812,046.00 | 23.95 | 37.72 |
| A-3000-ssb | 500.00 | 10 | 384,516.76 | 643,640.00 | 29.94 | 31.74 |
| A-4000-bg | 500.00 | 10 | 5,197.88 | 12,099.00 | 100.00 | 0.00 |
| A-4000-ssa | 500.00 | 10 | 444,506.43 | 811,388.00 | 32.00 | 16.80 |
| A-4000-ssb | 500.00 | 10 | 342,140.05 | 642,038.00 | 40.00 | 8.80 |
| A-40000-bg | 1,000.00 | 10 | 7,241.76 | 12,073.00 | 100.00 | 0.00 |
| A-40000-ssa | 1,000.00 | 10 | 11,396.40 | 11,397.00 | 100.00 | 0.00 |
| A-40000-ssb | 1,000.00 | 10 | 3,191.00 | 3,191.00 | 100.00 | 0.00 |
| A-5000-bg | 500.00 | 10 | 4,962.35 | 12,084.00 | 100.00 | 0.00 |
| A-5000-ssa | 500.00 | 10 | 382,756.99 | 747,130.00 | 40.00 | 0.00 |
| A-5000-ssb | 500.00 | 10 | 252,002.80 | 495,735.00 | 50.00 | 0.00 |
| A-8000-bg | 500.00 | 10 | 4,060.48 | 12,082.00 | 100.00 | 0.00 |
| A-8000-ssa | 500.00 | 10 | 149,418.73 | 288,918.00 | 63.49 | 0.00 |
| A-8000-ssb | 500.00 | 10 | 66,032.10 | 128,845.00 | 79.37 | 0.00 |
| B-1-bg | 1,000.00 | 10 | 5,740.09 | 12,075.00 | 100.00 | 0.00 |
| B-1-ssa | 1,000.00 | 10 | 143,313.39 | 273,181.00 | 78.00 | 0.00 |
| B-1-ssb | 1,000.00 | 10 | 4,515.60 | 5,803.00 | 100.00 | 0.00 |
| B-2-bg | 1,000.00 | 10 | 7,542.49 | 15,078.00 | 100.00 | 0.00 |
| B-2-ssa | 1,000.00 | 10 | 147,689.41 | 283,846.00 | 78.00 | 0.00 |
| B-2-ssb | 1,000.00 | 10 | 5,518.29 | 6,810.00 | 100.00 | 0.00 |
| B-3-bg | 1,000.00 | 10 | 17,757.00 | 32,167.00 | 100.00 | 0.00 |
| B-3-ssa | 1,000.00 | 10 | 145,598.17 | 275,211.00 | 78.00 | 0.00 |
| B-3-ssb | 1,000.00 | 10 | 5,528.75 | 6,830.00 | 100.00 | 0.00 |
| B-4-bg | 1,000.00 | 10 | 173,818.64 | 304,935.00 | 72.00 | 0.00 |
| B-4-ssa | 1,000.00 | 10 | 150,086.55 | 285,056.00 | 78.00 | 0.00 |
| B-4-ssb | 1,000.00 | 10 | 6,529.41 | 7,830.00 | 100.00 | 0.00 |
| B-5-bg | 1,000.00 | 10 | 503,629.66 | 788,784.00 | 22.00 | 14.00 |
| B-5-ssa | 1,000.00 | 10 | 153,997.42 | 286,941.00 | 77.00 | 0.00 |
| B-5-ssb | 1,000.00 | 10 | 7,518.69 | 8,806.00 | 100.00 | 0.00 |
| C-burst-bg | 1,000.00 | 10 | 10,447.33 | 16,634.00 | 100.00 | 0.00 |
| C-burst-ssa | 1,000.00 | 10 | 148,405.73 | 275,119.00 | 80.00 | 0.00 |
| C-burst-ssb | 1,000.00 | 10 | 18,759.09 | 34,204.00 | 100.00 | 0.00 |
| C-deterministic-bg | 1,000.00 | 10 | 5,740.31 | 12,075.00 | 100.00 | 0.00 |
| C-deterministic-ssa | 1,000.00 | 10 | 143,314.75 | 273,181.00 | 78.00 | 0.00 |
| C-deterministic-ssb | 1,000.00 | 10 | 4,515.98 | 5,804.00 | 100.00 | 0.00 |
| C-poisson-bg | 500.00 | 10 | 5,312.69 | 14,283.00 | 99.04 | 0.00 |
| C-poisson-ssa | 500.00 | 10 | 87,012.77 | 300,065.00 | 77.46 | 0.00 |
| C-poisson-ssb | 500.00 | 10 | 38,299.13 | 161,628.00 | 88.93 | 0.00 |
| D-1000 | 1,000.00 | 10 | 673,984.61 | 1,326,226.00 | 33.00 | 3.00 |
| D-1500 | 1,000.00 | 10 | 426,199.83 | 836,281.00 | 54.00 | 0.00 |
| D-2000 | 1,000.00 | 10 | 145,176.98 | 280,611.00 | 78.00 | 0.00 |
| D-2250 | 1,000.00 | 10 | 61,617.85 | 116,484.00 | 90.00 | 0.00 |
| D-2500 | 1,000.00 | 10 | 4,515.79 | 5,803.00 | 100.00 | 0.00 |
| D-3000 | 1,000.00 | 10 | 3,260.39 | 3,297.00 | 100.00 | 0.00 |
| D-4000 | 1,000.00 | 10 | 3,219.66 | 3,244.00 | 100.00 | 0.00 |

At 50% nominal offered aperiodic load, background completed 100.00% of offered jobs within the matched window. Server A completed 32.00% and Server B completed 40.00%.

At 85% nominal periodic utilization, mean within-window periodic deadline misses per run were 0.00 for background, 10.00 for Server A and 10.00 for Server B.

## Fixed-priority model and observed service

The model classified 500 runs as schedulable. 0 of those runs recorded a periodic miss or release drop. 0 runs classified unschedulable finished without either flag during their finite capture.

Across all retained captures, the periodic deadline ledger recorded 970 unique misses and 970 dropped releases.

The Poisson comparison contains 30 seed-paired contrasts. See paired-poisson-comparison.csv for the direction, uncertainty and completed sample count of each policy contrast.

## Limitations and follow-up

The dataset uses a single board and nominal HSE clock scaling. Scheduled-in cycles can include interrupt and scheduler activity. The audit separates grant charging and sampled workload chunks, but it cannot recover exact pure computational utilization for each window. Drain timing and unfinished work are reported separately. Small per-run samples make p99 sensitive to individual jobs.

A follow-up could use matched longer windows with additional storage, independent clock calibration and more Poisson seeds. These measurements establish finite-window behavior under the tested profiles.
