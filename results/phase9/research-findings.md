# Phase 9A research findings

All 22,551 frozen files matched the SHA-256 manifest. Reconstruction found 550 final runs across 55 configurations, including 430 valid runs and 120 verified overload runs. The 390 server event streams replayed successfully. The recorded cutoff and common-prefix counts agreed with the independent job and arrival reconstruction. The 60 pilot runs remain outside the analysis.

## RQ1 · Offered load, responsiveness and admission

**Design and expectation.** Family A varies the nominal aperiodic load from 5% to 80% at 35% periodic utilization. The ideal service ceilings are 325 nominal jobs/s for background, 100 for Server A and 125 for Server B. Once demand exceeds effective service, backlog grows and eventually fills the bounded FIFO.

**Results.** At 50% nominal offered load over matched 500 ms windows, the three policies completed 250, 80 and 100 jobs/s respectively. Their completion ratios were 100%, 32% and 40%, with rejection rates of 0%, 16.8% and 8.8%. Both servers had 51.2% of offers admitted and unfinished at cutoff. In the matched 250 ms windows at 80% load, background completed 79% and rejected 0%. Servers A and B completed 20% and 25%, and rejected 16% and 11%. In the latter case, Server A's completed-job mean response went from 104.146 ms among in-window completions to 424.475 ms when its 64 additional drain completions per run were included.

**Interpretation and limit.** The drain shift shows substantial completion-selection bias. Peak throughput is a finite-window observation from empty queues. Counts just below an ideal rate can also reflect period alignment or completed-job granularity. Figures 1–3 compare the common prefix, and the tables retain the full-window and drain responses separately.

## RQ2 · Periodic utilization and aperiodic service

**Design and expectation.** Family B varies periodic utilization from 35% to 105% with nominal aperiodic offered load fixed at 20%. A larger periodic cost leaves less residual service for background. The higher-priority reservation can preserve aperiodic responsiveness while adding interference to lower-priority periodic tasks.

**Results.** At 70% periodic load, background and Server B both completed 100% in the 1 s window. Their run-mean responses averaged 17.757 and 5.529 ms. At 85%, background completed 72% at a mean 174.114 ms with zero periodic misses. Server B completed 100% at 6.529 ms and averaged 10 periodic misses and 10 release drops. Server A completed 78% and also averaged 10 misses and 10 drops. At 105%, the mean miss counts were 10, 32 and 35 for background, A and B, with separate release-drop counts equal to those values.

**Interpretation and limit.** Server B protected aperiodic responsiveness at high periodic load, while the overloaded periodic systems dropped releases. Its service under those conditions cannot be used as evidence of deadline-preserving capacity. Figures 4–5 and the task tables provide companion outcomes.

## RQ3 · Arrival burstiness and matched Poisson traffic

**Design and expectation.** Family C compares deterministic, Poisson and burst arrivals at 20% nominal offered load. Concentrated arrivals can queue while periodic jobs run or credit replenishes. Poisson seeds are paired across policies. The common prefix makes comparisons across arrival models despite 500 ms Poisson windows and 1 s deterministic and burst windows.

**Results.** Over the common 250 ms prefix, background mean response increased from 5.842 ms under deterministic arrivals to 10.772 ms for bursts. Server B increased from 3.517 to 17.207 ms. Completion ratios fell from 100% to 92.86% for background and from 100% to 89.29% for B. With the same ten Poisson seed traces over 500 ms, A minus background was **+60.054 ms** in mean response (95% paired t interval 37.622 to 82.487 ms) and **−21.579 percentage points** in completion (−29.462 to −13.696). B minus background was **+28.300 ms** (10.637 to 45.964) and **−10.114 points** (−15.367 to −4.860). B minus A was **−31.754 ms** (−41.173 to −22.335) and **+11.465 points** (7.791 to 15.140).

**Interpretation and limit.** A fixed reservation can limit burst recovery even when deterministic arrivals fit well. Prefix burst counts reflect burst placement and the cutoff phase. The Poisson response differences use each policy's completed subset, so pairing the input trace does not remove completion selection. The intervals are exploratory and conditional on ten seeds and this workload.

## RQ4 · Reservation size and effective service

**Design and expectation.** Family D varies Q from 1 to 4 ms once per 10 ms at 35% periodic and 20% offered aperiodic utilization. A larger budget can leave more eligible credit and let a 2 ms job complete in fewer grants.

**Results.** At 10%, 20%, 22.5% and 25% reservations the 1 s completion ratios were 33%, 78%, 90% and 100%, respectively. Mean in-window response times were 342.818, 113.840, 55.954 and 4.516 ms. At 20%, the 22 unfinished jobs per run all completed in drain. At 10%, drain finished 33 more jobs per run and left 31 unfinished. At 30% and 40%, all offers completed in-window and mean response was 3.260 and 3.220 ms.

**Interpretation and limit.** A reservation numerically equal to the offered load fell short of one completed 2 ms job per 10 ms in this implementation. The 25% point is the first tested reservation that completed every offered job before cutoff. It is an empirical crossing for this workload and initial credit state. Figure 8 and the separate drain rows show the effect.

## RQ5 · Ideal schedulability and observed deadlines

**Design and expectation.** Independent fixed-priority analysis covers all 55 configurations, with the server modeled at its actual priority. It should identify the nominally infeasible configurations under the stated assumptions. Measured response also includes execution and scheduling effects excluded by the model.

**Results.** All 500 ideally schedulable runs met their recorded periodic deadlines and dropped zero periodic releases. The remaining 50 runs recorded all 970 unique periodic misses and 970 separately recorded release drops. For example, at 70% periodic load in background, Task 3's ideal response is 20.000 ms. The maximum observed scheduled-release response was 28.143 ms against a 50 ms deadline. The largest observed response/deadline ratio in the schedulable class was 78.056%, for Task 3 under Server B at that same load.

**Interpretation and limit.** The ideal recurrence at the background point converges to exactly 20 ms. Demand that extends the busy interval across that boundary can admit releases of Task 1 and Task 2, adding a nominal 8 ms in the illustrative perturbed calculation. This sensitivity is consistent with the large response gap. The capture does not isolate the contribution of each overhead or jitter source. Agreement on deadline outcomes in these runs does not validate the nominal response numbers as implementation bounds. Figure 11 displays observed maxima for the ideally schedulable configurations.

## RQ6 · Implementation cost and resource margin

**Design and expectation.** Family D provides controlled variation in reservation for the grant accounting comparison. Pooled maxima over the full matrix and drain describe peak observed storage use. Smaller eligible credit fragments can require a job to resume across more grants.

**Results.** At 22.5% reservation the server averaged 4.46 grants per final completion and 328 budget suspensions per capture. At 25%, the figures were 1.00 and zero. At 22.5% and 25%, charge outside sampled chunks was 10.57% and 7.13% of charged cycles. Scheduled-in time outside charging was 4.57% and 1.24% of scheduled-in cycles. Across all audited runs, the largest recorded alarm-to-stop interval was 4,860 DWT cycles (27.0 µs nominal), maximum sampled chunk was 2,842 cycles, and maximum TIM2 alarm lateness was 29 µs. No replenishment merges were recorded. Peaks were 167/1,000 arrival records, 270/448 job records, 1,526/3,072 audit events, 5/16 replenishment entries and 64/64 FIFO entries. Minimum free heap was 31,616 bytes and minimum observed task stack margin was 108 words.

**Interpretation and limit.** The guard can end a grant before another chunk can run safely. The minimum grant can defer service even with credit remaining. These effects explain why accounting headroom and nominal Q/T do not translate directly to available computation. The arithmetic gaps compare overlapping telemetry scopes and do not isolate instrumentation, kernel or interrupt costs. The largest observed delay is an empirical maximum. Figures 9–10 and the grant table preserve the underlying counters.
