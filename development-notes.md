# Realtime_Project

This baseline targets the NUCLEO-F446RE (STM32F446RET6, Cortex-M4F). It initializes the board, starts the TIM2 timestamp counter, and runs CubeMX's default CMSIS-RTOS v2 thread. TIM3 and TIM4 are configured for the scheduling experiments and start only when an experiment enables them.

## Windows environment

The STM32CubeIDE for Visual Studio Code Bundle Manager supplied the command-line tools. The workspace uses the following verified versions.

| Tool | Version | Bundle under `%LOCALAPPDATA%\stm32cube\bundles` |
| --- | --- | --- |
| Arm GNU GCC | 14.3.1 | `gnu-tools-for-stm32\14.3.1+st.2` |
| Arm GNU GDB | 15.2.90.20241229-git | Same bundle as GCC |
| GNU objcopy | 2.44.0.20250616 | Same bundle as GCC |
| CMake | 4.2.3 | `cmake\4.2.3+st.1` |
| Ninja | 1.13.2 | `ninja\1.13.2+st.1` |
| STM32CubeProgrammer CLI | 2.24.0 | `programmer\2.24.0+st.1` |
| ST-LINK GDB Server | 7.14.0 | `stlink-gdbserver\7.14.0+st.2` |

Open the project folder in VS Code. Install the workspace recommendations if needed. This setup used Microsoft C/C++ 1.35.6, CMake Tools 1.25.10, and STM32CubeIDE for VS Code 3.12.0 with the ST-LINK debugger 1.6.0. The debugger uses the STM32F446 SVD from the installed Keil STM32F4xx_DFP 3.1.1 CMSIS pack under `%LOCALAPPDATA%\Arm\Packs`.

On another Windows machine, use the STM32 extension's Bundle Manager to install the listed bundles. Add each bundle's `bin` directory to the user PATH, preserving existing entries. If your versions or installation locations differ, update the corresponding paths in `.vscode`. Open a new PowerShell window or a fresh workspace terminal after updating PATH. The [STM32CubeCLI bundle guide](https://dev.st.com/stm32cube-docs/stm32cubecli/latest/en/docs/markup/STM32CubeCLI_Getting_Started/STM32CubeCLI_Bundles.html) also documents how to install bundles from the command line.

## Build

Run these commands from the project root.

```powershell
cmake --list-presets=all
cmake --preset Debug
cmake --build --preset Debug
cmake --preset Release
cmake --build --preset Release
```

In VS Code, **Ctrl+Shift+B** runs **Build Debug**. **Tasks: Run Task** exposes Configure, Build, Clean, Rebuild, and Flash tasks for both presets. **CMake: Select Configure Preset** selects the preset for CMake Tools commands. IntelliSense uses the Debug compilation database at `build/Debug/compile_commands.json`, created by configuring Debug once.

Each preset produces `Realtime_Project.elf`, `.hex`, `.bin`, and `.map` in `build/<preset>/`. Their Cortex-M4F code uses Thumb-2 and the single-precision hardware floating-point ABI.

| Build | Flash (512 KiB) | RAM (128 KiB) |
| --- | ---: | ---: |
| Debug | 38,268 B (7.30%) | 44,880 B (34.24%) |
| Release | 25,208 B (4.81%) | 44,880 B (34.24%) |

These figures describe the Phase 3 firmware used for the saved hardware capture. The RAM totals include the 32 KiB FreeRTOS heap, two static 768-byte worker stacks, a 640-byte metrics ring, and the linker's heap and stack reservation.

## Flash and debug

Connect the USB cable to the onboard ST-LINK. STM32CubeProgrammer detected this NUCLEO-F446RE over SWD and read the device ID `0x421`. The ST-LINK firmware reported `V2J46M32`, and Windows assigned its virtual serial port `COM_PORT`.

```powershell
STM32_Programmer_CLI -l stlink
STM32_Programmer_CLI -c port=SWD mode=HOTPLUG -r32 0xE0042000 4
```

When ready to program, run **Flash Debug via ST-LINK** in VS Code or use the following command. For Release, substitute `Release` for `Debug`. Programming rewrites the affected flash sectors, verifies the image, and resets the target.

```powershell
STM32_Programmer_CLI -c port=SWD mode=UR -w '.\build\Debug\Realtime_Project.elf' -v -rst
```

- **STM32 Debug (program and stop at main)** builds Debug, programs the target through ST-LINK, and stops at `main`. Use the editor gutter for breakpoints and the STM32 register views for peripheral inspection.
- **STM32 Attach (no programming)** starts the ST-LINK GDB server in attach mode and uses the existing Debug ELF for symbols. Build Debug before attaching. Source lines and variable names are reliable when the ELF matches the firmware on the board. If the GDB server task remains active after disconnecting, use **Tasks: Terminate Task** to stop it before flashing or starting the programming debug profile.

STM32CubeProgrammer verified the timer bench and baseline Debug images by flash readback. Command-line GDB traced each reset through `main`, `osKernelStart`, `xPortStartScheduler`, and `StartDefaultTask`. Fault registers remained clear, and the fault and FreeRTOS failure breakpoints were never hit during the tests. On the baseline image, TIM2, TIM5, and SysTick kept counting while TIM3 and TIM4 remained at zero with their counters and update interrupts disabled. The VS Code profiles were checked against the installed extension's schema. Interactive VS Code validation was unavailable.

## Hardware configuration

The prepared build uses the 8 MHz ST-LINK MCO input on PH0 in HSE bypass mode. Its PLL uses M=4, N=180, P=2, Q=8, and R=2. SYSCLK and HCLK are nominally 180 MHz with voltage scale 1, overdrive enabled, and five Flash wait states. APB1 uses ÷4 for 45 MHz and 90 MHz timer clocks. APB2 uses ÷2 for 90 MHz and 180 MHz timer clocks. PLLQ provides 45 MHz and PLLR provides 180 MHz. USB OTG, SDIO, and the auxiliary PLLs are disabled in this project. A future USB configuration needs a dedicated 48 MHz clock source. [STM32F446 datasheet](https://www.st.com/resource/en/datasheet/stm32f446re.pdf) · [STM32F446 reference manual](https://www.st.com/resource/en/reference_manual/dm00135183.pdf#page=129)

| Timer | Prescaler | Auto-reload | Operation | NVIC priority |
| --- | ---: | ---: | --- | ---: |
| TIM2 | 89 | 4,294,967,295 | 32-bit free-running 1 MHz timestamp counter | — |
| TIM3 | 89 | 999 | 1 ms update interrupt when started by an experiment | 5 |
| TIM4 | 89 | 9,999 | 10 ms update interrupt when started by an experiment | 6 |
| TIM5 | 89 at 180 MHz SYSCLK | 999 | 1 ms HAL timebase. The callback only advances the HAL tick. | 4 |
| SysTick | — | — | 1 ms FreeRTOS tick | 15 |
| PendSV | — | — | FreeRTOS context switching | 15 |

TIM2 starts without an interrupt. TIM3 and TIM4 stay stopped at boot and acknowledge updates through HAL once an experiment starts them. USART2 uses PA2 for TX and PA3 for RX at 115200 baud, 8N1, with no flow control.

The earlier timer bench test used the HSI clock configuration. It verified live prescalers, auto-reload values and interrupt priorities, observed a TIM2 rollover after preloading the counter near its maximum, and measured TIM3, TIM4, and SysTick intervals against the core cycle counter. The debugger temporarily froze TIM2 through TIM5 during halts and restored the original freeze settings afterward.

The bundled FreeRTOS V10.3.1 kernel uses the GCC ARM_CM4F port and CMSIS-RTOS v2 wrapper. It enables preemption, idle yielding, tracing, and both static and dynamic allocation. Time slicing and tickless idle are disabled. It uses 32-bit ticks at 1,000 Hz, 56 priorities, and a 32,768-byte `heap_4` allocator. Stack-overflow detection uses method 2, and both the stack-overflow and malloc-failure hooks call `Error_Handler()`. FreeRTOS ISR-safe calls require NVIC priority 5 through 15. TIM5 at priority 4 must stay outside FreeRTOS.

## Clock investigation

The firmware used for the original capture ran from the nominal 16 MHz HSI through PLL M=8, N=180, P=2, Q=2, and R=2. Live readback showed `RCC_CR=0x03008783`, `RCC_PLLCFGR=0x22002D08`, and `RCC_CFGR=0x0000940A`. The observed 1,000 µs pulses averaged 980.818 µs at 24 MS/s and 980.760 µs at 12 MS/s, with a 98.035 ms repetition interval and about −1.92% pulse-width error. `delay_us()` polls a volatile TIM2 count and uses unsigned subtraction across rollover. The discrepancy is consistent with the rate of the clock feeding the timer.

Over SWD, HSE bypass asserted `HSERDY` (`RCC_CR=0x03078783`) while the running PLL continued using HSI. A temporary SRAM probe counted 93,944 TIM11 ticks across 64 input-capture intervals of the divided HSE clock. This is 1.9358% above the expected clock ratio and predicts a 981.010 µs pulse if HSE is exactly 8 MHz. All probe settings and scratch memory were restored, and GDB detached. [RM0390 TIM11 clock measurement](https://www.st.com/resource/en/reference_manual/dm00135183-stm32f446xx-advanced-arm-based-32-bit-mcus-stmicroelectronics.pdf#page=126)

ST documents the 8 MHz MCO route on MB1136 C-02 and later boards. For that route, SB16, SB50, and SB54 are closed, SB55 is open, and R35 and R37 are unpopulated. The bypass test established that the connected board receives a clock on PH0. The physical revision sticker and individual bridges were uninspected. No hardware modifications were made. [NUCLEO-64 user manual, §7.9.1](https://www.st.com/resource/en/user_manual/um1724-stm32-nucleo64-boards-mb1136-stmicroelectronics.pdf#page=25)

The HSE Debug wiring image was subsequently programmed and verified byte for byte. Live RCC registers confirmed HSE bypass, HSE and PLL ready, PLL M=4/N=180/P=2, and PLL as the active SYSCLK source. GDB verified TIM2 and FreeRTOS startup and detached before capture. The analyzer then measured a mean of 1,000.740 µs for the nominal 1,000 µs pulse. An independent calibrated reference is still needed to establish absolute accuracy.

## Logic analyzer wiring

All trace pins are push-pull outputs initialized low with no pull resistors.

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

The `wiring` experiment pulses CH1 through CH8 in order. `defaultTask` sets each pin through GPIO BSRR, waits 1,000 µs against the free-running TIM2 counter, and resets the pin before moving to the next one. After CH8, the task blocks for 92 FreeRTOS ticks and repeats. Build this mode in a separate directory to preserve the workload builds.

```powershell
cmake --preset Debug -B build/WiringCheck -DREALTIME_EXPERIMENT=wiring
cmake --build build/WiringCheck
```

## CPU workload calibration

The `REALTIME_EXPERIMENT=workload` mode enables DWT CYCCNT using CMSIS and checks that it advances. The experiment measures a fixed-iteration integer xorshift loop. Each call keeps its state local and writes the final value to a volatile sink. Build with the Debug or Release preset and collect the report for each build separately. Calibration runs on the board at each boot. Use a separate build directory to keep the current RMS image available.

```powershell
cmake --preset Release -B build/WorkloadCheck -DREALTIME_EXPERIMENT=workload
cmake --build build/WorkloadCheck
```

1. The boot report shows DWT cycles and TIM2 elapsed counts side by side for a seed run. Separate seed samples estimate cycles per iteration. A live preflight on the existing HSE wiring image measured 180,340 DWT cycles across 1,002 TIM2 counts between CH1 trace calls. Both counters were stationary at the breakpoints. The probe restored the debug settings before detaching. This checks the counter ratio because both counters share the MCU clock.
2. Before the scheduler starts, calibration measures the minimum of 16 empty timing calls and subtracts that harness overhead. Each workload sample saves PRIMASK, masks configurable interrupts for one fixed-count run, then restores PRIMASK before processing the result. Candidate counts are capped at 240,000 and tightened using the seed. Samples over 1,080,000 cycles are rejected after interrupts are restored. Starting calibration before FreeRTOS avoids delaying its ticks. The HAL timebase can coalesce pending ticks during an isolated sample.
3. The search uses five samples per candidate and up to eight passes, keeping the iteration count closest to the target. It then collects 32 fresh samples and reports the minimum, mean, maximum, population standard deviation, and signed mean error. The report marks errors below 0.5% as `OK`.

Connect to USART2 at 115200 baud (8N1, ST-LINK virtual COM port) before reset to collect the boot CSV. The report is sent before the GPIO sequence starts. On-target Debug and Release measurements are recorded in [the calibration CSV](results/phase2/calibration.csv). All eight budgets met the 0.5% target. The raw reports from both verified runs and the standalone Release boot are in the same directory.

| Channel | Workload | Nominal cycles |
| --- | ---: | ---: |
| CH1 / PA5 | 1 ms | 180,000 |
| CH3 / PA6 | 3 ms | 540,000 |
| CH5 / PA7 | 5 ms | 900,000 |
| CH7 / PB6 | 2 ms | 360,000 |

In workload mode, `defaultTask` raises one trace pin around each computational call, with normal interrupt handling, and starts the next sequence on a 100-tick cadence. The logic analyzer measures wall time, including GPIO overhead and any interrupts that occur during a pulse. The UART statistics describe isolated CPU execution.

## Phase 3 preemption experiment

Select `preemption` explicitly to repeat Phase 3. Use Release for hardware performance measurements. Debug supports source-level inspection.

```powershell
cmake --preset Release -DREALTIME_EXPERIMENT=preemption
cmake --build --preset Release
```

### Application modules

| Module | Responsibility |
| --- | --- |
| `Application/tasks.c` and `tasks.h` | Immutable task definitions and `tasks_execute()` for one calibrated, preemptible job |
| `Application/scheduler.c` and `scheduler.h` | Calibrates registered budgets, creates static FreeRTOS workers at caller-selected priorities, gates releases, and exposes runtime state |
| `Application/scheduler_trace.c` and `scheduler_trace.h` | Maps FreeRTOS task handles to active jobs, drives execution GPIOs and opens or closes DWT segments |
| `Application/metrics.c` and `metrics.h` | Collects release, first dispatch, completion, cycles and switch counts in a bounded completed-job buffer |
| `Application/experiment.c` and `experiment.h` | Mode selection, TIM2 compare release pattern, and UART reporting outside job intervals |
| `Application/experiment_config.h` | Frame, release offset, priorities, worker stacks and buffer capacity |
| `Application/workload_calibration.c` and `workload_calibration.h` | Shared startup calibration for workload and preemption modes, with rejection of invalid or out-of-tolerance budgets |

The task table is separate from each registered worker's runtime state. A zero period or deadline on an event-driven job means it is unspecified.

| ID | Type | Budget (µs) | Period (µs) | Deadline (µs) | Initial offset (µs) | Trace |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| Task 1 | Periodic | 1,000 | 10,000 | 10,000 | 0 | CH1 |
| Task 2 | Periodic | 3,000 | 20,000 | 20,000 | 0 | CH3 |
| Task 3 | Periodic | 5,000 | 50,000 | 50,000 | 0 | CH5 |
| Aperiodic | Event-driven | 2,000 | — | — | 0 | CH7 |

The preemption test registers only Task 3 at priority 2 and Task 1 at priority 3. Its release pattern uses the separate 100,000 µs frame and 2,000 µs high-priority offset in `experiment_config.h`. RMS uses the periodic definitions in the table.

### Release timing and trace

TIM2 CC1 raises an interrupt on an internal compare at priority 5. The 1 MHz counter and pin configuration stay in place. The ISR programs the next compare from the previous deadline, records the actual notification time, then releases a worker with a direct FreeRTOS notification and requests a yield when needed. TIM3 and TIM4 stay stopped. TIM5 at priority 4 can still interrupt the test and makes no RTOS calls. A live register check on the existing firmware confirmed that TIM2 raised the CC1 compare flag with the channel output and interrupt disabled. The test restored the timer registers and detached GDB. [STM32F446 TIM2 reference](https://www.st.com/resource/en/reference_manual/rm0390-stm32f446xx-advanced-armbased-32bit-mcus-stmicroelectronics.pdf#page=556)

| Approximate time from frame release | CH5 / PA7 (low) | CH1 / PA5 (high) | CH2 / PC7 (arrival) |
| --- | --- | --- | --- |
| 0 to 2 ms | High | Low | Low |
| At 2 ms | Falls as high takes over | Rises on dispatch | Short pulse during high release ISR |
| 2 to 3 ms | Low | High | Low after release ISR |
| 3 to 6 ms | High again until the job completes | Low | Low |
| 6 to 100 ms | Low | Low | Low |

CH2 brackets the high job's release ISR, including an attempted release if the worker is busy. CH6 is reserved and stays low. The release offset is measured from the actual low notification timestamp to the actual high notification timestamp, with 1 µs TIM2 resolution. A late alarm that would miss the next compare restarts the frame from a fresh deadline.

The two FreeRTOS callbacks live in the `Defines` USER CODE block in `Core/Inc/FreeRTOSConfig.h`. Switch-out closes the selected job's DWT segment and clears its execution GPIO. Switch-in looks up the incoming handle and reasserts the GPIO for an active job. Idle, the reporter, and workers waiting for a release produce no execution trace. The code counts true dispatches and counts a preemption only when an unfinished job gives way to a different task. A same-task reselection can produce a short GPIO notch without adding a preemption. DWT segment totals can include interrupt execution and part of the scheduler and hook overhead.

### UART output and extending the experiment

The boot UART report gives the calibrated iterations for the current build. Once releases start, the priority-1 reporting task prints one CSV row per completed job. The rows include scheduled and actual TIM2 release timestamps, actual release offset, start latency, response time, scheduled cycles, preemptions, switch-ins, and cumulative release and buffer-drop counts. Unsigned subtraction makes the elapsed fields safe across a timer wrap. The reporter checks that no job is active and keeps a 25 ms margin to the next timer compare before starting a bounded UART transfer. It reports the previous transfer's completion slack and cumulative UART window errors. The workload workers never print.

The [Release capture summary](results/phase3/summary.csv) covers 120 consecutive frames and 240 jobs. Every low job was preempted once and dispatched twice. Every high job ran with zero preemptions. The mean scheduled-in times were 5,017.263 µs for Task 3 and 1,004.362 µs for Task 1. See [the measurement notes](results/phase3/methodology.txt) for the capture and debugger verification details.

To change a workload, edit `TaskConfig.execution_budget_us` in `tasks.c`. The scheduler calibrates the requested budget at startup. Registration fails visibly if the requested workload cannot be calibrated inside the bounded sampling limits. Adjust the experiment's offset if the new low budget would finish before the high release. Adding tasks also requires increasing the static worker capacity in `experiment_config.h` when it exceeds two workers.

A policy can assign priorities using `scheduler_register_task()`, enable the release interface using `scheduler_start()`, and notify workers via `scheduler_release_from_isr()` at a valid NVIC priority. `scheduler_init()` runs before starting FreeRTOS, `scheduler_get_runtime()` provides access to a registered worker, and `scheduler_has_active_jobs()` lets the Phase 3 reporter find an idle window. The Phase 4 release engine reuses the worker, metrics, trace, and TIM2 alarm modules.

## Phase 4 rate monotonic experiment

Select `rms` explicitly for the Phase 4 experiment. The captures and statistics from the earlier experiments remain under `results/`.

```powershell
cmake --preset Debug -DREALTIME_EXPERIMENT=rms
cmake --build --preset Debug
cmake --preset Release -DREALTIME_EXPERIMENT=rms
cmake --build --preset Release
```

| Module | Responsibility |
| --- | --- |
| `Application/scheduler_rms.c` and `.h` | Pure priority ranking, total utilization, Liu–Layland bound, and response-time analysis |
| `Application/periodic_release.c` and `.h` | Policy-independent TIM2 releases, active deadline checks, and drop counters |
| `Application/tim2_alarm.c` and `.h` | Internal CC1 compare and overdue handling shared with Phase 3 |
| `Application/rms_experiment.c` and `.h` | Selects periodic definitions, calibrates and registers workers, reports analysis, and starts the experiment |
| `Application/periodic_telemetry.c` and `.h` | Lower-priority binary reporting over USART2 TX DMA |
| `tools/decode_rms.py` | Converts one raw serial recording to job and status CSV files |

### Priorities and theoretical response

Edit the `TaskConfig` fields in `Application/tasks.c`. The boot calibrator uses the execution budget to choose each worker's iteration count. The period drives both ranking and release frequency. The relative deadline is measured from the scheduled release. Set the initial offset to zero for synchronous release. To add a periodic task, define a `TaskId` and a `TASK_PERIODIC` entry, assign a trace channel, and increase `SCHEDULER_MAX_WORKERS` if needed. Review stack, queue, UART bandwidth, and available priority levels for the enlarged set.

`rms_assign_priorities()` orders tasks by ascending period, breaking ties by ascending `TaskId`, then assigns descending FreeRTOS priorities. The longest-period worker gets priority 8. Priorities below 8 leave room for a future server and support tasks, and higher unused priorities are available for system management. FreeRTOS performs dispatch. The policy API also provides `rms_utilization()`, `rms_utilization_bound()`, and `rms_response_time_us()`.

| Task | Budget (µs) | Period (µs) | Deadline (µs) | Priority | Theoretical response bound (µs) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 | 1,000 | 10,000 | 10,000 | 10 | 1,000 |
| 2 | 3,000 | 20,000 | 20,000 | 9 | 4,000 |
| 3 | 5,000 | 50,000 | 50,000 | 8 | 9,000 |

Total nominal utilization is 0.350000. The Liu–Layland bound is 0.779763 for three independent implicit-deadline tasks. The bound is sufficient. A task set above it can still be schedulable. The constrained-deadline analysis starts with `R = C` and iterates `R_next = C + sum(ceil(R / T_h) * C_h)` over higher-priority tasks in priority order. Each step checks for deadline excess before accumulating interference. It stops at a fixed point, deadline excess, or a 4,096-step limit. A deadline longer than the task's period or an iteration limit gives an inconclusive result for that task. Analysis is reported at boot and the experiment can run an overloaded set to observe misses. The model assumes independent, preemptible jobs, uses nominal budgets in place of proven WCETs, and excludes IRQ and scheduler overhead. The UART job records are separate runtime measurements.

### Releases, overruns, and deadlines

After startup, `periodic_release_start()` sets each first release to a common future TIM2 count plus that task's offset. CC1 always targets the earliest release, outstanding deadline check, or end of a deadline pulse. The release phase advances from the prior absolute release by whole periods. For an overdue interrupt, the engine skips and counts earlier due releases in constant time and offers the newest due release for each task. All notifications in one ISR batch are issued before requesting a single FreeRTOS yield. CH2 pulses once around that whole batch. A batch includes attempted releases that get dropped.

If a worker still owns an active job, the new release is counted as an active-job overrun and dropped. A job in the short handoff after completion can also cause a drop and has a separate counter. Task IDs and per-task job IDs identify accepted jobs, with gaps for dropped slots. All drop paths advance the absolute schedule. TIM2 comparisons use unsigned subtraction with a half-range limit of about 35.8 minutes. Keep each period, deadline, startup lead plus offset, and any gap in servicing an alarm within that range. The counter and job IDs wrap naturally. A policy can reuse the release service after it registers workers at its own chosen priorities.

Each job's absolute deadline is its scheduled release plus its relative deadline. Completion exactly at the deadline counts as on time. TIM2 checks whether the job remains active one microsecond later and emits a deadline snapshot even if the job never finishes. The worker's completion path checks the same boundary and the miss flag prevents double-counting. CH8 is timer-cleared after a nominal 12 µs pulse. Overlapping deadline events can extend one pulse. The miss counter and job IDs carry the individual events. Accepted-job deadline misses, release drops, and telemetry losses have separate counters. CH1, CH3, and CH5 show time selected by the RTOS. CH4, CH6, and CH7 remain low in this mode.

### Expected first 100 ms on the logic analyzer

| Release time from first batch (ms) | CH2 releases | Ideal execution intervals (ms) |
| ---: | --- | --- |
| 0 | Tasks 1, 2, 3 | CH1 0–1, CH3 1–4, CH5 4–9 |
| 10, 30, 70, 90 | Task 1 | CH1 for 1 ms after each release |
| 20, 40, 60, 80 | Tasks 1, 2 | CH1 for 1 ms, then CH3 for 3 ms |
| 50 | Tasks 1, 3 | CH1 50–51, CH5 51–56 |
| 100 | Tasks 1, 2, 3 | Sequence repeats |

Idle intervals follow each row. The nominal schedule contains no preemptions because each release batch finishes before the next one arrives. Timing overhead can shift the measured edges. CH8 should remain low for the baseline.

### Recording and decoding

Capture the raw USART2 stream at 115200 baud, 8N1. Boot and calibration lines are ASCII. The `RMS telemetry v1` marker starts binary packets with zero delimiters and CRC-16. Save the bytes as received by the serial port. This command extracts job records and one-second status samples from a single boot.

```powershell
py tools/decode_rms.py capture.bin --jobs jobs.csv --status status.csv
```

Completed-job records include all timestamps, scheduled-in cycles, dispatches, preemptions, and miss status. The decoder derives response time, start latency, and release jitter by unsigned subtraction. In an unfinished deadline snapshot, completion and response are blank. A later completion may carry the same miss flag for the same job. Use the unique miss counter in the status data when counting misses. Scheduled-in DWT cycles may include interrupt and dispatch overhead. The 32-bit cycle totals are exact within a single cycle-counter span of about 23.9 seconds at the nominal clock.

The 64-entry queue uses 3,072 bytes. Normal traffic is 170 job packets/s at 42 bytes each, plus one 46-byte status packet/s, for **7,186 bytes/s** or **62.4%** of the 115200-baud 8N1 link. The priority-1 task sends up to eight packets at a time by USART2 TX DMA and polls completion on a one-tick cadence. No TX interrupt runs during workers. USART2 baud and GPIO configuration are unchanged. Status tracks queue high water, drops, DMA errors, events at risk from incomplete transfers, and completed transmission bytes. The decoder derives throughput from the byte and timestamp deltas. A sustained overload that starves the reporter can delay output or fill the queue. Check the counters and actual timing on target. [STM32F446 reference manual, table 28](https://www.st.com/resource/en/reference_manual/dm00135183.pdf#page=204)

### Host checks

The host test links the production policy, release engine, worker manager, and metrics queue to simulated timer and FreeRTOS notification interfaces. It covers reordered and equal periods, response-time bounds, a schedulable set above the Liu–Layland bound, an unschedulable set, overflow, simultaneous and offset releases across TIM2 wrap, overdue skips, overruns, an unfinished deadline miss, and a full buffer.

```sh
cc -std=c11 -Wall -Wextra -Werror -DREALTIME_RMS_EXPERIMENT \
  -Itests/phase4_host -IApplication -ICore/Inc \
  tests/phase4_host/test_phase4.c Application/scheduler_rms.c \
  Application/periodic_release.c Application/tim2_dispatch.c \
  Application/scheduler.c Application/metrics.c \
  -lm -o /tmp/test_phase4
/tmp/test_phase4
```

The Phase 4 hardware build used 31,016 bytes of flash and 48,648 bytes of RAM in Release. The matching Debug build used 45,900 bytes of flash and 48,656 bytes of RAM. The three workers each have a static 768-byte stack. The reporter retains the 512-byte `defaultTask` stack. See the saved baseline for its measured stack, DMA, and timing results.

## Phase 5 aperiodic arrivals

Select `aperiodic_arrival` for the Phase 5 arrival experiment. It calibrates the aperiodic budget from `tasks.c` and stores the iteration count with each admitted job. The default budget is 2,000 µs. The jobs are soft real-time and carry separate scheduled arrival, actual arrival, first dispatch, and completion fields.

| Module | Responsibility |
| --- | --- |
| `Application/aperiodic_arrival.c` and `.h` | Configurable generator, finite trace preparation, bounded ISR replay |
| `Application/aperiodic_queue.c` and `.h` | 64-entry FIFO and admission, execution, and removal accounting |
| `Application/aperiodic_experiment.c` and `.h` | Test profiles, calibration, CH2 instrumentation, and post-capture reporting |
| `Application/tim2_dispatch.c` and `.h` | Shared CC1 event arbitration for RMS and aperiodic arrivals |
| `Application/uart_dma_tx.c` and `.h` | USART2 DMA transport shared with RMS telemetry |

### Configure and build

```powershell
cmake --preset Release -DREALTIME_EXPERIMENT=aperiodic_arrival -DREALTIME_ARRIVAL_MODEL=deterministic -DREALTIME_ARRIVAL_TEST=drain
cmake --build --preset Release
```

Use `poisson` or `burst` for the other models. The `drain` profile runs an arrival-only test consumer that removes items in FIFO order and records the removals. `saturation` disables the consumer. `mixed` streams the original 35% RMS task set during the finite arrival capture and uses the same aperiodic test consumer. At the end of a mixed run the reporter closes periodic releases and gives already accepted jobs a bounded opportunity to finish before flushing the RMS telemetry.

Change `APERIODIC_INTERVAL_US`, the burst spacing and period, or the seed in `Application/experiment_config.h`. Select the trace length with `-DREALTIME_ARRIVAL_TRACE_JOBS=1000`. The default is 1,000 arrivals at 10,000 µs spacing. The default burst has four arrivals spaced 500 µs apart with a 40,000 µs start-to-start period. A spacing of zero offers simultaneous arrivals. The configured burst must finish before the next burst start. The aperiodic workload can be changed independently in `tasks.c` and is calibrated again at boot.

### Arrival generation and the shared timer

`aperiodic_arrival_init()` validates a model and seed. `aperiodic_arrival_next()` emits offsets starting at zero. Deterministic offsets advance by the configured interval. Burst offsets advance by intra-burst spacing and then by the remaining time to the next burst start. Poisson gaps use `-mean × log(U)` with explicitly seeded xorshift32, `U = (draw + 0.5) / 2^32`, and default seed `0x13579BDF`. Gaps round to the nearest 1 µs tick with a minimum of 1 µs. This quantization affects the distribution near the minimum; attainable on-target spacing depends on ISR latency. The first Poisson job is at the common epoch and the random gaps start with its successor.

`aperiodic_trace_prepare()` builds the full trace before enabling CC1. Equal configurations and seeds give the same offsets independent of scheduling and queue outcomes. The startup lead and final offset must fit within the signed half-range of TIM2, about 35.8 minutes. `aperiodic_trace_service()` offers due entries in plan order. The dispatcher chooses a single next CC1 compare from periodic releases, outstanding deadlines, and arrival events. The periodic source runs first in a shared interrupt and FreeRTOS receives one ISR-exit yield decision after both sources. The original scheduled timestamps follow their absolute grids through wrap and compare lateness.

Replay offers at most eight aperiodic jobs per IRQ. If more are already due, another compare is eligible 25 µs after the current IRQ timestamp and the deferral counter increases. Each offered record retains the original scheduled timestamp and its measured actual arrival. A late compare therefore shows up as jitter instead of advancing the planned sequence. Trace exhaustion is a normal stop. Explicit dispatcher stop disables CC1 without resetting TIM2, and the trace retains the count of any unoffered entries.

CH2 pulses for each arrival batch, including arrivals rejected by the FIFO. In a mixed IRQ the existing periodic CH2 bracket runs first and the aperiodic bracket follows. Scope resolution can merge adjacent pulses, so distinguish them with the RMS binary frames and the aperiodic CSV. CH7 and CH4 remain low in this experiment.

### FIFO and telemetry

The FIFO uses 1,792 bytes for 64 job records and 40 bytes for its accounting and indices. `aperiodic_queue_init()` and `aperiodic_queue_reset()` initialize the state, with reset reserved for a stopped experiment. `aperiodic_queue_enqueue_from_isr()` admits a new item or counts an overflow and returns the resulting occupancy. Task code uses `aperiodic_queue_dequeue()`, `aperiodic_queue_complete()`, `aperiodic_queue_peek()`, `aperiodic_queue_stats()`, `aperiodic_queue_empty()`, and `aperiodic_queue_full()`. The stats snapshot includes current occupancy, peak occupancy, and the rejected count. One TIM2 ISR produces entries and FreeRTOS task critical sections mask that IRQ during consumer operations. The queue supports tracking one executing job for a future service policy.

The invariants are `offered = admitted + rejected` and `admitted = pending + executing + completed + test_removed`. In `saturation`, set `REALTIME_ARRIVAL_TRACE_JOBS=100` for 64 admissions and 36 rejections. The trace stores every offer independently of FIFO occupancy. It uses five bytes per arrival. The ISR replaces each consumed planned offset with the full 32-bit actual timestamp and stores occupancy plus the rejection flag in a separate byte. The reporter reconstructs the planned offsets from the original configuration and seed after capture.

Capture USART2 at 115200 baud, 8N1, from reset. `Aperiodic telemetry v1` introduces the configuration, counters, and CSV rows. Model 0 is deterministic, 1 is Poisson, and 2 is burst. Status 1 means admitted and 2 means rejected. Each row includes the job ID, scheduled and actual arrival, jitter, and occupancy after the offer. A final line reports unsent records, DMA errors, trace-storage drops, and transmitted row bytes separately from queue overflow. If the UART fails before the footer, sequence gaps and the live `arrival_records_unsent` counter help identify the missing data. In `mixed`, split the raw stream at `\r\nAperiodic telemetry v1` and decode the preceding RMS portion with `tools/decode_rms.py`.

The link carries up to 11,520 bytes/s in 8N1. The table uses an upper bound of 50 bytes per arrival CSV row and 7,186 bytes/s for baseline RMS binary telemetry. Phase 5 sends the aperiodic rows after capture to avoid live bandwidth limits and UART activity during the arrival-only timing test. RMS telemetry continues live in `mixed`.

| Mean interval (µs) | Offered load at 2 ms | Arrival CSV upper bound (B/s) | With RMS (B/s) |
| ---: | ---: | ---: | ---: |
| 40,000 | 5% | 1,250 | 8,436 |
| 20,000 | 10% | 2,500 | 9,686 |
| 10,000 | 20% | 5,000 | 12,186 |
| 5,000 | 40% | 10,000 | 17,186 |
| 4,000 | 50% | 12,500 | 19,686 |
| 2,500 | 80% | 20,000 | 27,186 |

### Verification

```sh
cc -std=c11 -Wall -Wextra -Werror -DREALTIME_RMS_EXPERIMENT \
  -Itests/phase4_host -IApplication -ICore/Inc \
  tests/phase5_host/test_phase5.c Application/aperiodic_arrival.c \
  Application/aperiodic_queue.c Application/periodic_release.c \
  Application/tim2_dispatch.c -lm -o /tmp/test_phase5
/tmp/test_phase5
```

The compact-trace Phase 5 default uses 41,556 bytes of flash and 49,400 bytes of RAM in Debug, and 27,384 bytes of flash and 49,392 bytes of RAM in Release. The 10,000-job Poisson Release variant uses 94,392 bytes of RAM. The host Poisson test used 100,000 gaps at a configured mean of 10,000 µs. It measured a 10,033.077 µs mean, a coefficient of variation of 1.00260, and a fraction of 0.05059 above 30,000 µs.

After flash approval, capture the default deterministic run with GDB detached and check the planned 10,000 µs grid, actual jitter, CH2 pulses, FIFO accounting, and CC1 shutdown. Repeat with `saturation` and check that the first 64 items remain pending while subsequent offers are rejected. Run the Poisson profile twice with the same seed and compare relative offsets. Check the burst spacing and burst start period on CH2. Use `mixed` to check the periodic release grid, deadlines, telemetry counters, and the simultaneous arrivals at the common epoch. Measure reporter stack margin and inspect the hardware status independently of the timing captures.

## Phase 6 background scheduling

`background` is the Phase 6 experiment. The earlier `wiring`, `workload`, `preemption`, `rms`, and `aperiodic_arrival` modes remain available. The RMS task set retains 35% nominal utilization, and deterministic 2 ms jobs offered every 10 ms add 20% for a nominal combined load of 55%.

| Module | Responsibility |
| --- | --- |
| `Application/scheduler_background.c` and `.h` | Static worker, FIFO admission, task notification, cutoff snapshot, and completion accounting |
| `Application/background_experiment.c` and `.h` | Shared TIM2 source registration, finite capture bounds, drain, and reporting |
| `tools/decode_background.py` | Decode a raw USART2 capture into periodic jobs, aperiodic jobs, offers, and run status |
| `tests/phase6_host/` | Simulated FreeRTOS worker and shared timer tests, plus a telemetry decoder fixture |

The scheduler API provides `scheduler_background_init()` for startup calibration and worker creation, `scheduler_background_offer_from_isr()` for admission and notification, `scheduler_background_snapshot_from_isr()` for the cutoff snapshot, `scheduler_background_stats()` for occupancy and totals, and `scheduler_background_iterations()` for the calibrated count. RMS priorities are 10, 9, and 8. The static background worker runs at 2, the reporter at 1, and idle at 0.

TIM2 notifies the worker on an empty-to-nonempty admission. The worker checks the FIFO under a critical section and blocks on a native task notification when no job is available. A notification arriving after the empty check remains pending for the wait. The worker calls the calibrated fixed-count workload once for each admitted job and lets FreeRTOS preserve its state through preemption. The queue holds 64 pending jobs in addition to the executing job and rejects new offers when full. It tracks offered, admitted, rejected, pending, executing, and completed jobs separately.

### Build and measurement window

```powershell
cmake --preset Release -DREALTIME_EXPERIMENT=background -DREALTIME_ARRIVAL_MODEL=deterministic -DREALTIME_BACKGROUND_DURATION_US=1000000
cmake --build --preset Release
```

Select `poisson` or `burst` to change arrival models. Set the offered interval, burst parameters, or seed in `experiment_config.h`. The default 1,000,000 µs window starts at a common TIM2 epoch. The dispatcher services the cutoff before periodic and aperiodic sources, then chooses one CC1 compare and requests one FreeRTOS yield at ISR exit. CH2 pulses for the periodic and aperiodic release brackets and telemetry distinguishes them. CH1, CH3, and CH5 retain RMS execution traces. CH7 follows the aperiodic scheduled-in segments. CH8 still marks periodic deadline misses. CH4 and CH6 stay low.

The window is `[epoch, cutoff)`. Both sources check cutoff using their actual release timestamp. At cutoff the ISR records the executing ID and its scheduled-in cycles so far, the pending FIFO IDs, and the queue counters. An IRQ serviced late can leave earlier planned slots unoffered. The report counts those slots separately from queue overflow. Accepted jobs and periodic deadline monitoring drain to completion. The experiment reports zero intentional cancellations. The decoder uses the scheduled cutoff to label completion times and the ISR snapshot to split aperiodic cycles between the window and drain. Both the requested and observed cutoff timestamps are reported because IRQ service and DWT sampling incur latency.

### Ideal first 100 ms

All intervals below are relative to the common epoch in ms. Gaps between the listed executions are idle. Task 1, Task 2, Task 3, and the aperiodic worker use CH1, CH3, CH5, and CH7 respectively.

| Aperiodic job | Arrival | Periodic execution associated with release | Aperiodic execution | Initial wait | Total non-executing | Response |
| --- | ---: | --- | --- | ---: | ---: | ---: |
| 1 | 0 | T1 0–1, T2 1–4, T3 4–9 | 9–10, 11–12 | 9 | 10 | 12 |
| 2 | 10 | T1 10–11 | 12–14 | 2 | 2 | 4 |
| 3 | 20 | T1 20–21, T2 21–24 | 24–26 | 4 | 4 | 6 |
| 4 | 30 | T1 30–31 | 31–33 | 1 | 1 | 3 |
| 5 | 40 | T1 40–41, T2 41–44 | 44–46 | 4 | 4 | 6 |
| 6 | 50 | T1 50–51, T3 51–56 | 56–58 | 6 | 6 | 8 |
| 7 | 60 | T1 60–61, T2 61–64 | 64–66 | 4 | 4 | 6 |
| 8 | 70 | T1 70–71 | 71–73 | 1 | 1 | 3 |
| 9 | 80 | T1 80–81, T2 81–84 | 84–86 | 4 | 4 | 6 |
| 10 | 90 | T1 90–91 | 91–93 | 1 | 1 | 3 |

At 100 ms all periodic tasks release again with a new aperiodic job. The ideal first aperiodic job records two dispatches and one preemption. The others record one dispatch and zero preemptions. The nominal model leaves 45 ms of idle time per hyperperiod and excludes implementation overhead.

### Capture memory and telemetry

The capture holds 768 job-event records at 48 bytes each (36,864 bytes). The arrival trace reserves 5,000 bytes for up to 1,000 offers. The FIFO and its counters occupy 2,088 bytes in this mode. The aperiodic worker uses a static 768-byte stack. The CubeMX reporter stack is 1,024 bytes. Linker totals are 54,188 B flash and 91,256 B RAM for Debug and 36,664 B flash and 91,248 B RAM for Release. These RAM totals include the configured FreeRTOS heap and linker reservations.

Before enabling CC1, startup checks that the entire arrival plan fits and that one completion per offer plus up to two records per planned periodic release fit the job-event store. A periodic job can produce both a deadline snapshot and a completion. The default 1 s run reserves for at most 440 records and normally produces 270. A 1 s deterministic run at 2,500 µs spacing reserves up to 740. Shorten the window or review the static capacities if the preflight rejects a run. There is no need for the reporter to run during measurement or drain, so starvation at sustained overload cannot fill a correctly sized store. This assumes admitted iterations finish and interrupts continue to run.

At 42 wire bytes per job frame, the nominal baseline job stream would require 11,340 B/s. Aperiodic arrival CSV can add up to 5,000 B/s at the default rate. At 400 offers/s the combined job frame estimate is up to 23,940 B/s, plus up to 20,000 B/s for arrival CSV, assuming each offer has a completion. The 115200-baud 8N1 link carries up to 11,520 B/s. The priority-1 task reports after capture and drain using the shared USART2 DMA transport. Footer counters distinguish dropped metric records, incomplete DMA batches, rows still unsent, unoffered releases, and FIFO rejection. Periodic packet formats remain compatible with the RMS decoder. The aperiodic completion frame uses type `0x13` and carries queue occupancy in the field position used for periodic deadlines.

```powershell
py -3 tools/decode_background.py capture.bin results/phase6/baseline
```

Use COM_PORT at 115200 baud, 8N1, and preserve raw bytes from boot. The decoder emits initial wait, response from both arrival references, scheduled-in cycles and nominal time, and total non-executing time. Initial wait ends at first dispatch. Total non-executing time subtracts scheduled-in time from the arrival-to-completion interval and includes time spent preempted. The DWT segment includes interrupt and scheduler overhead. TIM2 rounding and DWT sampling can affect the residual at microsecond scale.

### Validation and hardware procedure

The host harness links the production scheduler, trace hooks, queue, metrics, release engine, and TIM2 dispatcher. It simulates the empty-check wakeup race, FIFO admission and execution order, queue overflow, preemption and resumed workload state, DWT and TIM2 wrap, shared release and arrival events, cutoff with unfinished jobs, and full metric capture storage. A separate decoder test checks wraparound, drain classification, and CRC loss reporting.

```sh
cc -std=c11 -Wall -Wextra -Werror -DREALTIME_BACKGROUND_EXPERIMENT \
  -Itests/phase4_host -IApplication -ICore/Inc \
  tests/phase6_host/test_background.c Application/scheduler_background.c \
  Application/scheduler_trace.c Application/metrics.c Application/aperiodic_queue.c \
  Application/aperiodic_arrival.c Application/periodic_release.c \
  Application/tim2_dispatch.c -lm -o /tmp/test_background
/tmp/test_background
python3 tests/phase6_host/test_decode_background.py
```

After flash approval, independently verify the Release payload over SWD and capture USART2 and CH1–CH8 with GDB detached. Compare the first 100 ms with the predicted waveform, verify the deadline and accounting counters, and check the boundary split and memory margins. Use a separate debugger run to inspect the background loop limit, index, and accumulator across a real preemption. Use a higher arrival load or a cutoff inside an active job to verify drain behavior on target.

## Phase 7A Sporadic Server policy

Phase 7A adds a host-tested policy in `Application/scheduler_sporadic.*` and `Application/sporadic_replenishment.*`. The policy remains independent of FreeRTOS and the board. The Phase 7B adapter uses it in the `sporadic` firmware mode.

The fixed-priority server starts with a configurable 2 ms budget and a 10 ms period. Each dispatch charges actual execution and creates a replenishment from that dispatch's activation. The bounded queue delays credit at saturation. The server uses the existing FIFO and 2 ms aperiodic job definition. The priority order is Task 1 at 11, server at 10, Task 2 at 9, Task 3 at 8, and reporter at 1.

The nominal model reserves 55% of the processor. Task 1, the server reservation, Task 2, and Task 3 have response bounds of 1, 3, 6, and 14 ms respectively. In the ideal synchronous 100 ms trace, each of the ten deterministic aperiodic jobs has a 3 ms response. The model excludes implementation overhead. The [Phase 7A design](tests/phase7_host/DESIGN.md) gives the published replenishment rules, state diagram, public API, and Phase 7B enforcement plan.

Run the standalone suite with a native GNU or Clang toolchain. It checks grants, wraparound, same-time events, queue saturation, activation interference, the ideal schedule, and two seeded runs against an independent per-unit model.

```sh
cmake -S tests/phase7_host -B build/Phase7-host -G Ninja
cmake --build build/Phase7-host
ctest --test-dir build/Phase7-host --output-on-failure
```

## Phase 7B Sporadic Server firmware

The default build is `sporadic`, profile A. The selected profile changes the server budget only. Profile A reserves 2,000 µs per 10 ms, and profile B reserves 2,500 µs per 10 ms. Deterministic 2 ms aperiodic jobs arrive every 10 ms in both profiles. The Phase 6 experiment remains selectable as `background`.

```powershell
cmake --preset Release "-DREALTIME_EXPERIMENT=sporadic" "-DREALTIME_SPORADIC_PROFILE=A"
cmake --build --preset Release
cmake --preset Release -B build/Phase7-Release-B "-DREALTIME_EXPERIMENT=sporadic" "-DREALTIME_SPORADIC_PROFILE=B"
cmake --build build/Phase7-Release-B
```

The worker uses a statically allocated task, resumable 256-iteration workload chunks and DWT-based grants. TIM2 CC1 handles scheduled releases, deadlines, arrivals, cutoff, refills and early budget stops. The worker parks at a checkpoint when it reaches the guard and waits for usable credit. CH4 shows server selection and CH7 shows individual computational chunks. The two signals intentionally overlap. The guard is provisional pending on-target timing verification.

Capture USART2 at 115200, 8N1 from reset through the `Sporadic audit v1` footer. The existing job telemetry is followed by a sequenced audit with grant, refill, cutoff and stop events. After capture, run `py -3 tools/validate_sporadic.py capture.bin results/phase7/<run>`. For a matched computation in the background experiment select `-DREALTIME_EXPERIMENT=background -DREALTIME_BACKGROUND_CHUNKED=ON` in a separate build directory. See the [Phase 7B integration report](tests/phase7_host/INTEGRATION.md) for the accounting boundaries, guard derivation, capture fields, limitations and hardware procedure.

Phase 7C.1 supersedes the v1 audit described above. Use the `Sporadic audit v2` footer with the same validator command. The worker retains partial credit until it reaches the configurable usable-grant threshold. See the [audit correction and smoke-test procedure](tests/phase7_host/AUDIT_V2.md).

## Phase 8A experiment framework

Use the build-only and dry-run commands to review the experiment matrix without interacting with the board.

```powershell
py -3 -B tools/phase8.py dry-run --output results/phase8-plan
py -3 -B tools/phase8.py build --output build/phase8-pilots --id A-10000-bg --id A-10000-ssa --id D-4000
```

A Phase 8 build uses the generated `REALTIME_PHASE8_CONFIG` header with a centralized task table, common comparison windows and bounded drain. The host runner also supports explicitly authorized programming, independent flash readback, detached capture, resumption and aggregation. See the [matrix and pilot plan](tests/phase8_host/EXPERIMENTS.md).

## Phase 8B hardware pilots

The pilot runner under `results/phase8/pilot/` selects the approved P1–P8 cases, reuses independently verified Release images, and retains a separate capture directory for every attempt. Review `pilot-matrix.csv` and the P1 baseline gate before authorizing subsequent groups. Each run is reset over ST-LINK with UART open and GDB detached. The runner validates the configured arrival trace, terminal audit and resource health. See the [pilot findings](results/phase8/pilot/findings.md) for the results, capacity and 250 ms prefix limitations.

## Phase 8C full hardware evaluation

The Release campaign completed 550 captures across 55 configurations on the NUCLEO-F446RE. Independent SWD readback matched for every capture. Verification classified 430 captures as `complete_valid` and 120 as `complete_overload`, with zero failed, interrupted, or unattempted runs. All 390 Sporadic Server captures passed the independent budget audit. The ten Poisson seeds were paired across policies.

The [final findings](results/phase8/final/findings.md) and [methodology](results/phase8/final/methodology.md) describe the frozen source, retained telemetry, measurement windows, separate 250 ms prefix and drain results, resource margins, and limits of the execution counters. The [pilot findings](results/phase8/pilot/findings.md) remain separate.

## Project layout

| Path | Contents |
| --- | --- |
| `Realtime_Project.ioc` | CubeMX pin, clock, timer, and middleware settings |
| `Core/Inc/`, `Core/Src/` | Peripheral setup, RTOS integration, and the GPIO trace, TIM2, DWT and integer workload primitives |
| `Application/` | Task definitions, worker registration, context-switch instrumentation, metrics, calibration, and experiment selection |
| `Drivers/`, `Middlewares/` | STM32 HAL, CMSIS, and FreeRTOS sources |
| `cmake/`, `CMakePresets.json` | CubeMX source lists, toolchains, and GCC Debug and Release presets |
| `startup_stm32f446xx.s`, `STM32F446XX_FLASH.ld` | Exception vectors, reset startup, and flash/SRAM layout |
| `.vscode/` | Workspace settings, tasks, and ST-LINK debug profiles |
| `build/Debug/`, `build/Release/` | Generated firmware, map, and compilation database |
