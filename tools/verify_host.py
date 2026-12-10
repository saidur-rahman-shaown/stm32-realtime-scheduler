"""Build and run all native host harnesses without touching an STM32."""
import argparse
from pathlib import Path
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default="gcc", help="Native C compiler on PATH, or its executable path")
    opts = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = root / "build/host-verification"
    out.mkdir(parents=True, exist_ok=True)

    def run(*args):
        subprocess.run(args, cwd=root, check=True)

    common = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-Itests/phase4_host", "-IApplication", "-ICore/Inc"]
    for phase, experiment, test, sources in (
        (4, "RMS", "test_phase4", ("scheduler_rms", "periodic_release", "tim2_dispatch", "scheduler", "metrics")),
        (5, "RMS", "test_phase5", ("aperiodic_arrival", "aperiodic_queue", "periodic_release", "tim2_dispatch")),
        (6, "BACKGROUND", "test_background", ("scheduler_background", "scheduler_trace", "metrics",
                                               "aperiodic_queue", "aperiodic_arrival", "periodic_release", "tim2_dispatch")),
    ):
        exe = out / (test + ".exe" if sys.platform == "win32" else test)
        run(opts.cc, *common, f"-DREALTIME_{experiment}_EXPERIMENT", f"tests/phase{phase}_host/{test}.c",
            *(f"Application/{source}.c" for source in sources), "-lm", "-o", str(exe))
        run(str(exe))
    phase7 = out / "phase7"
    run("cmake", "-S", "tests/phase7_host", "-B", str(phase7), "-G", "Ninja",
        f"-DCMAKE_C_COMPILER={opts.cc}", f"-DPython3_EXECUTABLE={sys.executable}")
    run("cmake", "--build", str(phase7))
    run("ctest", "--test-dir", str(phase7), "--output-on-failure")
    for test in ("tests/phase6_host/test_decode_background.py", "tests/phase8_host/test_phase8.py"):
        run(sys.executable, "-B", test)


if __name__ == "__main__":
    main()
