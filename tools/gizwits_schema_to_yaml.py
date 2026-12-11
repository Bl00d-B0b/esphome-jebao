#!/usr/bin/env python3
"""Draft an ESPHome config from a Gizwits datapoint schema.

For devices whose main board speaks the Gizwits serial protocol (FF FF frames, 115200 baud),
as the MD-4 dosers. The schema comes from
https://api.gizwits.com/app/datapoint?product_key=<key>.

    python tools/gizwits_schema_to_yaml.py schema.json -o my-device.yaml

The result is a draft: entity names are the datapoint names and nothing in it is tested
on the device. See docs/devices/md4.md, "Another model".
"""

import argparse
import json
from pathlib import Path
import sys

SCHEDULE_BYTES = 96  # 24 slots of hour, minute, mL (2 bytes), as on the MD-4
CLOCK_BYTES = 4
CLOCK_DATE = "YMDData"
CLOCK_TIME = "HMSData"
WRITABLE = "status_writable"

HEADER = """\
# Draft from the Gizwits schema of product {key}
# ({name}), made by tools/gizwits_schema_to_yaml.py.
# Untested. Before use, check on the device:
# - the Wi-Fi board is the ESP32-C3 one and the main board link is on GPIO20/21,
# - the link carries FF FF frames at 115200 baud (Gizwits serial protocol).
# With another product key on the device every write is blocked.

esphome:
  name: {device}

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

wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password

time:
  - platform: sntp
    id: sntp_time
"""


def quote(text: str) -> str:
    return json.dumps(text, ensure_ascii=False)


def end_of(attr: dict) -> int:
    pos = attr["position"]
    return pos["byte_offset"] + (1 if pos["unit"] == "bit" else pos["len"])


def convert(schema: dict, device: str) -> str:
    entities = schema["entities"]
    if len(entities) != 1:
        raise ValueError(f"{len(entities)} entities in the schema, 1 expected")
    attrs = sorted(entities[0]["attrs"], key=lambda a: a["id"])
    if [a["id"] for a in attrs] != list(range(len(attrs))):
        raise ValueError("datapoint ids are not 0..n-1")
    writable = [a for a in attrs if a["type"] == WRITABLE]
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
    clock: dict[str, dict] = {}

    for attr in attrs:
        name, kind, pos = attr["name"], attr["data_type"], attr["position"]
        can_write = attr["type"] == WRITABLE
        byte, length = pos["byte_offset"], pos["len"]
        where = f"{kind}, byte {byte}, {attr['type']}"
        if attr in block:
            bit = pos["bit_offset"]
            if kind == "bool" and can_write:
                switches.append(
                    f"  - platform: jebao\n    bit: {bit}\n    name: {quote(name)}\n"
                )
            elif kind == "enum" and can_write:
                options = "".join(
                    f"      {value}: {quote(label)}\n"
                    for value, label in enumerate(attr["enum"])
                )
                selects.append(
                    f"  - platform: jebao\n    bit: {bit}\n    width: {length}\n"
                    f"    name: {quote(name)}\n    options:\n{options}"
                )
            else:
                skipped.append(f"{name} ({where}, bit {bit}): read-only bit")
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
                    f"    name: {quote(name)}\n    mode: box\n"
                    f"    min_value: {spec['min']}\n    max_value: {spec['max']}\n"
                )
            else:
                sensors.append(
                    f"  - platform: jebao\n    byte: {byte}\n    name: {quote(name)}\n"
                )
        elif kind == "binary" and can_write and length == SCHEDULE_BYTES:
            schedules.append(
                f"    # {name}\n    - attribute: {attr['id']}\n      byte: {byte}\n"
                f"      slots: 6\n      slot_name: {quote(name + ' Dose')}\n"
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

    out = [
        HEADER.format(
            key=schema["product_key"], name=schema.get("name", "?"), device=device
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
        f"  rx_buffer_size: {max(256, (status_bytes + 64 + 255) // 256 * 256)}\n"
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
            "  # 96-byte datapoints, read as on the MD-4: 24 slots of hour, minute, mL (2 bytes)\n"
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
    out.append("\ntext_sensor:\n  - platform: jebao\n    model:\n      name: Model\n")
    if has_clock:
        out.append("    clock:\n      name: Clock\n")
    if skipped:
        out.append(
            "\n# Datapoints without an entity:\n"
            + "".join(f"# - {line}\n" for line in skipped)
        )
    return "".join(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("schema", type=Path, help="Gizwits datapoint schema (JSON)")
    parser.add_argument(
        "-o", "--output", type=Path, help="file to write (default: stdout)"
    )
    parser.add_argument("--name", default="jebao-device", help="ESPHome device name")
    args = parser.parse_args()
    try:
        text = convert(json.loads(args.schema.read_text(encoding="utf-8")), args.name)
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
