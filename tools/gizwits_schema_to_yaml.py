#!/usr/bin/env python3
"""Draft an ESPHome config from a Gizwits datapoint schema.

For devices whose main board speaks the Gizwits serial protocol (FF FF frames, 115200 baud),
as the MD-4 dosers. The schema comes from
https://api.gizwits.com/app/datapoint?product_key=<key>.

    python tools/gizwits_schema_to_yaml.py schema.json -o my-device.yaml

The datapoints of the MD-4 dosers get the entities of examples/jebao-md4.yaml, for the heads
the model has. Any other datapoint is named as in the schema. The result is a draft: nothing in
it is tested on the device. See docs/devices/md4.md, "Another model".
"""

import argparse
import json
from pathlib import Path
import re
import sys

SCHEDULE_BYTES = 96  # 24 slots of hour, minute, mL (2 bytes), as on the MD-4
SCHEDULE_NAME = re.compile(r"CH(\d+)SWTime")
CLOCK_BYTES = 4
CLOCK_DATE = "YMDData"
CLOCK_TIME = "HMSData"
WRITABLE = "status_writable"
ERROR_NAME = "OpenCircuit"
CALIBRATION_CHANNEL = "CALSet"
HEADS = re.compile(r"(\d+)头")  # "4-head" in the product name

# datapoints of the MD-4: name in the schema -> entity name and options
KNOWN = {
    "switch": ("Power", "icon: mdi:power"),
    "CALSW": (
        "Calibration Run",
        "icon: mdi:tune-vertical",
        "entity_category: config",
    ),
    CALIBRATION_CHANNEL: (
        "Calibration Channel",
        "icon: mdi:tune-vertical",
        "entity_category: config",
    ),
    "Calib1": (
        "Calibration Volume",
        "icon: mdi:beaker-outline",
        "unit_of_measurement: mL",
        "entity_category: config",
    ),
    "time1": (
        "Calibration Duration",
        "icon: mdi:timer-outline",
        "unit_of_measurement: s",
        "state_class: measurement",
    ),
}
# the same with the number of the head, {n}
KNOWN_HEAD = (
    (re.compile(r"channe(\d+)"), ("Channel {n}", "icon: mdi:water-pump")),
    (
        re.compile(r"Timer(\d+)ON"),
        ("Enabled", "icon: mdi:calendar-clock", "device_id: doser_channel_{n}_program"),
    ),
    (
        re.compile(r"IntervalT(\d+)"),
        (
            "Interval",
            "icon: mdi:calendar-refresh",
            "unit_of_measurement: d",
            "entity_category: config",
            "device_id: doser_channel_{n}_program",
        ),
    ),
    (SCHEDULE_NAME, ("Slot", "device_id: doser_channel_{n}_program")),
)
NO_ENTITY = {
    "channelTTL": "number of heads",
    "Fault_UART": "set by the stock Wi-Fi firmware",
}

HEADER = """\
# Draft from the Gizwits schema of product {key}
# ({name}), made by tools/gizwits_schema_to_yaml.py.
# Untested. Before use, check on the device:
# - the Wi-Fi board is the ESP32-C3 one and the main board link is on GPIO20/21,
# - the link carries FF FF frames at 115200 baud (Gizwits serial protocol).
# With another product key on the device every write is blocked.

esphome:
  name: {device}
  friendly_name: {friendly}
{devices}
esp32:
  board: esp32-c3-devkitm-1
  flash_size: 4MB
  framework:
    type: esp-idf
    advanced:
      flash_chip: generic

external_components:
  - source: github://Bl00d-B0b/esphome-jebao@main
    components: [jebao]

# GPIO20/21 are the main board link: no serial log
logger:
  baud_rate: 0

api:
  encryption:
    key: !secret api_key

ota:
  - platform: esphome
    # uploads use the api key
    encryption:

wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password

time:
  - platform: sntp
    id: sntp_time
"""


def quote(text: str) -> str:
    return json.dumps(text, ensure_ascii=False)


def one_line(text: str) -> str:
    """Schema text for a YAML comment."""
    return " ".join(str(text).split())


def end_of(attr: dict) -> int:
    pos = attr["position"]
    if pos["unit"] == "bit":
        return pos["byte_offset"] + (pos["bit_offset"] + pos["len"] + 7) // 8
    return pos["byte_offset"] + pos["len"]


def describe(name: str) -> tuple[int, tuple[str, ...]]:
    """Head of a datapoint (0 = none), its entity name and options."""
    for pattern, lines in KNOWN_HEAD:
        if match := pattern.fullmatch(name):
            n = int(match[1])
            return n, tuple(line.format(n=n) for line in lines)
    return 0, KNOWN.get(name, (name,))


def convert(schema: dict, device: str, heads: int | None) -> str:
    entities = schema["entities"]
    if len(entities) != 1:
        raise ValueError(f"{len(entities)} entities in the schema, 1 expected")
    attrs = sorted(entities[0]["attrs"], key=lambda a: a["id"])
    if [a["id"] for a in attrs] != list(range(len(attrs))):
        raise ValueError("datapoint ids are not 0..n-1")
    writable = [a for a in attrs if a["type"] == WRITABLE]
    if not writable:
        raise ValueError("no writable datapoints")
    if not re.fullmatch(r"[0-9a-f]{32}", schema["product_key"]):
        raise ValueError("the product key is not 32 hex characters")
    if [a["id"] for a in writable] != list(range(len(writable))):
        raise ValueError("the writable datapoints are not the first ones")

    # the bool and enum datapoints at byte 0 form the bit block
    block = [
        a
        for a in attrs
        if a["position"]["unit"] == "bit" and a["position"]["byte_offset"] == 0
    ]
    block_bits = max(
        (a["position"]["bit_offset"] + a["position"]["len"] for a in block), default=0
    )
    bit_bytes = (block_bits + 7) // 8
    if bit_bytes > 4:
        raise ValueError(f"bit block of {bit_bytes} bytes, up to 4 supported")
    for attr in attrs:
        if attr not in block and attr["position"]["byte_offset"] < bit_bytes:
            raise ValueError(f"{attr['name']} overlaps the bit block")

    status_bytes = max(end_of(a) for a in attrs)
    writable_bytes = max(end_of(a) for a in writable)
    by_name = {a["name"]: a for a in attrs}

    switches: list[str] = []
    selects: list[str] = []
    numbers: list[str] = []
    sensors: list[str] = []
    binary_sensors: list[str] = []
    schedules: list[str] = []
    skipped: list[str] = []
    texts: list[str] = []
    programs: list[int] = []
    clock: dict[str, dict] = {}
    if heads is None and (match := HEADS.match(schema.get("name", ""))):
        heads = int(match[1])

    for attr in attrs:
        name, kind, pos = attr["name"], attr["data_type"], attr["position"]
        can_write = attr["type"] == WRITABLE
        byte, length = pos["byte_offset"], pos["len"]
        where = f"{kind}, byte {byte}, {attr['type']}"
        head, (title, *lines) = describe(name)
        extra = "".join(f"    {line}\n" for line in lines)
        if name in NO_ENTITY:
            skipped.append(f"{name} ({where}): {NO_ENTITY[name]}")
        elif heads is not None and head > heads:
            skipped.append(f"{name} ({where}): the device has {heads} heads")
        elif attr in block:
            bit = pos["bit_offset"]
            if kind == "bool" and can_write:
                switches.append(
                    f"  - platform: jebao\n    attribute: {attr['id']}\n    bit: {bit}\n"
                    f"    name: {quote(title)}\n{extra}"
                )
            elif kind == "enum" and can_write:
                labels = attr["enum"]
                if name == CALIBRATION_CHANNEL:
                    labels = [f"Channel {n + 1}" for n in range(len(labels))][:heads]
                options = "".join(
                    f"      {value}: {quote(label)}\n"
                    for value, label in enumerate(labels)
                )
                selects.append(
                    f"  - platform: jebao\n    attribute: {attr['id']}\n    bit: {bit}\n"
                    f"    width: {length}\n    name: {quote(title)}\n{extra}    options:\n{options}"
                )
            else:
                skipped.append(f"{name} ({where}, bit {bit}): read-only bit")
        elif name == ERROR_NAME and kind == "bool":
            sensors.append(
                f"  - platform: jebao\n    byte: {byte}\n    name: Error Code\n"
                "    icon: mdi:alert\n    state_class: measurement\n"
                "    entity_category: diagnostic\n"
            )
            texts.append(
                f"  - platform: jebao\n    byte: {byte}\n    name: Error Message\n"
                "    icon: mdi:alert-circle\n    entity_category: diagnostic\n"
                f"    bits:\n      {pos['bit_offset']}: Open circuit\n"
            )
        elif kind == "bool":
            binary_sensors.append(
                f"  - platform: jebao\n    byte: {byte}\n"
                f"    bitmask: {1 << pos['bit_offset']}\n    name: {quote(name)}\n"
            )
        elif kind == "uint8":
            spec = attr.get("uint_spec") or {}
            if spec.get("ratio", 1) != 1 or spec.get("addition", 0) != 0:
                skipped.append(f"{name} ({where}): scaled value")
            elif can_write:
                numbers.append(
                    f"  - platform: jebao\n    attribute: {attr['id']}\n    byte: {byte}\n"
                    f"    name: {quote(title)}\n{extra}    mode: box\n"
                    f"    min_value: {spec['min']}\n    max_value: {spec['max']}\n"
                )
            else:
                sensors.append(
                    f"  - platform: jebao\n    byte: {byte}\n    name: {quote(title)}\n{extra}"
                )
        elif (
            kind == "binary"
            and can_write
            and length == SCHEDULE_BYTES
            and SCHEDULE_NAME.fullmatch(name)
        ):
            programs.append(head)
            schedules.append(
                f"    - attribute: {attr['id']}\n      byte: {byte}\n"
                f"      slots: 6\n      slot_name: {title}\n"
                + "".join(f"      {line}\n" for line in lines)
            )
        elif (
            kind == "binary"
            and can_write
            and length == CLOCK_BYTES
            and name in (CLOCK_DATE, CLOCK_TIME)
        ):
            clock[name] = attr
        else:
            skipped.append(f"{name} ({where}, {length} bytes): no entity type")

    friendly = device.replace("-", " ").title()
    devices = "".join(
        f"    - id: doser_channel_{n}_program\n"
        f"      name: {friendly} Channel {n} Program\n      relation: child\n"
        for n in programs
    )
    # a status frame twice: a stuffed byte follows every FF
    rx_buffer = 256
    while rx_buffer < 2 * (status_bytes + 64):
        rx_buffer *= 2

    out = [
        HEADER.format(
            key=schema["product_key"],
            name=one_line(schema.get("name", "?")),
            device=device,
            friendly=friendly,
            devices=f"  devices:\n{devices}" if devices else "",
        )
    ]
    has_clock = CLOCK_DATE in clock and CLOCK_TIME in clock
    if has_clock:
        out.append("    on_time_sync:\n      - jebao.sync_clock: hub\n")
    else:
        skipped.extend(
            f"{name} (clock without its other half)" for name in sorted(clock)
        )
    out.append(
        "\nuart:\n  tx_pin: GPIO21\n  rx_pin: GPIO20\n  baud_rate: 115200\n"
        f"  rx_buffer_size: {rx_buffer}\n"
    )
    out.append(
        f"\njebao:\n  id: hub\n  product_key: {schema['product_key']}\n"
        f"  status_bytes: {status_bytes}\n  writable_bytes: {writable_bytes}\n"
        f"  writable_attributes: {len(writable)}\n  bit_bytes: {bit_bytes}\n"
        "  time_id: sntp_time\n"
    )
    if has_clock:
        date, time = by_name[CLOCK_DATE], by_name[CLOCK_TIME]
        out.append(
            "  mcu_clock:\n"
            f"    date:\n      attribute: {date['id']}\n      byte: {date['position']['byte_offset']}\n"
            f"    time:\n      attribute: {time['id']}\n      byte: {time['position']['byte_offset']}\n"
        )
    if schedules:
        out.append(
            "  # 96-byte datapoints, read as on the MD-4: 24 slots of hour, minute, mL (2 bytes).\n"
            "  # All 24 dose: look at them once (slots: 24) before turning Enabled on.\n"
            "  schedules:\n" + "".join(schedules)
        )
    for platform, items in (
        ("switch", switches),
        ("select", selects),
        ("number", numbers),
        ("sensor", sensors),
        ("binary_sensor", binary_sensors),
    ):
        if items:
            out.append(f"\n{platform}:\n" + "".join(items))
    out.append(
        "\ntext_sensor:\n  - platform: jebao\n    model:\n      name: Model\n"
        + "".join(texts)
    )
    if skipped:
        out.append(
            "\n# Datapoints without an entity:\n"
            + "".join(f"# - {one_line(line)}\n" for line in skipped)
        )
    return "".join(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("schema", type=Path, help="Gizwits datapoint schema (JSON)")
    parser.add_argument(
        "-o", "--output", type=Path, help="file to write (default: stdout)"
    )
    parser.add_argument("--name", default="jebao-device", help="ESPHome device name")
    parser.add_argument(
        "--heads", type=int, help="heads of a doser (default: from the product name)"
    )
    args = parser.parse_args()
    try:
        schema = json.loads(args.schema.read_text(encoding="utf-8"))
        text = convert(schema, args.name, args.heads)
    except (ValueError, KeyError) as err:
        print(f"{args.schema}: {err}", file=sys.stderr)
        return 1
    if args.output:
        args.output.write_text(text, encoding="utf-8", newline="\n")
    else:
        sys.stdout.reconfigure(encoding="utf-8", newline="\n")
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
