# Mixed periodic and aperiodic real-time scheduling report

This is a self-contained IEEEtran conference report. The entire paper, tables, and pseudocode are in main.tex. The bibliography is in references.bib and every referenced vector PDF is in figures/.

## Compile

- **Overleaf** — Upload report.zip as a new project or upload the contents of this folder. Set the main document to main.tex. If the upload retains the outer directory, move its contents to the project root. Select pdfLaTeX or XeLaTeX.
- **Local TeX Live or MiKTeX** — From this folder run latexmk -pdf -interaction=nonstopmode -halt-on-error main.tex. The manual equivalent is pdflatex main.tex, bibtex main, then pdflatex main.tex twice.
- **Tectonic** — Run tectonic main.tex from this folder. The delivered PDF was compiled using Tectonic 0.17.0 with the standard IEEEtran class, from an isolated copy of this folder.

The course template supplies the report structure and self-assessment. The single-spaced two-column layout uses IEEEtran within the course's permitted layouts. The proposal supplies Md. Saidur Rahman, CprE 5580, and the Type 3 implementation classification. The team-contribution table applies to two-member projects.

## Numerical claim verification

The report uses the frozen final runs, verified by the Phase 9 reconstruction and independent server audit. These record names identify the result sources. The LaTeX build uses only local files.

| Claim | Verification source and derivation |
| --- | --- |
| 55 configurations, 550 captures, 430 valid, 120 overload, zero failed or incomplete, 390 audited runs, and 60 separate pilots | Phase 9 verification.json, reconstructed from the sealed execution plan, SWD-verified outcomes, and independent event replay. Manifest coverage was 22,551 files. |
| Task definitions, clock, reservations, arrival parameters and priorities | Frozen configuration manifest and plan, Phase 9 theory.csv, and captured live board checks. Ideal rate references divide ideal residual or reservation by the 2 ms job budget. |
| Offered load and periodic pressure | Phase 9 configurations.csv in the window view, principally A-4000, A-2500 and B-3 through B-5. Completed, rejected and unfinished counts reconcile to offered jobs. |
| Arrival model and Poisson contrasts | Phase 9 configurations.csv in prefix and window views, and poisson-contrasts.csv for the paired differences and intervals. Microseconds are converted to milliseconds, and ratio differences to percentage points. |
| Reservation crossing and drain | Phase 9 configurations.csv for family D in window and drain views and the ten server-grants.csv rows per reservation for grants, suspensions and counter gaps. |
| Deadline agreement and 8.143 ms excess | Phase 9 verification.json, periodic-response.csv and theory.csv. Run 311, Task 3 job 9 gives 1,290,135 − 1,261,992 = 28,143 µs scheduled response against a 20,000 µs ideal bound. The job record reports two preemptions. Causal attribution is unresolved. |
| Resource peaks and enforcement timing | Maxima and minima of Phase 9 runs.csv and server-grants.csv, plus compiled capacities. Cycle conversions use 180 cycles per microsecond. The debugger-injected violation is from separate archived Phase 7 verification. |
| Completion selection at 80% load | A-2500-ssa in Phase 9 configurations.csv. Compare the 250 ms completed subset with eventual completions including drain. |

The waveform is illustrative because the original logic-analyzer source file was unavailable. The seven experimental and illustrative plots are byte-identical copies from Phase 9A. The architecture and server-path diagrams are original vector figures. Exact pure computational utilization and a formal upper bound on enforcement latency remain unavailable.
