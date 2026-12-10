"""Replay real adapter events emitted by the mocked FreeRTOS harness."""

import binascii
import csv
import io
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from validate_sporadic import CHECKPOINT, COMPLETE, CUTOFF, DONE, END, FIELDS, GRANT, PENDING, REFILL, checksum, replay, validate


def test_full_capture():
    trace = [
        (GRANT, 100, 1, 360000, 0, 0),
        (DONE, 200, 1, 5120, 80, 0),
        (COMPLETE, 210, 1, 110, 359890, 1),
        (CUTOFF, 1000, 1, 0, 359890, 1),
        (PENDING, 1000, 1, 1800100, 110, 1),
        (END, 1010, 1, 110, 359890, 1),
    ]
    rows = [dict(zip(FIELDS, (i, *row))) for i, row in enumerate(trace)]
    report = "\r\n".join([
        "", "Background results v1", "epoch_us=0,cutoff_us=1000,cutoff_observed_us=1000,drain_observed_us=1001",
        "planned=1,offered=1,admitted=1,rejected=0,completed_at_cutoff=1,pending_at_cutoff=0,"
        "executing_at_cutoff=0,executing_id=0,executing_cycles_at_cutoff=0,completed_final=1,cancelled=0",
        "job_id,scheduled_arrival_us,actual_arrival_us,jitter_us,occupancy,status", "1,0,1,1,1,1",
        "metrics_dropped=0,metrics_unsent=0,arrival_unsent=0,dma_errors=0,dma_rows_at_risk=0",
        "", "Sporadic audit v1",
        "budget=360000,period=1800000,capacity=16,min_grant=34816,iterations=5120,events=6",
        "charged=110,peak_replenishments=1,merges=0,preemptions=0,suspensions=0",
        "failure=0,overruns=0,dropped=0,max_alarm_to_stop=0,timeout=0,periodic_active=0,executing=0,pending=0",
        ",".join(FIELDS),
        *[",".join(str(row[name]) for name in FIELDS) for row in rows],
        f"audit_end=6,hash={checksum(rows)},dma_errors=0,dma_rows_at_risk=0", "",
    ]).encode("ascii")
    raw_packet = bytes((0x13, 4)) + struct.pack("<9I", 1, 0, 1, 1, 2, 3, 110, 1, 0)
    raw_packet += struct.pack("<H", binascii.crc_hqx(raw_packet, 0xFFFF))
    packet = b"".join(bytes((len(part) + 1,)) + part for part in raw_packet.split(b"\0")) + b"\0"
    with TemporaryDirectory() as directory:
        assert validate(b"RMS telemetry v1\r\n\0" + packet + report, Path(directory))
        from sporadic_audit_v2 import hash_words
        wire = [(100, (1 << 28) | (1 << 19) | 360000),
                (210, (4 << 28) | (20 << 19) | 110)]
        snapshots = [[0] * 13, [1, 1000, 2, 359890, 0, 0, 0, 0, 0, 0, 110, 0, 1],
                     [1, 1010, 2, 359890, 0, 0, 0, 0, 0, 0, 110, 0, 1]]
        text = []
        words = []
        for index, item in enumerate(snapshots):
            text.append("snapshot=" + ",".join(map(str, [index, *item])))
            words.extend(item)
            if item[-1]:
                text.append("cohort=1800100,110")
                words.extend((1800100, 110))
        text += ["terminal=0,0,1", "cycles,payload"]
        words.extend((0, 0, 1))
        for stamp, payload in wire:
            text.append(f"{stamp:08x},{payload:08x}")
            words.extend((stamp, payload))
        text.append(f"audit_end=2,hash={hash_words(words)},dma_errors=0,dma_rows_at_risk=0")
        old = report.split(b"\r\nSporadic audit v1\r\n")[0]
        new = "\r\n".join([
            "", "Sporadic audit v2",
            "budget=360000,period=1800000,capacity=16,min_grant=98304,iterations=5120,chunk=256,events=2",
            "charged=110,peak_replenishments=1,merges=0,preemptions=0",
            "failure=0,dropped=0,timeout=0,periodic_active=0,executing=0,pending=0",
            *text, ""]).encode("ascii")
        assert validate(b"RMS telemetry v1\r\n\0" + packet + old + new, Path(directory))
        from decode_background import decode, pairs
        from sporadic_audit_v2 import validate as validate_v2
        overloaded = (b"RMS telemetry v1\r\n\0" + packet +
                      old.replace(b"metrics_dropped=0", b"periodic_misses=1,metrics_dropped=0") + new)
        assert not validate(overloaded, Path(directory))
        assert validate_v2(overloaded, Path(directory), decode, pairs, allow_overload=True)


def run(executable):
    output = subprocess.check_output([executable, "audit"], text=True)
    from sporadic_audit_v2 import InvalidBudget, replay as replay_v2
    rows = [tuple(map(int, line.split(","))) for line in output.splitlines()]
    profile = dict(budget=360000, period=1800000, capacity=16, min_grant=98304, iterations=5120, chunk=256)
    status = dict(failure=0)
    snapshots = [([0] * 13, [])]
    result = replay_v2(rows, snapshots, profile, status)
    assert result["completed_ids"] == [1] and result["preemptions"] == 1
    for kind in (6, 3):
        altered = rows.copy()
        i = next(i for i, (_, word) in enumerate(altered) if word >> 28 == kind)
        stamp, word = altered[i]
        altered[i] = stamp, word ^ 1
        try:
            replay_v2(altered, snapshots, profile, status)
        except InvalidBudget:
            pass
        else:
            raise AssertionError("corrupted budget trace accepted")
    with TemporaryDirectory() as directory:
        assert not validate(b"\r\nSporadic audit v2\r\n", Path(directory))


if __name__ == "__main__":
    run(sys.argv[1])
    test_full_capture()
