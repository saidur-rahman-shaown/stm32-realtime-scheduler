import csv
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import phase8
from sporadic_audit_v2 import InvalidBudget, replay


class Phase8Test(unittest.TestCase):
    def test_matrix_and_theory(self):
        rows = phase8.matrix()
        self.assertEqual(len(rows), 55)
        self.assertEqual(len(set(row["id"] for row in rows)), 55)
        table = {row["id"]: row for row in rows}
        baseline = table["B-1-ssa"]["preflight"]
        self.assertAlmostEqual(baseline["reserved_utilization"], .55)
        self.assertEqual(baseline["response_bound_us"], {"1": 1000, "4": 3000, "2": 6000, "3": 14000})
        self.assertFalse(table["B-5-ssb"]["preflight"]["ideal_schedulable"])
        self.assertFalse(table["B-5-bg"]["preflight"]["ideal_schedulable"])
        self.assertTrue(table["B-4-bg"]["preflight"]["ideal_schedulable"])
        for interval in (40000, 20000, 10000, 8000, 5000, 4000, 3000, 2500):
            point = [table[f"A-{interval}-{name}"] for name in phase8.POLICIES]
            self.assertEqual(len({(row["duration_us"], row["preflight"]["trace_sha256"]) for row in point}), 1)
        self.assertLess(table["A-2500-ssa"]["duration_us"], 1000000)

    def test_validation_and_arrivals(self):
        with self.assertRaises(ValueError):
            phase8.validate(phase8.spec("bad", "sporadic", server_budget_us=500))
        with self.assertRaises(ValueError):
            phase8.validate(phase8.spec("too-many", "sporadic", interval_us=2500))
        with self.assertRaises(ValueError):
            phase8.validate(phase8.spec("bad", "background", periodic=((1000, 100, 101, 0),) * 3))
        a = phase8.spec("a", "background", arrival="poisson")
        b = phase8.spec("b", "sporadic", arrival="poisson")
        self.assertEqual(list(phase8.offsets(a)), list(phase8.offsets(b)))
        self.assertNotEqual(list(phase8.offsets(a)), list(phase8.offsets(dict(b, seed=11))))
        self.assertEqual(list(phase8.offsets(dict(a, arrival="burst")))[:5], [0, 500, 1000, 1500, 40000])

    def test_wide_audit_fields(self):
        config = dict(budget=720000, period=1800000, capacity=16, min_grant=98304,
                      iterations=256, chunk=256, value_bits=20)
        events = [(10, (1 << 28) | (1 << 20) | 720000), (110, (4 << 28) | (1 << 20) | 100)]
        result = replay(events, [([0] * 13, [])], config, dict(failure=0))
        self.assertEqual(result["completed_ids"], [1])
        with self.assertRaises(InvalidBudget):
            replay(events, [([0] * 13, [])], dict(config, value_bits=19), dict(failure=0))

    def test_dry_run_and_gate(self):
        with TemporaryDirectory() as temporary:
            command = [sys.executable, "-B", str(ROOT / "tools/phase8.py")]
            directory = Path(temporary)
            subprocess.run(command + ["dry-run", "--output", str(directory)], check=True)
            self.assertEqual(len(json.loads((directory / "matrix.json").read_text())), 55)
            self.assertNotEqual(subprocess.run(command + ["run", "--output", str(directory)], capture_output=True).returncode, 0)
            self.assertEqual(set(directory.iterdir()), {directory / "matrix.json", directory / "matrix.csv"})

    def test_overload_and_aggregation(self):
        counts = dict(offered=6, admitted=5, rejected=1, completed_at_cutoff=2, completed_final=3,
                      cancelled=0, pending_at_cutoff=2, executing_at_cutoff=1)
        health = dict(periodic_misses=1, periodic_stale=2)
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            directory = root / "case/run-001/attempt-001"
            directory.mkdir(parents=True)
            (directory / "aperiodic-jobs.csv").write_text(
                "response_from_actual_us,initial_wait_us,scheduled_in_us,scheduled_in_cycles,dispatches,preemptions\n"
                "20,10,10,1800,1,0\n" * 1)
            (directory / "periodic-jobs.csv").write_text("event,scheduled_in_cycles,dispatches\n")
            configuration = phase8.spec("case", "background")
            result = phase8.summarize(configuration, directory,
                    dict(counts=counts, health=health, config=dict(cutoff_us=1000000, drain_observed_us=1200000, iterations=10)))
            self.assertEqual((result["classification"], result["unfinished"], result["drain_jobs_per_sec"]),
                             ("complete_overload", 2, 5))
            phase8.write_json(directory / "result.json", result)
            (root / "case/run-002/attempt-001").mkdir(parents=True)
            phase8.aggregate(root, root / "summary.csv")
            with (root / "summary.csv").open() as stream:
                self.assertEqual([row["classification"] for row in csv.DictReader(stream)],
                                 ["complete_overload", "interrupted"])


if __name__ == "__main__":
    unittest.main()
