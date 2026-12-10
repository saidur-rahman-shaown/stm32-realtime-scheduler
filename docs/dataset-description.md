# Dataset description

The final archive expands under results/phase8/final/. The 60 pilot captures expand under results/phase8/pilot/. An optional separate archive includes earlier experiments and their verification evidence. Each archive preserves relative paths. The final execution plan identifies family A (aperiodic load), B (periodic utilization), C (arrival model), and D (server reservation). Each final configuration has ten resets. The C Poisson runs use ten paired seeds and matching scheduled trace hashes.

Each final attempt contains the raw USART2 byte stream, decoded arrivals and job CSVs, calibration, status, manifest, and independent SWD readback evidence. The UART stream combines boot text, CRC-protected job records, and text trailers. The server stream adds timestamp/payload audit pairs, terminal state and replenishment cohorts. The validator replays grant eligibility, charges, unit separation, replenishment, queue merges, and budget conservation. Raw telemetry and trial records are retained through the end of drain. Relevant schema definitions live in [decode_background.py](../tools/decode_background.py), [decode_rms.py](../tools/decode_rms.py) and [sporadic_audit_v2.py](../tools/sporadic_audit_v2.py).

- Arrival rows identify the job, scheduled and actual arrival timestamps, FIFO occupancy, and admission status.
- Periodic records identify task and job, release and deadline timestamps, first dispatch and completion, missed deadlines and measured scheduled-in cycles. Release drops are separate firmware counters.
- Aperiodic records identify completed jobs and contain dispatch, completion, response and scheduled-in accounting. Rejected and unfinished jobs carry no invented response times.
- A complete overload capture can contain FIFO rejections, unfinished work or periodic deadline failures with valid telemetry and accounting. Overload does not indicate capture loss.

The measurement window begins at epoch and excludes the cutoff. The common 250 ms prefix supports comparisons over equal horizons. Drain admits no new jobs and reports separate completions and remaining work. The offered count equals rejected plus admitted. At cutoff, admitted work is completed, pending or executing. Across capture, completion, cancellation and unfinished work reconcile to admission. A periodic deadline miss identifies an accepted job once. A release drop identifies a slot for which the periodic engine did not admit a new job.

The public archives preserve all final and pilot capture records. Their text logs redact original workstation paths, probe identifiers and port names. Build intermediates and machine-bound restoration helpers are excluded. The lists in manifests/ identify all redactions and exclusions. The original final checksum list remains available for provenance; the public data has its own checksum manifests. Compare the inputs and regenerate figures using the [reproduction guide](reproduction-guide.md).

| Report result | Reproduced table or filter |
| --- | --- |
| Offered-load throughput, completion, rejection and drain | Phase 9 configurations, family A, especially A-4000 and A-2500 |
| Periodic pressure and model agreement | Configurations family B, periodic-response, theory, and verification JSON |
| Burst and Poisson | Configurations family C, common prefix, and Poisson contrasts, full window |
| Reservation and enforcement cost | Configurations family D and server-grants |
| Resource maxima | Runs and server-grants |

Incomplete jobs condition the latency sample. Timer frequencies are nominal. Exact pure computational utilization and formal timing bounds cannot be determined from the telemetry. The representative waveform is illustrative because its analyzer source was unavailable.
