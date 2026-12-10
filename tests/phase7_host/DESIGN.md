# Phase 7A Sporadic Server design

The policy implements the ideal fixed-priority Sporadic Server construction in Section 2, Observations 1 and 2, of Stanovich, Baker, Wang and González Harbour, *Defects of the POSIX Sporadic Server and How to Correct Them* (RTAS 2010). This construction models a capacity of `Q` as `Q` unit-capacity sporadic tasks of period `T`, all at the server priority. Here the units actually used during one dispatch form a cohort. [Published paper](https://www.cs.fsu.edu/~awang/papers/rtas2010.pdf)

## Rules and interference

1. Initialize all `Q` units as eligible. Work becoming pending makes the server ready if credit exists. Actual dispatch at `s` fixes a grant `g` equal to the eligible credit at that instant.
2. Close the dispatch at `e` when it is preempted, suspends, reaches its grant, or explicitly checkpoints. Close before switching to any other task. The caller reports charged execution `x`, with `0 <= x <= min(g, e - s)`. The used cohort activated at `s` and executed within that dispatch's busy interval. Unused credit keeps its eligibility. Closing with `x = 0` creates no replenishment.
3. Return `x` units at `r = (e - x) + T`. For a fully charged segment, this is `s + T`. If wall time exceeds charged execution, `e - x >= s` and the next eligibility is deferred by the difference. This includes accounting gaps without crediting an earlier refill. A later dispatch, including a resume, activates its own cohort. Credit maturing during a dispatch can fund a subsequent grant.
4. Apply every replenishment due by an event timestamp before the next dispatch. Combine equal due times. If the fixed queue is full, combine the incoming cohort with the latest pending cohort and use the later due time. Every unit survives with its original eligibility time or a later one. Frequent splits can add latency and reduce short-term service under queue pressure.

Each charged unit can be assigned to one eligible conceptual token at dispatch. Its next activation is at least `T` after that dispatch. Equal-time aggregation preserves this separation, and delaying credit preserves it as well. The Section 2 periodic-task analogy therefore gives lower-priority tasks the usual critical-instant interference term `ceil(R/T) * Q`. The conservation invariant is `available + sum(pending) = Q` at every API boundary. During a dispatch, `available` includes its unsettled grant. The grant fixes the maximum execution that can be committed for that dispatch. Dispatched work may span multiple grants, while application job state remains with the caller. The interference argument is about sporadic activations under strict fixed-priority dispatch and enforced grants. A sliding window of execution can contain carry-in.

Event timestamps and charged execution use the same integer unit. The caller supplies monotonically ordered modulo-`2^32` timestamps less than `2^31` units apart and services a running dispatch within that horizon. Process due events before testing eligibility. With DWT cycles and a nominal 180 cycles/µs, the initial 2,000 µs credit and 10,000 µs period become 360,000 and 1,800,000 cycles. The cycle clock must be extended or sampled often enough across any low-power state, idle interval or counter wrap where ordering could otherwise become ambiguous.

## States and API

```mermaid
stateDiagram-v2
    [*] --> NoWork
    NoWork --> Ready: arrival with credit
    NoWork --> Waiting: arrival without credit
    Ready --> Running: dispatch and issue grant
    Running --> Preempted: higher priority work, credit remains
    Preempted --> Running: resume under a new grant
    Running --> Ready: checkpoint or grant used, credit available
    Running --> NoWork: suspend with no runnable job
    Running --> Exhausted: grant spent, no credit, work remains
    Exhausted --> Waiting: next event without available credit
    Exhausted --> Ready: credit becomes available
    Waiting --> Ready: credit becomes available
    Ready --> NoWork: work withdrawn
    Preempted --> NoWork: work withdrawn
    Waiting --> NoWork: work withdrawn
    Exhausted --> NoWork: work withdrawn
```

| API | Contract |
| --- | --- |
| `sporadic_server_init()` | Validate `0 < Q <= T < 2^31` and the logical queue capacity `1..16`, then initialize full credit with no runnable work. |
| `sporadic_server_set_work()` | Record ingress or idleness when off CPU. A running caller uses `stop()` for completion or suspension. A running worker's external FIFO may accept arrivals without calling this function. |
| `sporadic_server_advance()` | Apply due credit and update eligibility. A running grant stays fixed. |
| `sporadic_server_can_dispatch()` | Query eligibility at the most recently processed event. |
| `sporadic_server_dispatch()` | Apply due credit and start a dispatch with the current grant. |
| `sporadic_server_stop()` | Commit execution on preemption, suspension, a limit, or a checkpoint. Work is retained except on suspension. Arguments exceeding the grant or the elapsed span are rejected without mutation. |
| `sporadic_server_next_replenishment()` | Return whether credit is pending and write the earliest timestamp when present. |
| `sporadic_units_from_us()` | Convert with an integer unit-per-µs factor and detect overflow. |

`SporadicServer` includes the static replenishment queue. On the Cortex-M4 build it is 184 bytes, including the 140-byte queue and its 16 eight-byte records. A smaller logical capacity still reserves the same storage. The policy allocates no heap. Queue processing and insertion are each bounded by the configured capacity. State includes pending spent credit (`replenishments.pending_budget`), cumulative settled execution, and 32-bit diagnostic exhaustion and delayed-merge counts. `BUDGET_EXHAUSTED` records the exhaustion edge for runnable work. Advancing time without fresh credit moves it to `WAITING_REPLENISHMENT`. The counter also records exhaustion when a job completes exactly as its credit is spent.

## Nominal fixed-priority analysis

Use independent preemptible jobs on one processor with no blocking, release jitter, IRQ, instrumentation or dispatch overhead. Periodic deadlines equal periods. Assume full initial credit, ideal grant enforcement, no queue-induced delays in the example, synchronous initial releases, and deterministic FIFO aperiodic arrivals every 10 ms. Task 1 wins the equal-period tie. Apply `R_i = C_i + Σ ceil(R_i / T_h) C_h` over higher ranks, treating the server as a periodic reservation for interference. The 3 ms server result is for the reservation, while aperiodic job response also depends on backlog, available credit and replenishment delays.

| Priority | Entity | Budget / period (ms) | Reserved utilization | Nominal response bound (ms) |
| ---: | --- | ---: | ---: | ---: |
| 11 | Task 1 | 1 / 10 | 10% | 1 |
| 10 | Sporadic Server | 2 / 10 | 20% | 3 |
| 9 | Task 2 | 3 / 20 | 15% | 6 |
| 8 | Task 3 | 5 / 50 | 10% | 14 |

Total reserved utilization is 55%, below the four-entity Liu–Layland bound `4(2^(1/4) - 1) = 75.6828%`. Future reporter priority is 1. The initial aperiodic job budget comes from `TASK_APERIODIC`, and the reservation budget, period and capacity are independently configurable. In Phase 7B, the reservation can be included with the periodic tasks for `rms_assign_priorities()` using the configured lowest worker priority and existing reporter priority.

The first half-open 100 ms contains the following schedule. Each character is one millisecond, `S` is the server executing an aperiodic job and `.` is idle.

| Frame start (ms) | Execution at offsets 0 through 9 ms |
| ---: | --- |
| 0 | `1SS2223333` |
| 10 | `1SS3......` |
| 20 | `1SS222....` |
| 30 | `1SS.......` |
| 40 | `1SS222....` |
| 50 | `1SS33333..` |
| 60 | `1SS222....` |
| 70 | `1SS.......` |
| 80 | `1SS222....` |
| 90 | `1SS.......` |

Every aperiodic job waits 1 ms and finishes 3 ms after arrival. The ten responses are all 3 ms. Offered load here equals the reservation, so this ideal trace has zero service slack for extra aperiodic work or budget charged to overhead. Stable response at that load requires on-target verification and may require explicit workload or capacity headroom.

## Host verification

The boundary case starts with two units at time 8, spends them by time 10, and confirms the first new grant at time 18. The separate dispatch and replenishment cases exercise preemption gaps, suspension, delayed alarms, replenishment during a fixed grant, simultaneous eligibility, invalid transitions and timestamp wrap.

The randomized oracle allocates one 64-bit eligibility timestamp per budget unit. It compares exact eligibility at capacity 16. At capacity 2, actual credit must stay at or below the oracle's undelayed credit. Both runs check conservation, due order, and at most `Q` units of activation demand in every sliding `T`-unit window ending at a dispatch. A separate simulation uses the existing project task definitions and RMS analysis and checks each millisecond in the nominal timeline above.

| Queue capacity | Seed | Random events | Charged dispatches | Delayed merges |
| ---: | --- | ---: | ---: | ---: |
| 16 | `0x1ac7fc31` | 100,000 | 45,249 | 0 |
| 2 | `0x5eed9afe` | 100,000 | 29,343 | 14,625 |

## Phase 7B integration proposal

- Keep one server worker, the existing arrival generator, and the existing FIFO. An admitted job remains the active FIFO head until its complete fixed-iteration workload has executed. Preserve index and accumulator across both FreeRTOS preemption and budget parking. Benchmark and recalibrate any new resumable checkpoint mechanism against the existing workload.
- Use the worker's trace switch-in and switch-out boundaries to open and settle grants with DWT. Stop and account at explicit job checkpoint, suspension or completion boundaries as needed. Split true preemption at the switch so time running other tasks is excluded. Initially charge scheduled-in interrupt and scheduler overhead conservatively wherever ownership is ambiguous. Record computation, scheduled-in cycles, and separately measured IRQ/scheduler costs as distinct metrics. Subtract costs from budget charging only if ISR entry/exit nesting and ownership can be measured, and include such costs in the periodic response analysis.
- Use a monotonic cycle-domain wall timestamp along with DWT execution deltas. Validate DWT behavior through idle and wrap, or reconstruct the wall epoch from paired TIM2/DWT readings. Preserve sub-microsecond rounding conservatively. Convert replenishment timestamps to TIM2 CC1 alarms rounded up and budget alarms rounded early. Recheck the policy timestamp on service and invalidate budget alarms by dispatch generation when a task is switched out. The current dispatcher supports three sources, so add server alarms by combining related aperiodic sources or extending the bounded dispatcher in Phase 7B. Keep cutoff, arrival, periodic release, deadline and replenishment callbacks ordered and publish wakeups only after all due state changes are applied.
- Serialize ISR and task transitions at the existing TIM2/FreeRTOS-safe priority boundary. Keep switch hooks bounded and free of blocking APIs. The timer ISR records a generation-tagged stop request and uses ISR-safe handoff. The worker parks through a safe task-side checkpoint, with no normal work eligible past its enforced grant. Set the early-stop threshold to `grant - guard` for a grant large enough to issue. In cycles, include the worst-case CC1 quantization, IRQ and critical-section latency, checkpoint interval, and final parking cost in `guard`. Validate this bound and handling for grants too small for the minimum step or guard before enabling execution. Define an explicit fail-safe on measured overrun. The host API rejects a grant overrun and preserves state for diagnosing it.
- Drive CH4 high for budget-granted server dispatch and CH7 high when its aperiodic job runs. Clear each at the corresponding switch-out, parking or completion boundary. Reserve ISR and scheduler interference in the on-target analysis. Show on hardware that stale alarms, simultaneous releases, ISR nesting, and exhausted workers cannot delay or bypass budget enforcement, and that the saved loop state completes each job exactly once.
