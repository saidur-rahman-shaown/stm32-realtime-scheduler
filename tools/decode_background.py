"""Decode one background experiment's raw USART2 capture."""

import argparse
import csv
import json
from pathlib import Path
import struct

from decode_rms import JOB_COLUMNS, MARKER, MASK, decode_frame, decode_payload


TRAILER = b"\r\nBackground results v1\r\n"
APERIODIC_COLUMNS = (
    "job_id", "scheduled_arrival_us", "actual_arrival_us", "first_dispatch_us", "completion_us",
    "queue_occupancy_at_arrival", "scheduled_in_cycles", "scheduled_in_us", "dispatches", "preemptions",
    "arrival_jitter_us", "initial_wait_us", "response_from_scheduled_us", "response_from_actual_us",
    "total_nonexecuting_us", "completion_phase", "window_scheduled_in_cycles", "drain_scheduled_in_cycles",
)


def elapsed(later, earlier):
    return (later - earlier) & MASK


def aperiodic_row(raw, epoch, cutoff, counts, pending_ids):
    if len(raw) != 40 or raw[:2] != b"\x13\x04":
        raise ValueError("invalid aperiodic job frame")
    job, scheduled, actual, occupancy, dispatch, end, cycles, dispatches, preemptions = struct.unpack_from("<9I", raw, 2)
    response = elapsed(end, actual)
    scheduled_time = cycles / 180
    if job == counts["executing_id"]:
        window_cycles = counts["executing_cycles_at_cutoff"]
    elif job in pending_ids:
        window_cycles = 0
    else:
        window_cycles = cycles
    if window_cycles > cycles:
        raise ValueError("cutoff scheduled-in cycles exceed the completed job total")
    return {
        "job_id": job, "scheduled_arrival_us": scheduled, "actual_arrival_us": actual,
        "first_dispatch_us": dispatch, "completion_us": end, "queue_occupancy_at_arrival": occupancy,
        "scheduled_in_cycles": cycles, "scheduled_in_us": scheduled_time, "dispatches": dispatches,
        "preemptions": preemptions, "arrival_jitter_us": elapsed(actual, scheduled),
        "initial_wait_us": elapsed(dispatch, actual), "response_from_scheduled_us": elapsed(end, scheduled),
        "response_from_actual_us": response, "total_nonexecuting_us": response - scheduled_time,
        "completion_phase": "drain" if elapsed(end, epoch) >= elapsed(cutoff, epoch) else "window",
        "window_scheduled_in_cycles": window_cycles, "drain_scheduled_in_cycles": cycles - window_cycles,
    }


def write_csv(file_path, rows, columns):
    with file_path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, columns)
        writer.writeheader()
        writer.writerows(rows)


def pairs(line):
    return dict((key, int(value)) for key, value in (item.split("=", 1) for item in line.split(",")))


def decode(capture, output, unfinished_ids=()):
    boot, marker, stream = capture.partition(MARKER)
    binary, trailer, text = stream.partition(TRAILER)
    if not marker or not trailer:
        raise ValueError("capture must include the boot marker and end-of-run trailer")
    lines = text.decode("ascii").splitlines()
    config, counts = map(pairs, lines[:2])
    header = next(i for i, line in enumerate(lines) if line.startswith("job_id,"))
    boundary_rows = [pairs(line) for line in lines[2:header]]
    pending_ids = [row["pending_id"] for row in boundary_rows if "pending_id" in row]
    reported_unfinished = [row["unfinished_id"] for row in boundary_rows if "unfinished_id" in row]
    unfinished_ids = list(unfinished_ids) + reported_unfinished
    resources = next((row for row in boundary_rows if "heap_min" in row), {})
    health = pairs(lines[-1])
    arrivals = [{key: int(value) for key, value in row.items()}
                for row in csv.DictReader(lines[header:-1])]

    periodic, aperiodic, frame_errors = [], [], []
    for idx, packet in enumerate(binary.split(b"\0")):
        if not packet:
            continue
        try:
            raw = decode_frame(packet)
            if raw[0] == 0x13:
                aperiodic.append(aperiodic_row(raw, config["epoch_us"], config["cutoff_us"], counts, pending_ids))
            else:
                kind, record = decode_payload(raw)
                if kind != "job":
                    raise ValueError("unexpected packet type in post-run report")
                periodic.append(dict(zip(JOB_COLUMNS, record)))
        except ValueError as error:
            frame_errors.append({"frame": idx, "error": str(error)})

    observed_ids = [row["job_id"] for row in aperiodic]
    admitted_ids = [row["job_id"] for row in arrivals if row["status"] == 1]
    checks = {
        "boundary_accounting": counts["offered"] == counts["admitted"] + counts["rejected"] and
        counts["admitted"] == counts["completed_at_cutoff"] + counts["pending_at_cutoff"] + counts["executing_at_cutoff"],
        "drain_accounting": counts["completed_final"] + counts["cancelled"] + len(unfinished_ids) == counts["admitted"],
        "pending_snapshot_complete": len(pending_ids) == counts["pending_at_cutoff"],
        "offer_rows_complete": [row["job_id"] for row in arrivals] == list(range(1, counts["offered"] + 1)),
        "aperiodic_completion_rows_complete_and_fifo": observed_ids + list(unfinished_ids) == admitted_ids
        and len(observed_ids) == counts["completed_final"],
    }
    output.mkdir(parents=True, exist_ok=True)
    write_csv(output / "periodic-jobs.csv", periodic, JOB_COLUMNS)
    write_csv(output / "aperiodic-jobs.csv", aperiodic, APERIODIC_COLUMNS)
    write_csv(output / "arrivals.csv", arrivals, lines[header].split(","))
    (output / "boot-report.txt").write_bytes(boot)
    summary = {"config": config, "counts": counts, "pending_ids_at_cutoff": pending_ids,
               "unfinished_ids": unfinished_ids, "resources": resources,
               "scheduled_slots_not_offered": counts["planned"] - counts["offered"],
               "periodic_rows": len(periodic), "aperiodic_rows": len(aperiodic),
               "health": health, "checks": checks, "frame_errors": frame_errors}
    (output / "run.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return all(checks.values()) and not frame_errors and not any(health[key] for key in (
        "metrics_dropped", "metrics_unsent", "arrival_unsent", "dma_errors", "dma_rows_at_risk"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if not decode(args.capture.read_bytes(), args.output):
        parser.exit(1, "Incomplete or inconsistent capture. See run.json.\n")


if __name__ == "__main__":
    main()
