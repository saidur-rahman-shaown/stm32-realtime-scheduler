"""Exercise decoding, wraparound, drain classification, and loss reporting."""

import binascii
import csv
import json
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))

from decode_background import decode


def packet(kind, task, words):
    raw = bytes((kind, task)) + struct.pack("<9I", *words)
    raw += struct.pack("<H", binascii.crc_hqx(raw, 0xFFFF))
    return b"".join(bytes((len(part) + 1,)) + part for part in raw.split(b"\0")) + b"\0"


class DecodeBackgroundTest(unittest.TestCase):
    def test_wraparound_and_drain(self):
        epoch = 0xFFFFFFF0
        periodic = packet(0x10, 1, (1, epoch, epoch + 1, 9984, epoch + 2, 100, 18000, 1, 0))
        aperiodic = packet(0x13, 4, (1, epoch, epoch + 1, 1, epoch + 9, 34, 3600, 2, 1))
        trailer = f"""
Background results v1
epoch_us={epoch},cutoff_us=24,cutoff_observed_us=24,drain_observed_us=35
planned=1,offered=1,admitted=1,rejected=0,completed_at_cutoff=0,pending_at_cutoff=0,executing_at_cutoff=1,executing_id=1,executing_cycles_at_cutoff=1800,completed_final=1,cancelled=0
job_id,scheduled_arrival_us,actual_arrival_us,jitter_us,occupancy,status
1,{epoch},{epoch + 1},1,1,1
metrics_dropped=0,metrics_unsent=0,arrival_unsent=0,dma_errors=0,dma_rows_at_risk=0
""".replace("\n", "\r\n").encode("ascii")
        header = b"RMS telemetry v1\r\n\0"
        with TemporaryDirectory() as temp:
            output = Path(temp)
            self.assertTrue(decode(header + periodic + aperiodic + trailer, output))
            with (output / "aperiodic-jobs.csv").open(newline="", encoding="utf-8") as stream:
                row = next(csv.DictReader(stream))
            self.assertEqual(row["completion_phase"], "drain")
            self.assertEqual(int(row["initial_wait_us"]), 8)
            self.assertEqual(int(row["response_from_actual_us"]), 49)
            self.assertEqual(float(row["total_nonexecuting_us"]), 29)
            self.assertEqual(int(row["window_scheduled_in_cycles"]), 1800)
            self.assertEqual(int(row["drain_scheduled_in_cycles"]), 1800)
            corrupt = bytearray(aperiodic)
            corrupt[1] ^= 1
            self.assertFalse(decode(header + periodic + corrupt + trailer, output))
            run = json.loads((output / "run.json").read_text(encoding="utf-8"))
            self.assertEqual(len(run["frame_errors"]), 1)
            self.assertFalse(run["checks"]["aperiodic_completion_rows_complete_and_fifo"])


if __name__ == "__main__":
    unittest.main()
