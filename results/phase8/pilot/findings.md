# Phase 8B hardware pilot findings

## Execution and verification

The runs used COM_PORT at 115200 baud and the onboard ST-LINK. The runner built Release images in isolated attempt directories, used independent SWD flash readback, and asserted a hardware reset for each run with UART already open. It reused an image after independently confirming its bytes. Quantitative runs kept GDB detached. Live register and SRAM snapshots after capture checked HSE PLL configuration, TIM2, DWT, fault registers, and actual FreeRTOS priorities. Individual configurations retain their build, calibration, reset, serial and verification records.

All 60 planned captures passed verification across 26 unique firmware configurations. There were 42 complete_valid and 18 complete_overload outcomes, with zero failed or incomplete captures. The 18 accepted overload outcomes were six P2 server captures, all nine P4 captures, and the three P8 captures. Every Sporadic Server capture passed the independent budget replay. No unexpected budget overrun, target fault, audit overflow or DMA error was reported.

P1 ran in two stages. The first process produced one completed run per policy, and a fresh process resumed with the remaining repetitions. Baseline equivalence used a difference of at most two cutoff completions and 10% for mean and p99 response as a review threshold. All nine P1 results met it and classified as complete_valid. A later resume check skipped all nine, with their raw UART hashes unchanged. Copies of the baseline capture with a missing footer, a corrupted checksum, and an inconsistent charge with a recomputed checksum were rejected separately. The artificial fixtures are outside the pilot count.

| P1 policy | Completions per window | Mean response | p99 response | Phase 7 mean / p99 reference |
| --- | ---: | ---: | ---: | ---: |
| Matched background | 100 | 5.740 ms | 12.075 ms | 5.740 / 12.075 ms |
| Profile A | 78 | 143.323 ms | 273.205 ms | 143.320 / 273.198 ms |
| Profile B | 100 | 4.516 ms | 5.804 ms | 4.521 / 5.813 ms |

## Early overload results

P2 used a common 250 ms window at 80% offered load. Per run, background completed 79 of 100 offers by cutoff and ultimately completed all 100. A completed 20 by cutoff, admitted 84 and rejected 16. B completed 25 by cutoff, admitted 89 and rejected 11. Both servers reached FIFO depth 64 and completed every admitted job during window plus drain. The queued and completed job IDs reconciled with drop-new admission. These throughputs describe the finite windows and drain.

P3 calibrated the 10 ms periodic work and completed all admitted aperiodic jobs after drain. The 70% periodic load produced no deadline misses or periodic release drops under any policy. P4 produced both actual deadline misses and dropped periodic release opportunities. These are reported independently. The fixed-priority model predicted infeasibility for P4 under all three configurations.

| P4 outcome per run | Background | Profile A | Profile B |
| --- | ---: | ---: | ---: |
| Periodic deadline misses | 10 | 32 | 35 |
| Periodic releases dropped while a preceding job was active | 10 | 32 | 35 |
| Aperiodic completions by cutoff | 22 | 77 | 100 |
| Aperiodic rejections | 14 | 0 | 0 |

Unique periodic miss IDs matched the reported miss counters in all 60 captures. Every aperiodic rejection occurred at FIFO depth 64. Rejected IDs stayed outside the execution ledger, and admitted completion order reconciled with each unfinished FIFO. P8 kept 31 jobs unfinished per run at the bounded drain limit, with no audit failure.

## Matched arrivals and reservation extremes

P5 used seeds 324508639, 324508640 and 324508641 with a common 500 ms window. Each seed produced exactly one observed scheduled sequence across policies, and the three seeds produced distinct sequences. Each policy saw 145 arrivals across its three captures. These are three paired observations, so pooled P5 latency can be influenced by the individual trace.

P6 offered four jobs at offsets 0, 500, 1,000 and 1,500 µs in each 40 ms burst. Profile B and background finished all 100 jobs by cutoff. The mean completed-job response was 18.759 ms for B and 10.447 ms for background. The burst requires 8 ms of computation, so individual jobs can wait for refills even when mean offered demand is below the reservation. Profile A completed 80 by cutoff and finished the remaining 20 during drain.

P7 verified the 4,000 µs reservation and the wide audit field. It completed all 100 offers in each measurement window, with mean response 3.220 ms and p99 3.244 ms. P8 used the 1,000 µs reservation and completed 33 of 100 offers by cutoff and 66 by the end of drain. It rejected three, leaving 31 admitted jobs unfinished when the one-second drain timeout elapsed. The response distribution contains only the 66 completions per run.

## Capacity and next gate

No run exceeded the planned ordinary audit, mature replenishment, job record or arrival allowance. The maximum audit occupancy was 1,451 of 3,072 records, leaving 1,621. Peak job occupancy was 270 of 448, peak arrival count was 100 of 1,000, and peak replenishment depth was five of 16. The FIFO reached 64. The minimum observed heap margin was 31,616 bytes. Minimum reporter and aperiodic worker stack margins reported in capture were 48 and 148 words respectively. All server terminal snapshots were available. Separate live resource snapshots cover all 26 configurations.

Keep the capacity gate for the full matrix. Before extending conclusions across load points, compare their common 250 ms prefix separately from the full windows and drain. Pair Poisson observations by seed and report unfinished and rejected jobs with latency. These headroom observations support the pilot windows and do not establish a worst-case audit bound.

The corrected Phase 7 Profile A image was restored and independently matched all 42,552 bytes. Its final capture passed the audit. The live debugger control read showed debug enable and halt clear, timer freeze was clear, and fault registers were clear. [Restored flash verification](default-restored/capture.json) · [Final live state](default-restored/final-running-state.log)

## Reading the measured tables

- [Pilot matrix](pilot-matrix.csv), [per-attempt verification](verification-status.csv), [run summary](run-summary.csv), and [configuration summary](configuration-summary.csv).
- [Theory comparison](theory-comparison.csv), [capture capacity and resource margins](capacity-comparison.csv), [250 ms prefix](prefix-summary.csv), and [matched Poisson sequences](poisson-trace-verification.csv).
- [Mean response](response-mean.svg), [p99 response](response-p99.svg), [window completion ratio](completion-ratio.svg), [deadline misses](deadline-misses.svg), [release drops](release-drops.svg), [rejection ratio](rejection-ratio.svg), [FIFO peak](fifo-peak.svg), and [audit utilization](audit-utilization.svg).

Completion ratios use offered jobs as the denominator. Response distributions use completed jobs and include drain completions in the full-run view. Prefix arrivals and completions use firmware timestamps with unsigned wrap. The prefix counts unique periodic jobs whose deadlines lie within the prefix. Pending and executing are left blank when an unfinished job lacks a first-dispatch timestamp and its state at the prefix cannot be reconstructed. Elsewhere the timestamp convention is the observable first dispatch, at TIM2 tick resolution. Periodic response-time bounds use the nominal preemptible model and the actual server rank. The plots are descriptive pilot results.
