# STM32 real-time scheduling

Mixed periodic and aperiodic scheduling on the NUCLEO-F446RE. FreeRTOS dispatches periodic RMS workers alongside background service or a hardware-assisted Sporadic Server. TIM2 supplies release and budget events. DWT cycles support fixed-iteration calibration and grant accounting. An independent host validator replays credit, grant and replenishment events.

[Technical report](report/main.pdf) · [Architecture diagram](report/figures/system-architecture.pdf) · [Reproduction guide](docs/reproduction-guide.md) · [Hardware setup](docs/hardware-setup.md) · [Dataset](docs/dataset-description.md)

![Throughput versus offered load](results/phase9/figures/fig02-throughput.svg)

Baseline periodic budgets are 1, 3, and 5 ms with periods and deadlines of 10, 20, and 50 ms. Aperiodic jobs require a nominal 2 ms and share a 64-slot pending FIFO. The matrix varies offered load, periodic utilization, arrival model, and server reservation. Background ranks below all periodic workers. The server ranks between Tasks 1 and 2.

| Final result | Count |
| --- | ---: |
| Configurations | 55 |
| Captures | 550 |
| Independent Sporadic Server audits | 390 |
| Complete valid | 430 |
| Complete with expected overload | 120 |
| Failed or incomplete | 0 |

At 50% offered load over matched 500 ms windows, background completed 100% of offers, Server A completed 32%, and Server B completed 40%. At 85% periodic utilization, Server B completed all aperiodic offers but averaged ten periodic deadline misses and ten release drops. All 500 ideally schedulable runs had zero misses and drops. [Findings](results/phase9/research-findings.md)

![Reservation sweep](results/phase9/figures/fig08-reservation.svg)

## Build and reproduce

Use Arm GNU GCC, CMake and Ninja for firmware. The host tests use native GCC and Python. The hardware workflow uses STM32CubeProgrammer and onboard ST-LINK. A logic analyzer is optional for external observation.

~~~powershell
cmake --preset Debug
cmake --build --preset Debug
py -3 -B tools/verify_host.py --cc gcc
~~~

The reproduction guide gives the exact programming, host verification, archive extraction and plotting commands. Use the planned v1.0.0 release archives for raw telemetry and per-job records. Summary tables, checksums and analysis scripts are in Git. [Requirements](requirements.txt) · [Release plan](docs/release-plan.md) · [Publication verification](docs/publication-verification.md)

The experiments use finite windows with empty queues and full starting server credit, one board, one periodic task structure, and ten Poisson seeds. Latency is conditional on completion. Scheduled-in and charged cycles include activity beyond computation. [Limitations](results/phase9/limitations.md)

## Citation and licensing

Cite Md. Saidur Rahman, *Implementation and Experimental Evaluation of Mixed Periodic and Aperiodic Real-Time Scheduling on ARM Cortex-M4*, and identify the source revision and dataset version. Original firmware and software are Apache 2.0. Original datasets, documentation, the report, and figures are CC BY 4.0. Third-party notices and terms remain in effect. [Citation metadata](CITATION.cff) · [License scope](docs/licensing.md)
