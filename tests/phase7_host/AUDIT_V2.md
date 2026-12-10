# Phase 7C.1 audit correction

The retained Profile A prefix had 374 settlements over 361.731 ms, with 348 guard checkpoints, 26 completions and zero higher-priority preemptions. Of 358 refills, 254 arrived during an open grant. The former threshold accepted any credit above 34,816 cycles, only 2,048 above the guard. Forty-four grants were at or below 40,000 cycles. Small staggered refills crossed this threshold repeatedly. Preserving the cohorts was legitimate. Repeated brief dispatches and separate alarm, park and completion records inflated the event rate. The failed prefix averaged 4.107 records per grant and 59.077 per completed job, including outstanding work.

| Metric, cycles | Samples | Min | Mean | Max |
| --- | ---: | ---: | ---: | ---: |
| Requested eligible credit and granted budget | 374 | 35,475 | 64,923.44 | 360,000 |
| Grant span and charged execution | 374 | 3,924 | 32,085.37 | 331,214 |
| Unused credit | 374 | 26,861 | 32,838.07 | 297,161 |
| Refill size | 358 | 3,925 | 32,618.67 | 331,214 |
| Grant-start spacing | 373 | 7,646 | 174,526.81 | 1,803,995 |

The old trace has progress at parks and completions only. The per-grant progress distribution is unavailable for that trace. [Archived raw grant records](../../results/phase7/enforcement/default-a-smoke/retained-grants.csv)

The new threshold defaults to 65,536 cycles above the unchanged 32,768-cycle guard. Configure it with `REALTIME_SPORADIC_MIN_USEFUL_CYCLES`. Below 98,304 cycles the default adapter retains credit and waits. Small refills can accumulate without waking the worker. This can delay service without advancing any due dates or weakening unit-capacity separation.

The ordinary buffer changed from 1,536 × 16 bytes to 3,072 × 8 bytes, both 24,576 bytes. Records contain a modulo DWT timestamp and a packed opcode and payload. Grant records include credit and job identity. Settlement records include charge and number of workload chunks. Batched refills include actual time, count and credit from the policy transition. The validator reconstructs original due times and delayed merges independently, then compares pending cohorts with terminal snapshots. Alarm and park diagnostics remain counters and maxima. The DMA wire format uses two fixed-width hex words per record after drain.

An additional 552 bytes reserves the first failure, cutoff, drain timeout, final ledger and end marker. Fatal paths close scheduled-in accounting and clear CH4 and CH7. The failed active grant is frozen with its uncommitted charge and steps recorded. The actual unfinished count remains with the job. No additional credit is produced for an invalid grant. Overflow remains a failure even when its terminal report is complete.

At the observed old pathological rate, grants, settlements and individual refills alone would consume approximately 3,057 compact records per second. Capacity at that rate is about 1.00 seconds. The two-second window including maximum drain fits at 1,536 records/s. The higher grant threshold and batched refills reduce record pressure, with the actual capacity margin pending hardware measurement.

| SRAM allocation | Bytes |
| --- | ---: |
| Shared periodic and aperiodic job metrics | 21,504 |
| Audit and reserved snapshots | 24,576 + 552 |
| Arrival trace | 5,000 |
| FIFO with ledger | 2,088 |
| Server policy including 140-byte replenishment queue | 184 |
| Periodic worker stacks and server stack | 2,304 + 1,024 |
| Reporter stack | 1,024 within the FreeRTOS heap |
| FreeRTOS heap | 32,768 |

Debug uses 101,920 B and Release uses 101,904 B of SRAM. Arrival, audit and job metrics coexist through reporting. The stack allocations remain as before.

After approval, flash Release A, independently read back the image, and capture COM_PORT at 115200 8N1 with GDB detached through the one-second window and drain. Run `py -3 tools/validate_sporadic.py capture.bin output-directory`. Require `complete_valid`, intact cutoff and final snapshots, zero losses, and measurable audit headroom before comparisons. The validator separately reports a complete runtime failure, an incomplete or overflowed capture, and invalid budget behavior.
