# Technical report outline

1. **Problem and scope.** Compare aperiodic background and fixed-priority Sporadic Server alongside RMS periodic work on the STM32F446.
2. **Scheduling reference.** Present the task model, actual priorities, utilization, critical-instant recurrence, ideal residual and reservation capacities, and bounded queue.
3. **Implementation and measurement.** Explain calibration, priority separation, credit and replenishment, instrumentation, the audit, independent firmware identity, and metric observability.
4. **Experimental design.** Describe the four matrices, ten-reset repetitions, matched traces, seed pairs, windows, drain and the reporting rules for incomplete jobs.
5. **Results.** Use Figures 1–3 for offered-load outcomes, 4–5 for periodic pressure, 6–7 for arrival traffic, 8 for reservation, 9–10 for enforcement costs, and 11 for theory agreement. Place the schematic waveform near instrumentation.
6. **Discussion.** Interpret deadline agreement, response-time sensitivity near release boundaries, startup transients, completion selection and the reservation crossing.
7. **Limitations and reproducibility.** List external validity, timer assumptions, statistical scope and the frozen manifest, scripts and audit evidence.
8. **Conclusion.** Summarize the observed tradeoffs and identify the evidence needed for a wider evaluation.
