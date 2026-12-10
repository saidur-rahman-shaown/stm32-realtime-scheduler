# Phase 7B firmware integration

## Configuration and entry points

| Profile | Server budget | Period | Aperiodic workload | Deterministic arrivals |
| --- | ---: | ---: | ---: | ---: |
| A, default | 2,000 µs | 10,000 µs | 2,000 µs | Every 10,000 µs |
| B | 2,500 µs | 10,000 µs | 2,000 µs | Every 10,000 µs |

Priority order is Task 1 at 11, server at 10, Task 2 at 9, Task 3 at 8, reporter at 1, and idle at 0. The existing RMS analysis ranks the server as a reservation alongside the three periodic tasks, giving Task 1 the equal-period tie. Nominal utilization is 55% and 60% for A and B respectively. Nominal response bounds in that order are 1/3/6/14 ms for A and 1/3.5/6.5/15 ms for B, before implementation overhead and nonpreemptible blocking.

`background_experiment.c` provides the common finite mixed capture and reporter. `sporadic_experiment_init()` creates the server backend, `sporadic_experiment_prepare()` registers its TIM2 source and establishes the drain boundary, and `sporadic_experiment_report()` appends the audit after ordinary job telemetry. `sporadic_runtime.h` exposes the ISR offer, timer service and switch hooks, plus cutoff and final snapshots and read-only reporting fields. `scheduler_sporadic` and `sporadic_replenishment` implement the host-verified policy. The FIFO, arrival generator and task definitions are shared with the earlier experiments.

## Worker and grant enforcement

The static worker waits on a direct notification. Arrival and timer service occur in one TIM2 batch. The server source runs last and wakes a waiting worker only when it has work and usable credit. A notification delivered between the worker publishing its wait state and calling `ulTaskNotifyTake()` is retained. The worker rechecks the policy on every wake. A higher-priority switch settles the outgoing grant and invalidates its compare. A same-task reselection keeps the grant. Resumption takes a new grant before the next chunk can execute. When there is insufficient usable credit the worker parks at its normal priority and preserves its FIFO job, loop index and accumulator.

The worker checks DWT elapsed against `grant - guard` before each chunk. The check and one chunk of at most 256 iterations run in a FreeRTOS critical section. BASEPRI masks TIM2 and task switching for that bounded interval. TIM5 at priority 4 can still interrupt it. The task allows pending interrupts and scheduling between chunks. TIM2 independently requests a stop at the rounded-down threshold and the worker settles at the next checkpoint. Its ISR never suspends a task. The first action on grant expiry, preemption or stop is to prevent any further computational chunk under that grant. [FreeRTOS Cortex-M interrupt and critical-section rules](https://www.freertos.org/Documentation/02-Kernel/03-Supported-devices/04-Demos/ARM-Cortex/RTOS-Cortex-M3-M4)

The budget guard provisions **32,768 cycles** (182.04 µs nominal). The guard accounts for the maximum path from threshold crossing through the remainder of one masked checkpoint, delayed compare delivery and exception entry, higher-priority ISR interference, and the final stop/parking path. The design allocates the following engineering allowances pending hardware review.

| Path component | Provisioned cycles | Basis |
| --- | ---: | --- |
| TIM2 resolution | 180 | One 1 MHz tick at nominal core frequency. The budget alarm rounds early. |
| Masked chunk, check, and terminal bookkeeping | 12,288 | At most 256 iterations and a bounded critical section. GCC emitted explicit shifts and XORs with stack traffic in Debug, and three shifted-register XOR instructions per iteration in Release. |
| TIM2 compare service, release batching and IRQ entry | 8,192 | Three periodic slots, at most eight arrivals per batch, and at most 16 due cohorts. |
| Higher-priority ISR and pending tick allowance | 4,096 | TIM5 can nest inside a chunk or the compare handler. SysTick can run outside the worker critical section. |
| Stop, parking and context-switch overhead | 7,168 | Includes grant settlement and the task-side notification wait. |
| Total allocated | 31,924 | Remaining guard margin is 844 cycles. |

The software bounds loop counts and contains overrun consequences. The allocation is a provisional timing envelope, with target measurements and an independent WCET review still needed for the absolute cycle bounds, nested interrupts, and memory timing. The worker parks when available credit is at or below 34,816 cycles (guard plus 2,048 cycles of entry headroom). It preserves that credit and waits for replenishment; no periodic quota reset or background execution occurs. Any measured overrun latches a failure, stops server computation, and freezes unsettled policy credit. The firmware never clamps the charge or adds a replenishment for that invalid grant. An audit overflow also latches a failure.

## Accounting, clock and cutoff

- The policy time and charged execution both use raw DWT cycles. One positively charged grant corresponds to one Phase 7A dispatch. IRQ and kernel time between grant start and its accounting close is conservatively included. Time while another task is selected is excluded. Switch-hook and worker housekeeping outside a grant is included in scheduled-in server cycles only. CH4 indicates the selected server, including its housekeeping. CH7 encloses each workload chunk. CH4 and CH7 intentionally overlap. CH1, CH3 and CH5 remain periodic execution, CH2 release and arrival batches, CH8 deadline misses, and CH6 reserved.
- Chunk DWT samples include possible TIM5 time during the masked chunk. TIM2 handler-body cycles sampled while the server is selected are reported separately and also included in the applicable scheduled-in/charged intervals. Neither measurement is a complete IRQ breakdown. Compare handler prologue/epilogue, other exception and context-switch boundaries, and GPIO and RTOS costs are not isolated individually.
- The absolute budget compare uses an early-rounded TIM2 offset and is recomputed through the dispatcher on grant settlement. Refills use a ceil-rounded cycle delta plus one TIM2 tick for phase, and actual credit is applied only when the DWT timestamp reaches the due time. Unsigned subtraction handles both wraps within their half-range horizons. DWT is assumed continuous while the experiment runs, with tickless idle disabled and no debugger halts or sleep-clock changes. The builds use the nominal 180 MHz clock. Absolute accuracy requires an independent reference.
- Dispatcher order is cutoff, RMS release/deadline service, arrivals, then server stop/refill and wakeup. One ISR-exit yield follows the batch. The worker issues new grants in task context. Credit arriving during a grant does not enlarge that grant or inherit its activation time.
- The half-open capture interval is one second. Cutoff inhibits both producers, captures the FIFO and policy state, and leaves periodic deadlines, grants and replenishments running during drain. Drain ends when all active jobs finish or one second after cutoff. The final report lists any unfinished FIFO entries and the executing job. Scheduled and charged totals have separate nominal-window and drain portions. The DWT mapping of the nominal edge is approximate at TIM2 tick/read-skew resolution. The cutoff event records the actual ISR snapshot and any unsettled grant charge at that instant.

The shared `workload_step()` performs the original integer recurrence. Boot calibration measures the chunked function separately from periodic workloads, including per-chunk computation state handling. The adapter's trace, locking and policy cost remain outside isolated calibration and can reduce aperiodic service. Each admitted job executes its calibrated count once; no time-based loop or elapsed delay substitutes for computational work. The optional `REALTIME_BACKGROUND_CHUNKED=ON` runs the same calibrated computation in the background mode for comparison. The Phase 6 background build defaults to its original unchunked computation.

## Audit and memory

The reporter waits until drain before transmitting DMA job records and audit rows. A capture begins with boot calibration and the existing mixed RMS binary/CSV report, then appends `Sporadic audit v1` with configuration, totals, health, unfinished IDs, numbered events and a 32-bit FNV-1a footer. The audit records 1,536 events of 16 bytes (24,576 bytes). The 448-slot job buffer fits the default worst-case record bound of 440 (up to two records for each periodic release and one per aperiodic arrival). The server uses a 256-word static stack and a 184-byte policy object. A complete capture additionally requires checking actual audit occupancy, counts, checksums, DMA and job-buffer drops.

Audit rows use DWT timestamps. A grant reports its size and pending credit. A settlement reports charge and available credit. A refill includes its due time, amount and actual processing timestamp. The audit also records early-stop alarms, parking with usable/remaining credit, job completion iteration counts and chunk cycles, cutoff credit and pending cohorts, failure, and end state. The capacity, per-row depth, queue peak and merge count permit replay of the delayed-merge policy. A nonzero failure, timeout, overrun, dropped row or integrity error makes the full validation fail.

`tools/validate_sporadic.py` checks exact grant and queue state using a separate unwrapped clock and a unit-cohort oracle. Each consumed unit is assigned a prior activation and must be at least one period older. The validator also verifies sequence numbers, checksum, actual refill eligibility, FIFO completion, and the boundary snapshots.

## Build and host results

| Firmware configuration | Flash (bytes) | RAM (bytes) |
| --- | ---: | ---: |
| Debug A or B | 61,924 | 101,368 |
| Release A or B | 41,808 | 101,352 |

The four native CTest cases cover the published policy, mocked worker behavior, overrun fail-stop, and the independent audit. The mock crosses TIM2 and DWT wraps, checks simultaneous ready events and notification delivery at the wait boundary, and exercises a cutoff with an executing job, another pending job, and pending replenishments. The audit test replays the generated mock events, rejects altered charge and refill records, and decodes a complete synthetic UART capture. The Phase 6 decoder regression and all six prior firmware modes built or tested successfully as applicable. The chunked background comparison also built. These are build and host results. The calibration and hardware timing procedure below remains pending.

## On-target verification after approval

1. Flash and independently read back the chosen Release ELF. Use detached captures for timing. Open USART2 at 115200, 8N1 before reset and keep recording through the audit footer. Save the raw stream and run `py -3 tools/validate_sporadic.py capture.bin results/phase7/<run>`.
2. Arm a logic analyzer with pre-trigger, trigger on the first CH2 release after reset, and capture at least the 1-second measurement window and possible 1-second drain. Check Task 1 precedes the server at synchronous releases, CH7 stays within CH4, and neither overlaps periodic task execution. In a separate debugger run inspect the saved index and accumulator across a preemption and a budget park.
3. For both profiles, reconcile the expected 170 periodic jobs and 100 offered aperiodic jobs. Check no pre-cutoff releases spill past the boundary, deadline and loss counters, the credit/refill audit, stack and heap margins, and measured CPU demand including implementation overhead. Compare with the chunked background baseline. Profile A offers all of its nominal reservation as computation, so budget-induced suspension or backlog is expected once enforcement overhead is charged.
4. Separately stress release/arrival/refill collisions, cutoff with pending jobs, threshold crossing during a chunk, and higher-priority IRQ interference. Check maximum compare lateness and alarm-to-settlement cycles against the provisional guard components. Review and bound the relevant IRQ, masking, code generation and memory paths before making a worst-case timing claim.
