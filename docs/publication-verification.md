# Publication verification

Prepared on Windows in a separate clone based on the remote's existing main commit, 73e56637687f42c6ca0a2a6bfb8c08960d207477. The experimental working directory had no Git history. The remote's original LICENSE and history are retained. Read-only HTTPS confirmed main. Authenticated SSH failed with publickey permission denied. No push, tag, GitHub Release, hardware programming, or acquisition was performed.

| Check | Result |
| --- | --- |
| Default Debug firmware | Configured and built with Arm GNU GCC 14.3.1. Linker reported 63,308 bytes flash and 101,920 bytes RAM. |
| Representative Release experiment | A-10000-ssa built without connecting to hardware. |
| Native and Python tests | Phase 4, 5 and 6 native harnesses passed. All five Phase 7 CTest cases passed. The Phase 6 decoder test and five Phase 8 tests passed. |
| Matrix preparation | Campaign planner and Phase 8 dry-run completed without hardware. |
| Frozen final manifest | Verified all 22,551 original entries before preparing the public copies. |
| Public dataset | ZIP integrity and per-file SHA-256 verified. The final and pilot archives have 551 and 61 raw streams, including their respective separate restoration captures. |
| Reconstruction | 550 final results, 430 valid, 120 overloaded, 390 audited, and 60 separate pilots. All seven regenerated CSVs matched the archived analytical tables byte for byte. |
| Figures | Regenerated all twelve in PDF, SVG and PNG. All twelve 400 dpi PNGs matched the archived figures byte for byte. |
| Report | Rebuilt after adding Code and Data Availability. Seven pages inspected. Citations and cross-references resolved. |
| OS coverage | Windows verified for these reruns. Hardware workflow relies on the existing archived campaign and was exercised only through offline planning/build in this preparation. Linux was not retested. |

The original workspace contains 32,447 files (619,253,200 bytes), including 28,846 experimental/result files (326,991,835 bytes). The original final tree contains 22,552 files (246,232,702 bytes), and the pilot tree contains 5,276 files (63,643,522 bytes). The largest original file is the 3,709,434-byte final manifest. Most omitted data files are generated CMake/Ninja products. The archives retain raw UART records, decoded records, and verification evidence. See manifests/ for exclusions, altered log paths, and individual archive digests.

The original ignore file covered the root build tree, local CMake user presets, and ST-LINK GDB server logs. With no original Git index, original files had no tracked/untracked attribution. The public clone uses an expanded ignore file and preserves source and measurement bytes across checkout line-ending settings.

The security review covered key and token patterns and local identity/configuration patterns in the selected files. Original probe serials, serial port identifiers, workstation paths and contact email are removed from the selected public copy where present. The report author name and academic affiliation are retained. Local editor metadata, generated build files, submission-only Word files and machine-bound restoration scripts are outside the publication set. The original capture dataset was left intact.
