#!/usr/bin/env python3
"""Capture the CCT controller's UART output to a private text log."""

import argparse
import codecs
import os
import signal
import threading
from datetime import datetime
from pathlib import Path
from types import FrameType
from typing import Optional

import serial


_shutdown_requested = threading.Event()


def _request_shutdown(_signum: int, _frame: Optional[FrameType]) -> None:
    _shutdown_requested.set()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--port",
        default=os.environ.get("SERIAL_PORT", "/dev/serial0"),
        help="TTY device (default: SERIAL_PORT or /dev/serial0)",
    )
    parser.add_argument(
        "--baud",
        type=int,
        default=os.environ.get("SERIAL_BAUD", "115200"),
        help="serial baud rate (default: SERIAL_BAUD or 115200)",
    )
    args = parser.parse_args()
    if args.baud <= 0:
        parser.error("--baud must be a positive integer")

    log_dir = Path.home() / "CCT-logs"
    log_dir.mkdir(mode=0o700, parents=True, exist_ok=True)
    log_dir.chmod(0o700)

    signal.signal(signal.SIGINT, _request_shutdown)
    signal.signal(signal.SIGTERM, _request_shutdown)

    try:
        connection = serial.Serial(args.port, args.baud, timeout=1)
    except serial.SerialException as exc:
        parser.exit(1, f"Unable to open {args.port}: {exc}\n")

    timestamp = datetime.now().astimezone().strftime("%Y%m%d-%H%M%S-%f")
    log_path = log_dir / f"cct-serial-{timestamp}.txt"
    file_descriptor = os.open(log_path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    decoder = codecs.getincrementaldecoder("utf-8")("replace")

    with connection:
        with os.fdopen(file_descriptor, "w", encoding="utf-8", newline="") as log_file:
            log_file.write(f"# CCT serial capture started: {datetime.now().astimezone().isoformat()}\n")
            log_file.write(f"# Port: {args.port}; baud: {args.baud}\n")
            log_file.flush()
            print(f"Capturing {args.port} at {args.baud} baud to {log_path}", flush=True)

            while not _shutdown_requested.is_set():
                data = connection.read(1024)
                if data:
                    log_file.write(decoder.decode(data))
                    log_file.flush()

            remaining_text = decoder.decode(b"", final=True)
            if remaining_text:
                log_file.write(remaining_text)
                log_file.flush()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
