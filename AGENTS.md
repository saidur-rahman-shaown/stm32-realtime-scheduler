# Realtime_Project instructions

This project is an STM32CubeMX-generated CMake firmware project for the NUCLEO-F446RE (STM32F446RET6, Cortex-M4F). Windows development uses Arm GNU GCC, CMake, Ninja, VS Code, and the onboard ST-LINK over SWD. See [README.md](README.md) for verified tool versions, workspace paths, and commands.

## Build and hardware

- Use the `Debug` or `Release` CMake configure and build presets. Verify firmware changes with `cmake --preset Debug` and `cmake --build --preset Debug`. Firmware outputs are under `build/<preset>/`.
- Preserve the `.ioc` as the source for CubeMX settings. Put application edits in `USER CODE` sections or separate application files. Keep generated code in sync with the `.ioc` when changing peripheral settings. Leave `Drivers/` and `Middlewares/` alone unless a fix specifically requires changes there.
- Confirm with the user before programming or erasing the target. The VS Code programming debug profile writes firmware. Use the attach profile or a read-only SWD probe check for non-programming verification.
- The 180 MHz core clock gives APB1 and APB2 timer clocks of 90 MHz and 180 MHz. TIM2 is a 1 MHz 32-bit timestamp counter. Use unsigned subtraction for timestamps that can cross wraparound. TIM3 and TIM4 are configured for 1 ms and 10 ms updates with NVIC priorities 5 and 6. Keep both stopped at boot and start each explicitly when the experiment needs it. TIM5 serves the HAL tick at priority 4 and must never call FreeRTOS. FreeRTOS owns SysTick and PendSV at priority 15.
- The kernel is FreeRTOS V10.3.1 with the CMSIS-RTOS v2 wrapper. Keep preemption enabled and time slicing disabled. Use ISR-safe FreeRTOS APIs only from priorities 5 through 15.
- Preserve the trace and USART2 wiring. Use direct GPIO register writes and hardware timers for accurate instrumentation. HAL is appropriate for peripheral initialization.

## Clock reference

The original 16 MHz HSI PLL used M=8, N=180, P=2, Q=2, and R=2 for a nominal 180 MHz SYSCLK. The analyzer measured pulse means of 980.818 µs at 24 MS/s and 980.760 µs at 12 MS/s, and a 98.035 ms repetition interval. A reversible SWD test confirmed HSE bypass readiness, and TIM11 input capture found the HSI-fed clock 1.9358% fast relative to the expected ratio to HSE. The NUCLEO was left running the original HSI firmware after the test.

The verified 8 MHz ST-LINK MCO clock configuration uses HSE bypass on PH0, PLL M=4, N=180, P=2, Q=8, and R=2, with voltage scale 1, overdrive, and five Flash wait states. The HSE wiring image was flashed and verified. The analyzer measured a mean of 1,000.740 µs for its nominal 1,000 µs pulse. The board needed no bridge changes. Keep TIM2 at 89/0xFFFFFFFF and preserve the APB dividers and peripheral settings. Absolute clock accuracy requires an independent reference. Use raw TIM2 ticks without software correction.

## Logic analyzer wiring

| Channel | MCU pin | Signal |
| --- | --- | --- |
| CH1 | PA5 | `TRACE_TASK1` |
| CH2 | PC7 | `TRACE_ARRIVAL` |
| CH3 | PA6 | `TRACE_TASK2` |
| CH4 | PA9 | `TRACE_SERVER` |
| CH5 | PA7 | `TRACE_TASK3` |
| CH6 | PA8 | `TRACE_SCHEDULER` |
| CH7 | PB6 | `TRACE_APERIODIC` |
| CH8 | PB10 | `TRACE_DEADLINE` |

The `wiring` build mode uses GPIO BSRR and TIM2 wall time to pulse one channel at a time for 1,000 µs, then blocks for 92 FreeRTOS ticks after CH8.

## CPU workload calibration

The current CMake experiment is `sporadic`, profile A. Use the Release preset for performance measurements. Select `background`, `aperiodic_arrival`, `rms`, `preemption`, `workload`, or `wiring` in a separate build directory to run an earlier experiment. The workload uses a fixed-count integer loop and a volatile output sink. Preserve its assembly characteristics when comparing results.

Collect USART2 boot calibration reports separately for Debug and Release. Startup calibration measures 180,000, 360,000, 540,000, and 900,000 nominal cycles with DWT. It masks configurable interrupts only around an individual fixed-count sample before the scheduler starts, restores PRIMASK, and subtracts timing-harness overhead. Use 32 final samples and a target of less than 0.5% mean error. The running experiment uses CH1, CH3, CH5, and CH7 for 1, 3, 5, and 2 ms respectively, with a 100 ms nominal frame.

## Preemption experiment

- Application modules live in `Application/`. Change task budgets, periods, deadlines and trace channels in the immutable `TaskConfig` table in `tasks.c`. Keep each worker's mutable job state in the scheduler. The boot calibrator measures new budgets and reports failures before starting releases.
- The controlled run registers Task 3 (CH5, 5 ms, priority 2) and Task 1 (CH1, 1 ms, priority 3). TIM2 CC1 compares release them at offsets 0 and 2,000 µs in a 100,000 µs frame. TIM2 retains its 1 MHz timebase, with CC1 configured as an internal alarm at NVIC priority 5. TIM3 and TIM4 stay stopped. CH2 marks high-priority arrivals. CH6 stays reserved.
- FreeRTOS performs dispatch. The switch hooks in the `FreeRTOSConfig.h` USER CODE block and `scheduler_trace.c` account for DWT segments and GPIO levels using task handles. Keep hardware waits, printing, and allocation out of hooks. A same-task reselection does not count as a preemption. Scheduled-in cycles can include time in interrupts and scheduler overhead.
- Completed jobs go into a 16-record buffer drained by the low-priority UART reporter. Preserve the quiet UART window needed for reliable trace timing. After programming with approval, verify the low-high-low waveform and corresponding UART metrics on hardware.
- Assign worker priorities before registration. Keep future background and Sporadic Server policies in their own modules.

## Rate Monotonic Scheduling

- Edit budgets, periods, relative deadlines, offsets, and trace channels in `Application/tasks.c`. RMS includes all `TASK_PERIODIC` entries, calibrates their budgets at boot, and gives shorter periods higher priorities. A tie goes to the smaller `TaskId`. Add an ID, a definition, a trace channel, and enough worker capacity when extending the set. The lowest periodic worker priority is 8 and the reporter runs at 1.
- Keep `scheduler_rms.c` independent of hardware and FreeRTOS. Its integer fixed-priority response-time analysis uses nominal budgets and excludes interrupt and scheduler overhead. The Liu–Layland bound is sufficient, with exact constrained-deadline analysis available for sets above the bound.
- `periodic_release.c` owns the periodic schedule. Register it as a source with `tim2_dispatch.c`, which owns CC1 arbitration through `tim2_alarm.c`. Preserve timer phase across counter wrap and overdue compares. Batch notifications before yielding, bound work per ISR, retain unfinished jobs on overrun, and advance the dropped job's ID and absolute release time. Future policies can set their own priorities and reuse `scheduler.h` and the release engine.
- Record a unique deadline miss per accepted job. TIM2 checks outstanding deadlines one tick after the absolute deadline and completion checks the same deadline. Keep the blocking calls out of the workers and ISR. CH2 marks an ISR release batch, CH8 marks a miss with a timed pulse, and CH1, CH3, and CH5 show dispatch segments. The 64-event queue and USART2 TX DMA publish distinct release drops, deadline misses, and telemetry losses. Preserve the Phase 3 CSV format for `preemption`.

## Aperiodic arrival experiment

- `aperiodic_arrival.c` builds the finite arrival trace before starting TIM2 CC1 delivery. Keep all Poisson sampling and logarithms outside the ISR. Change the interval, seed, and burst parameters in `experiment_config.h`. Select the model, `REALTIME_ARRIVAL_TRACE_JOBS`, and `drain`, `saturation`, or `mixed` verification profile through CMake. The reporter reconstructs planned offsets from the original seed. Preserve the five-byte trace storage per offer and the full-width actual timestamp.
- `aperiodic_queue.c` has one producer at TIM2's FreeRTOS-safe IRQ priority. Task access uses a FreeRTOS critical section. Keep the overflow policy of rejecting the newly offered job, and track test removal separately from execution and job completion. Reset the FIFO after producers and consumers stop.
- `aperiodic_experiment.c` calibrates the aperiodic budget in `tasks.c`, records CH2 arrival batches, and saves admission outcomes for report-after-capture. The test consumer only removes jobs. CH7 and CH4 are reserved for actual aperiodic and server execution. In a mixed run use the RMS binary stream and the aperiodic CSV section to identify the two sources sharing CH2.
- Register release and arrival sources through the shared dispatcher. Keep CCR1 writes in the TIM2 alarm driver. Report late arrivals, queue overflows, and telemetry losses independently. Preserve the previous experiment modes and results.

## Background scheduling

- `scheduler_background.c` owns the single static FIFO worker at FreeRTOS priority 2. Keep the RMS workers at priorities 10, 9, and 8 and the reporter at 1. Notify the worker from TIM2 on successful empty-to-nonempty admission. A pending notification must survive the worker's empty check and entry into the wait. Keep the computation preemptible and calibrate only at startup.
- Reuse the scheduler trace hooks for CH7. Begin measurement when the worker takes a job and close the segment on preemption or completion. Reopen on resumption. Keep CH4 and CH6 reserved. CH2 marks release and arrival batches and the telemetry identifies each source.
- `background_experiment.c` defines a half-open TIM2 window. At cutoff, stop both producers, snapshot the executing job and FIFO order, and drain admitted jobs. Preserve separate cutoff and drain metrics. Validate capture capacity before enabling the timer. Collect all job records in RAM so the priority-1 reporter can defer UART until the drain finishes. Track FIFO rejection separately from measurement losses.
- The reporter uses a 1,024-byte `defaultTask` stack. Keep `Realtime_Project.ioc` and the generated FreeRTOS task attributes in sync. Decode the mixed binary and CSV report with `tools/decode_background.py`.

## Sporadic Server policy

- Keep `scheduler_sporadic.c` and `sporadic_replenishment.c` independent of the HAL, RTOS and board. See the [Phase 7A design and host tests](tests/phase7_host/DESIGN.md) for the published model, API and interference assumptions.
- Default capacity is 2,000 µs per 10,000 µs. The adapter must enforce each dispatch grant and settle actual execution before resumption. Keep estimated wall time, time spent preempted, and job state outside budget charging. Use one timestamp and execution unit and enforce the modulo timestamp horizon. On queue saturation, delay cohorts to the later due time.
- `sporadic_runtime.c` owns the static server, DWT accounting, grant checks, and parking. The priority order is Task 1 at 11, server at 10, Task 2 at 9, Task 3 at 8, and reporter at 1. Preserve the partially executed job and its accumulator across replenishment. CH4 traces server selection and CH7 traces computational chunks.
- Use TIM2 dispatch order cutoff, periodic release/deadline service, aperiodic arrivals, then server budget/refill service. Keep the worker's BASEPRI-protected computation bounded to one chunk and budget checking before every chunk. Treat any overrun as a failed experiment and preserve the captured audit. Keep replenishment eligibility in raw DWT cycles with conservative TIM2 conversion.
- Profile A uses 2,000 µs per 10 ms and profile B uses 2,500 µs per 10 ms. Use `tools/validate_sporadic.py` for complete captures. See the [Phase 7B integration report](tests/phase7_host/INTEGRATION.md) for guard assumptions and the on-target verification procedure.

- Phase 7C.1 uses 8-byte audit records with reserved terminal snapshots. Keep the 32,768-cycle guard and use the configurable threshold above it. Require a detached one-second `complete_valid` hardware audit before comparisons. See the [audit v2 design](tests/phase7_host/AUDIT_V2.md).

## Phase 8A experiment framework

- Generate experiment configurations with `tools/phase8.py`. Use a fresh output directory for a changed source or plan. Keep the task definitions in `tasks.c` and the policy implementations independent of the experiment matrix.
- Use identical seeds, planned traces and windows at matched points. Treat workload overload as an experimental outcome only when capture and budget verification pass. Keep flash execution explicitly approval-gated and review the [pilot plan](tests/phase8_host/EXPERIMENTS.md) before hardware runs.
- Phase 8B evidence is under `results/phase8/pilot/`. Start with P1 and preserve the gate and raw captures. Use the 250 ms prefix only for fields supported by telemetry, and preserve full-window and drain results separately. Stop a case after overflow or failed verification and retain its attempt. Restore the verified Phase 7 Profile A image after pilot work.

## Phase 8C final hardware dataset

- Preserve the 550 final captures under `results/phase8/final/` and the 60 pilot captures under `results/phase8/pilot/`. The execution plan, source hashes, readback evidence, verification outcomes, and dataset checksums are recorded with the final results.
- Use run-level repetitions for primary statistical comparisons and match Poisson runs by seed and planned trace hash. Use the half-open firmware measurement window, the separate 250 ms prefix where reconstructible, and the separate drain ledger. Keep offered-job completion and rejection ratios beside completed-job latency.
- Scheduled-in and charged cycles can include instrumentation or interrupt activity. Keep exact pure computational utilization blank where the frozen telemetry cannot recover it. Treat expected overload as an accepted result only when the capture and independent audit pass.

## Research plan

The baseline provides the development environment and board initialization. Implement scheduling algorithms only when requested. The experiments compare periodic RMS and the background and Sporadic Server aperiodic policies.

| Periodic task | WCET | Period | Relative deadline |
| --- | ---: | ---: | ---: |
| Task 1 | 1 ms | 10 ms | 10 ms |
| Task 2 | 3 ms | 20 ms | 20 ms |
| Task 3 | 5 ms | 50 ms | 50 ms |

Aperiodic jobs initially require 2 ms of execution time. Use native FreeRTOS APIs in the experiments and capture GPIO events on an external logic analyzer. Measure releases, completions, response times, deadline misses, preemptions, scheduling overhead, aperiodic response times, and behavior under rising load and overload.
