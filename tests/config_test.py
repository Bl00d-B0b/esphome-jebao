#!/usr/bin/env python3
"""Configurations the component must refuse, and the message it gives.

python tests/config_test.py [work directory]
"""

from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys
import tempfile

HEAD = """\
esphome:
  name: refused
esp32:
  board: esp32-c3-devkitm-1
  framework:
    type: esp-idf
external_components:
  - source:
      type: local
      path: {components}
    components: [jebao]
logger:
  baud_rate: 0
wifi:
  ssid: ci
  password: ci-password
time:
  - platform: sntp
    id: sntp_time
uart:
  tx_pin: GPIO21
  rx_pin: GPIO20
"""
PUMP = """\
  baud_rate: 9600
jebao:
  time_id: sntp_time
  status_fields: 8
  error_field: 5
  program_field: 6
"""
PROGRAM = """\
  program:
    mode:
      field: 7
      options: {0: Stop, 1: Auto}
    values:
      - name: Gears
        field: 8
        min_value: 30
        max_value: 100
"""
ENABLED = "switch: [{platform: jebao, program: {name: Enabled}}]\n"
GIZWITS_UART = "  baud_rate: 115200\n  rx_buffer_size: 1024\n"
GIZWITS_HUB = """\
jebao:
  time_id: sntp_time
  product_key: 1aa33c38ba9d4b78a9e7796705b2fad7
  status_bytes: 792
  writable_bytes: 789
  writable_attributes: 39
  bit_bytes: 3
"""
GIZWITS = GIZWITS_UART + GIZWITS_HUB
CLOCK = "  mcu_clock: {date: {attribute: 37, byte: 781}, time: {attribute: 38, byte: 785}}\n"
SCHEDULE = "  schedules: [{attribute: 29, byte: 13}]\n"


def number(attribute: int, byte: int) -> str:
    return (
        f"number: [{{platform: jebao, name: N, attribute: {attribute}, byte: {byte}, "
        "min_value: 0, max_value: 9}]\n"
    )


# name: (configuration, part of the error; None = accepted)
CASES = {
    "pump": (PUMP + PROGRAM + ENABLED, None),
    "gizwits": (GIZWITS + CLOCK + SCHEDULE + number(20, 4), None),
    "pump entity without a field": (
        PUMP + "number: [{platform: jebao}]\n",
        "An entity of this hub needs 'field'",
    ),
    "gizwits entity without a datapoint": (
        GIZWITS + "number: [{platform: jebao}]\n",
        "An entity of this hub needs 'byte' or 'bit'",
    ),
    "field on a gizwits hub": (
        GIZWITS + "sensor: [{platform: jebao, name: S, field: 1}]\n",
        "'field' is for pumps",
    ),
    "field outside the status": (
        PUMP + "sensor: [{platform: jebao, name: S, field: 9}]\n",
        "The status has 8 fields",
    ),
    "error field written": (
        PUMP + "switch: [{platform: jebao, name: S, field: 5}]\n",
        "The error field is not in the set frame",
    ),
    "program flag written": (
        PUMP + "switch: [{platform: jebao, name: S, field: 6}]\n",
        "The program field is set by the program only",
    ),
    "field written twice": (
        PUMP
        + "switch: [{platform: jebao, name: A, field: 1}, {platform: jebao, name: B, field: 1}]\n",
        "Field 1 is set by",
    ),
    "program without the Enabled switch": (PUMP + PROGRAM, "needs one switch"),
    "override copies the program flag": (
        PUMP + PROGRAM + "        overrides: [{mode: Stop, field: 6}]\n" + ENABLED,
        "The program sets the program field itself",
    ),
    "id in a slot setting": (
        PUMP + PROGRAM + "        id: gears\n" + ENABLED,
        "Not an option of this setting",
    ),
    "pump at 115200 baud": (
        GIZWITS_UART + "jebao: {status_fields: 8}\n",
        "requires baud rate 9600",
    ),
    "gizwits with even parity": (
        GIZWITS_UART + "  parity: EVEN\n" + GIZWITS_HUB,
        "requires parity NONE",
    ),
    "small uart buffer": (
        "  baud_rate: 115200\n" + GIZWITS_HUB,
        "needs 'rx_buffer_size: 856'",
    ),
    "clock attribute used twice": (
        GIZWITS + CLOCK + number(37, 4),
        "Attribute 37 is set by",
    ),
    "clock over a schedule": (
        GIZWITS + CLOCK + "  schedules: [{attribute: 36, byte: 690}]\n",
        "write the same part of the status",
    ),
    "schedules overlap": (
        GIZWITS
        + "  schedules: [{attribute: 29, byte: 13}, {attribute: 30, byte: 100, slot_name: B}]\n",
        "write the same part of the status",
    ),
    "number in the bit block": (
        GIZWITS + "switch: [{platform: jebao, name: S, bit: 9}]\n" + number(20, 1),
        "write the same part of the status",
    ),
    "attribute outside the flags": (
        GIZWITS + number(39, 4),
        "There are 39 writable attributes",
    ),
}


def run(work: Path, name: str, text: str, expected: str | None) -> str | None:
    file = work / f"{name.replace(' ', '-')}.yaml"
    file.write_text(text, encoding="utf-8")
    result = subprocess.run(
        [sys.executable, "-m", "esphome", "config", str(file)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    output = " ".join((result.stdout + result.stderr).split())
    if expected is None:
        return None if result.returncode == 0 else f"{name}: refused: {output[-600:]}"
    if result.returncode == 0:
        return f"{name}: accepted"
    if expected not in output:
        return f"{name}: another error: {output[-600:]}"
    return None


def main() -> int:
    components = Path(__file__).resolve().parent.parent / "components"
    head = HEAD.format(components=components.as_posix())
    with (
        tempfile.TemporaryDirectory(
            dir=sys.argv[1] if len(sys.argv) > 1 else None
        ) as work,
        ThreadPoolExecutor(os.cpu_count()) as pool,
    ):
        jobs = [
            pool.submit(run, Path(work), name, head + text, expected)
            for name, (text, expected) in CASES.items()
        ]
        failed = [error for job in jobs if (error := job.result())]
    for error in failed:
        print(f"FAIL {error}")
    print(f"{len(CASES) - len(failed)} of {len(CASES)} configurations as expected")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
