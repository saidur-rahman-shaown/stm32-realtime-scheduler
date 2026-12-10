"""Decode one raw USART2 RMS recording into job and status CSV files."""

import argparse
import binascii
import csv
from pathlib import Path
import struct
import sys


MARKER = b"RMS telemetry v1\r\n\0"
MASK = 0xFFFFFFFF
JOB_COLUMNS = (
    "event", "task_id", "job_id", "scheduled_release_us", "actual_release_us",
    "absolute_deadline_us", "first_dispatch_us", "completion_us", "scheduled_in_cycles",
    "dispatches", "preemptions", "deadline_missed", "response_us",
    "release_to_start_us", "release_jitter_us",
)
STATUS_COLUMNS = (
    "timestamp_us", "stale_drops", "active_overruns", "unavailable_drops",
    "deadline_misses", "buffer_drops", "peak_queued", "uart_bytes", "dma_errors",
    "dma_events_at_risk", "total_release_drops", "uart_bytes_per_second",
)


def decode_frame(packet):
    raw = bytearray()
    offset = 0
    while offset < len(packet):
        code = packet[offset]
        end = offset + code
        if code == 0 or end > len(packet):
            raise ValueError("invalid COBS block")
        raw.extend(packet[offset + 1:end])
        offset = end
        if code != 255 and offset < len(packet):
            raw.append(0)

    if len(raw) < 4 or binascii.crc_hqx(raw[:-2], 0xFFFF) != int.from_bytes(raw[-2:], "little"):
        raise ValueError("CRC mismatch")
    return raw


def decode_packet(packet):
    return decode_payload(decode_frame(packet))


def decode_payload(raw):
    kind, task = raw[:2]
    kind, missed = kind & 0x7F, bool(kind & 0x80)
    if kind == 0x12 and len(raw) == 44 and task == 0 and not missed:
        return "status", struct.unpack_from("<10I", raw, 2)
    if kind in (0x10, 0x11) and len(raw) == 40 and task > 0:
        job, scheduled, actual, deadline, dispatch, end, cycles, dispatches, preemptions = (
            struct.unpack_from("<9I", raw, 2)
        )
        complete = kind == 0x10
        return "job", (
            "complete" if complete else "deadline", task, job, scheduled, actual, deadline,
            dispatch if dispatches else None, end if complete else None, cycles, dispatches,
            preemptions, int(missed), (end - actual) & MASK if complete else None,
            (dispatch - actual) & MASK if dispatches else None, (actual - scheduled) & MASK,
        )
    raise ValueError("unrecognized packet type or size")


def status_row(status, previous):
    rate = None
    if previous is not None:
        elapsed = (status[0] - previous[0]) & MASK
        if elapsed:
            sent = (status[7] - previous[7]) & MASK
            rate = f"{sent * 1_000_000 / elapsed:.2f}"
    return (*status, sum(status[1:4]) & MASK, rate)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="raw binary serial recording")
    parser.add_argument("--jobs", type=Path, required=True)
    parser.add_argument("--status", type=Path, required=True)
    args = parser.parse_args()
    if len({path.resolve() for path in (args.capture, args.jobs, args.status)}) != 3:
        parser.error("capture and output paths must be distinct")

    capture = args.capture.read_bytes()
    prefix, marker, payload = capture.partition(MARKER)
    if marker:
        if MARKER in payload:
            parser.error("multiple boots found; decode one recording per boot")
        sys.stderr.write(prefix.decode("ascii", errors="replace"))
    else:
        print("Boot marker absent; searching for complete packets.", file=sys.stderr)
        payload = capture

    bad_packets = 0
    decoded = 0
    previous = None
    with args.jobs.open("w", newline="", encoding="utf-8") as jobs_file, \
            args.status.open("w", newline="", encoding="utf-8") as status_file:
        jobs = csv.writer(jobs_file)
        status = csv.writer(status_file)
        jobs.writerow(JOB_COLUMNS)
        status.writerow(STATUS_COLUMNS)
        for packet in payload.split(b"\0"):
            if not packet:
                continue
            try:
                kind, record = decode_packet(packet)
            except ValueError:
                bad_packets += 1
                continue
            decoded += 1
            if kind == "job":
                jobs.writerow(record)
            else:
                status.writerow(status_row(record, previous))
                previous = record
    print(f"Decoded {decoded} packets, discarded {bad_packets} invalid or partial packets.",
          file=sys.stderr)
    return 0 if decoded else 1


if __name__ == "__main__":
    sys.exit(main())
