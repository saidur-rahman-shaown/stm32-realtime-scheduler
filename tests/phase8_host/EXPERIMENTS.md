# Phase 8A experiment framework

The Python runner produces an isolated CMake build and a generated experiment header. The header supplies timing and workload parameters to the task table in `Application/tasks.c`, the arrival configuration, the existing mixed experiment, and the server reservation. RMS uses the same fixed-priority analysis, with the reservation in the sorted list for Sporadic Server runs. Existing presets use their original values when `REALTIME_PHASE8_CONFIG` is empty. The schedulers, FIFO depth of 64, drop-new rule, budget guard and replenishment rules retain their Phase 7 behavior.

## Matrix and ideal analysis

| Sweep | Configurations | Independent variable |
| --- | ---: | --- |
| A | 24 | Eight deterministic interarrival intervals from 40,000 to 2,500 µs across matched background, server A and server B |
| B | 15 | Five periodic budget tuples across the three policies |
| C | 9 | Deterministic, seeded Poisson and four-job burst arrivals across the three policies |
| D | 7 | Server budgets of 1,000, 1,500, 2,000, 2,250, 2,500, 3,000 and 4,000 µs at a 10,000 µs period |

A sweeps nominal aperiodic offered load from 5% to 80%. The burst case uses offsets 0, 500, 1,000 and 1,500 µs inside each 40 ms group. Poisson uses the firmware's xorshift32 stream with default seed `0x13579BDF`. All policies at each point receive the same planned sequence and cutoff. The runner checks the offered schedule against the host-generated trace and records the planned and realized offered load separately.

| B costs in µs | Periodic utilization | Background ideal | Server A ideal | Server B ideal |
| --- | ---: | --- | --- | --- |
| 1000 / 3000 / 5000 | 35% | Pass | Pass | Pass |
| 2000 / 4000 / 5000 | 50% | Pass | Pass | Pass |
| 2000 / 6000 / 10000 | 70% | Pass | Pass | Pass |
| 3000 / 7000 / 10000 | 85% | Pass | Task 3 exceeds deadline | Task 3 exceeds deadline |
| 4000 / 9000 / 10000 | 105% | Task 3 exceeds deadline | Tasks 2 and 3 exceed deadlines | Tasks 2 and 3 exceed deadlines |

For background the ideal response-time check concerns periodic deadlines. For the server it includes the reservation at its rate-monotonic priority. The report shows a bound for each task that converges within its deadline. This model assumes preemptible independent tasks without blocking, dispatch costs, IRQs, or release jitter. Offered aperiodic demand does not establish throughput or deadlines. Experiment D's total reservation ranges from 45% to 75%; all seven points pass the ideal periodic analysis and exceed the grant eligibility threshold.

## Capacity and overload

Preflight calculates two job records per planned periodic release, one per planned aperiodic arrival, and the exact seeded arrival plan. The shared Phase 8 metrics buffer holds 448 records. Aperiodic identities fit eight bits in the Phase 8 audit. The 20-bit cycle field supports the 4 ms reservation; legacy Phase 7 audit recordings retain their 19-bit interpretation. Ordinary audit memory remains 3,072 eight-byte entries, with separate terminal snapshots. The planning allowance is 16 audit entries per planned aperiodic job plus four per periodic release, including allowance for fragmentation and drain. The refill allowance is six cohorts per aperiodic job plus one per periodic release. These are conservative planning heuristics, not proven worst-case bounds. Firmware overflow and missing UART data fail verification.

The matrix selects the longest eligible window from one second, 500, 250 or 125 ms, identically across policies at each point. It currently uses 37 one-second, 15 half-second and three quarter-second configurations. For comparisons between different load points, regenerate the relevant JSON with a common shorter duration when window length could affect the conclusion. No SRAM queue is enlarged. Representative Release links use 76,192 bytes for background and 101,912 bytes for Sporadic Server.

Both producers close at cutoff. Server drains keep enforcing grants and stop at the configured timeout. Background stops dequeuing at its timeout and lets the in-flight bounded workload finish. Reporting waits for that worker to yield. Finished and still-pending jobs stay separate, with zero cancellations in the current implementation. Periodic misses and dropped releases keep their prior meanings. The runner explicitly allows budget-valid overload, without granting that allowance to the legacy audit CLI. Faults, accounting errors, and incomplete records fail the run.

Phase 8 calibration keeps the same fixed-iteration workload and search. Its sample ceiling is 1,980,000 cycles so 10 ms periodic budgets fit. The existing calibration masks interrupts around individual isolated samples before the measured window, then restores the mask. The board still needs pilots to verify calibration tolerance on the largest jobs. Aperiodic workload capacity also depends on the 255-chunk encoding, which firmware checks after calibration. DWT chunk cycles include any IRQs that ran during those brackets. Background uses the existing scheduled-in workload bracket. Both are distinct from isolated boot calibration and neither is a pure computation counter.

## Workflow and pilot plan

Use `dry-run` first to write JSON and CSV, then `build` to compile selected IDs. A custom JSON object can be supplied with `--config`; use a matrix row as the field template. Hardware mode requires PySerial in the runner's Python environment, explicit `--approve-flash`, a named probe and serial port, and an explicit selection. It opens UART before hardware reset and uses SWD byte comparison, capture identity, independent decode and audit checks. Identical images already verified in flash can start by reset alone. Run records include the source fingerprint, actual build, firmware hashes, serial data, raw calibration and results. A repeated invocation resumes completed slots and creates a new attempt after a failure or interruption, retaining the old evidence. `summarize` produces a new CSV across all attempts.

Review the plan before hardware execution. Recommended pilots cover the three A-10000 baselines, A-2500 at all three policies to verify the short-window gate, B-5-bg and B-4-ssa for periodic overload, C-poisson-ssa for trace equivalence, and D-4000 for the enlarged audit field. Inspect audit headroom and drain accounting before expanding the matrix. A complete matrix at ten repeats is 550 captures, with 452.5 seconds of measurement windows before drain. At a planning allowance of 12–30 seconds per attempt including build, programming, calibration and UART, allow roughly 1.8–4.6 hours. Actual time depends on image reuse, calibration and event volume.
