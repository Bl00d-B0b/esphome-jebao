# MD-4 smart dosers

Jebao MD-4 smart dosing pumps (MD-4.x: Gizwits protocol v4, x heads) with the same [Wi-Fi board](../board.md).
Tested on the MD-4.4 (4 heads, Gizwits product "4-Head Dosing Pump (WiFi+BLE)").

The doser's main board is a standard Gizwits MCU: the ESP acts as the Gizwits module on UART1 (TX GPIO21, RX GPIO20,
**115200** 8N1), see [Gizwits serial protocol v4](../gizwits.md). No other GPIOs of the board are used (no button, LCD
icon lines or RTC); the doser's clock lives in the main board MCU.

The device is described in the YAML: the hub by its product key and the layout of its status, every entity by its
datapoint. Another Gizwits device needs its own product key, layout and datapoints, no change in the component.

## Example

Three kinds of files:

- [examples/jebao-md4.yaml](../../examples/jebao-md4.yaml): the base every MD-4 model shares (board, hub, Power,
  calibration, clock). Not a device on its own.
- [examples/jebao-md4-channel.yaml](../../examples/jebao-md4-channel.yaml): one head (manual switch, Enabled switch,
  interval, dose slots and its option in Calibration Channel). It turns the head number `n` into the datapoints of
  that head.
- A model file: the product key of the model, the base and one channel include per head.

| Model | Heads | Product key | Model file | |
| --- | --- | --- | --- | --- |
| MD-4.4 | 4 | `1aa33c38ba9d4b78a9e7796705b2fad7` | [examples/jebao-md44.yaml](../../examples/jebao-md44.yaml) | tested |
| MD-4.5 | 5 | `5ab6019f2dbb4ae7a42b48d2b8ce0530` | [examples/jebao-md45.yaml](../../examples/jebao-md45.yaml) | untested |

```yaml
substitutions:
  product_key: 1aa33c38ba9d4b78a9e7796705b2fad7

packages:
  doser: !include jebao-md4.yaml
  channel_1: !include {file: jebao-md4-channel.yaml, vars: {n: 1}}
  channel_2: !include {file: jebao-md4-channel.yaml, vars: {n: 2}}
  channel_3: !include {file: jebao-md4-channel.yaml, vars: {n: 3}}
  channel_4: !include {file: jebao-md4-channel.yaml, vars: {n: 4}}
```

The product key is the Gizwits key of the model. The main board reports it at the handshake with its versions (log line
`MCU link up: <key> ...`), not a model name as the pumps do: the `options` of the Model text sensor name the key. It is
also the name of the model's [schema](../schemas/README.md). A head without an include has no entities. The layout has
room for 8 heads (`n` 1-8).

## Hub

```yaml
uart:
  tx_pin: GPIO21
  rx_pin: GPIO20
  baud_rate: 115200
  rx_buffer_size: 2048

jebao:
  product_key: 1aa33c38ba9d4b78a9e7796705b2fad7
  status_bytes: 792
  writable_bytes: 789
  writable_attributes: 39
  bit_bytes: 3
  time_id: sntp_time
  mcu_clock:
    date:
      attribute: 37
      byte: 781
    time:
      attribute: 38
      byte: 785
```

- **product_key** (**Required**): the Gizwits product key the main board reports. With another key the status is
  read, but every write is blocked.
- **status_bytes** (**Required**): size of the status. The uart needs `rx_buffer_size` of `status_bytes` + 64 or more.
- **writable_bytes** (**Required**): the bytes from 0 that go into a write.
- **writable_attributes** (**Required**): number of writable datapoints; each has one write flag.
- **bit_bytes** (*Optional*, default `0`): size of the block of bool and enum datapoints at the start of the status,
  up to 4.
- **time_id** (*Optional*): answers the main board's time request.
- **mcu_clock** (*Optional*, needs `time_id`): the date and time datapoints (`attribute` and `byte` each), set by
  the [`jebao.sync_clock`](#clock) action.
- **schedules** (*Optional*): a list of schedule datapoints set from Home Assistant, see [Schedules](#schedules).
  - **attribute**, **byte** (**Required**): the schedule datapoint.
  - **slots** (*Optional*, default `6`): how many of its 24 slots get entities, 1-24. The other slots are left as
    they are.
  - **slot_name** (*Optional*, default `Program`): the entities are `<slot_name> <n> Time` and `<slot_name> <n> Volume`.
  - **device_id** (*Optional*): puts them on a sub-device (`esphome:` `devices:`).
- **mcu_watchdog** (*Optional*): see [MCU watchdog](../gizwits.md#mcu-watchdog).

## Entities

One list entry per entity, with its datapoint and the options of the ESPHome platform.

| Platform | Datapoint | Shows / sets |
| --- | --- | --- |
| `switch` | `bit`, `attribute` (default: the bit) | one bool |
| `select` | `bit`, `width` (bits), `attribute` (default: the bit), `options` (value: name) | one enum |
| `number` | `byte`, `attribute`, `min_value`, `max_value`, `step` | one byte |
| `sensor` | `byte` | one byte |
| `binary_sensor` | `byte`, `bitmask` (default `0xFF`) | on while a bit of the mask is set |
| `text_sensor` | `byte`, `bits` (bit 0-7: name) | `OK`, or the names of the set bits |
| `text_sensor` | key `model`, `options` (product key: name) | the model by name; a product key without an option as reported |
| `event` | key `wifi_key` | the device's Wi-Fi key: `config`, `reset` |

An `attribute` takes one `switch`, `number` or `select`, and no two of them, a schedule or the clock share a part of the
status.

## Datapoints of the MD-4.4

Bits count from the lowest bit of the bit block (bytes 0-2). N is the head, 1-8.

| Attribute | Datapoint | Place | Values |
| --- | --- | --- | --- |
| 0 | Power | bit 0 | |
| 1-8 | Manual run of head N (pumps while on) | bit N | |
| 9-16 | Schedule of head N on/off | bit 8 + N | |
| 17 | Calibration run (pumps until switched off) | bit 17 | |
| 18 | Calibration head | bit 18, width 3 | 0-7 = head 1-8 |
| 19 | Number of heads | byte 3 | 1-8, no entity |
| 20-27 | Interval of head N | byte 3 + N | 0 = every day, N = skip N days; 0-30 |
| 28 | Calibration volume | byte 12 | 10-100 mL |
| 29-36 | Schedule of head N | byte 13 + 96 x (N - 1) | 24 slots of hour, minute, mL (2 B) |
| 37 | Date | byte 781 | year / 100, year % 100, month, day |
| 38 | Time | byte 785 | 0, hour, minute, second |
| | Calibration duration | byte 789 | seconds |
| | Open circuit | byte 790, bit 0 | the only error bit: Error Code 1, Error Message `Open circuit` (not seen set) |
| | UART fault | byte 791, bit 0 | set by the stock Wi-Fi firmware, no entity |

## Schedules

The schedule lives in the main board: it doses on its own clock, also without Wi-Fi. Each channel n has 24 slots in
status bytes `13 + 96 (n - 1)` .. `108 + 96 (n - 1)` (CH1SWTime .. CH8SWTime), 4 bytes per slot:

| Byte | Meaning |
| --- | --- |
| 0 | hour, 0-23 |
| 1 | minute, 0-59 |
| 2-3 | volume, whole ml, uint16 big-endian (the app allows 0-9999) |

- All 24 slots dose, also those without entities: before turning a head's schedule on for the first time, look at them
  once with `slots: 24`.
- Time and volume are written one after the other: turn the schedule off to change a slot, and on again when both show
  the new values.
- An empty slot is `00 00 00 00`; a slot with 0 ml does not dose, whatever its time. The slots need not be in time
  order.
- Examples: `08 00 00 01` = 08:00 1 ml, `14 1E 01 2C` = 20:30 300 ml, `09 0F 00 05` at byte 109 = channel 2, first slot,
  09:15 5 ml. A large volume pumps for minutes (9999 ml = `27 0F`).
- Schedule on/off (TimerNON, bit 8 + N; Enabled in the example) runs the channel's schedule; off keeps the slots, on
  uses them again.
- Interval (IntervalTN, byte 3 + N, 0-30 days): 0 = every day; N = skip N days, i.e. every N + 1 days. The day count
  restarts after a power loss.
- No "dosing now" in the status: the manual channel bits (1-8) stay 0 while a scheduled dose runs, and nothing else
  changes.
- The main board's clock drives the schedule: set it with [`jebao.sync_clock`](#clock), so the doses follow local time.

A schedule under `schedules` is set from Home Assistant: each of its first `slots` slots has a Time and a Volume
entity (0-9999 mL). They show what the main board holds. A change writes the schedule of its head: the slots as
the main board holds them, with the changed ones. The channel package of the example puts them, with the Enabled
switch and the interval of the head, on a child device per head.

## Manual dosing

Each channel has a manual switch (`channe1`..`channe8`, schema: "channel N manual switch") in status bits 1-8
("Channel N" in the example).

| Status | Entity | Meaning |
| --- | --- | --- |
| bit 0 (switch) | Power | master switch: off stops every pump, scheduled doses included |
| bits 1-8 (channe1-8) | Channel N | on: channel N pumps, off: it stops |

- A manual run has no volume: the pump runs until the switch is turned off. For a measured dose, use a schedule slot
  (see [Schedules](#schedules)).
- The switch state lives in the main board, so a running pump is not stopped by Home Assistant or the Wi-Fi board
  going away; turn the switch or Power off.
- The bits show the manual switches only: they stay 0 while a scheduled dose runs, so they cannot tell whether a
  channel is pumping.
- The switches pump liquid: keep them out of automations.

## Another model

The component takes any device on the Gizwits serial protocol whose layout is in the YAML. Not tested on a device:

- MD-4.5 (5 heads, product key `5ab6019f2dbb4ae7a42b48d2b8ce0530`): its [schema](../schemas/README.md) is the one of
  the MD-4.4. [examples/jebao-md45.yaml](../../examples/jebao-md45.yaml) is the base with this key and five
  includes of the channel package.
- Another model: `tools/gizwits_schema_to_yaml.py` drafts a config from the Gizwits schema of its product key.

```sh
curl -o schema.json "https://api.gizwits.com/app/datapoint?product_key=<key>"
python tools/gizwits_schema_to_yaml.py schema.json -o my-device.yaml
```

For the datapoints of the MD-4 the draft has the entities of the examples, with one program device per head. The schema
lists 8 heads whatever the model: the draft takes the number of heads from the product name, or from `--heads`. Any
other bit or one-byte datapoint is named as in the schema. The clock datapoints become `mcu_clock`. What got no entity
is listed at the end of the draft.

Before use, check that the main board link carries FF FF frames at 115200 baud and that the Wi-Fi board is the same.
With another product key on the device every datapoint write is blocked; the Wi-Fi status and the time are still sent.

## Clock

The Wi-Fi board of the doser has no RTC chip: the main board keeps the clock the schedules run on. The
`jebao.sync_clock` action sets it to the local time of `time_id` (the datapoints of `mcu_clock`). Run it on every time
sync, as `ds1302.write_time` on the pumps:

```yaml
time:
  - platform: sntp
    id: sntp_time
    on_time_sync:
      - jebao.sync_clock: doser
```

- `on_time_sync` runs each time the network time arrives: after boot and at every `update_interval` of the platform.
  The main board holds local time, so a DST change reaches it with the next sync.
- Without a status from the main board the write waits and goes out once it is there; without an ack it is made again
  after a minute.
- Not tested: what the main board does with a slot when its clock jumps over it or back before it (the DST change).
  Keep doses away from the hour of the change.
- Without the action the clock is never written.

## Calibration

Calibration (app: Settings -> Liquid Calibration) teaches the main board each head's flow rate, which turns the
scheduled ml into pump run time. It is per channel and stored in the main board.

| Status | Entity | Meaning |
| --- | --- | --- |
| byte 12 (Calib1) | Calibration Volume | the reference volume, 10-100 ml, whole ml |
| bits 18-20 (CALSet) | Calibration Channel | the channel to calibrate, 0-7 = channel 1-8 |
| bit 17 (CALSW) | Calibration Run | on: the channel pumps, off: stop and store |
| byte 789 (time1) | Calibration Duration | seconds of the last run, one byte |

Calibrate every channel on its own, one after the other:

1. Put the channel's tube into a measuring cup.
2. Set Calibration Volume to the volume to measure and Calibration Channel to the channel.
3. Turn Calibration Run on: the pump runs until it is turned off again.
4. Turn it off when the cup holds the set volume. The main board stores the run time for that volume as the channel's
   flow rate and reports it as Calibration Duration.
5. Select the next channel in Calibration Channel and repeat from step 1. The channels already done keep their
   flow rate.

- Each channel keeps its own flow rate: with channel 1 calibrated in a 5 s run and channel 2 in a 20 s run for the
  same 10 ml, a 10 ml dose runs 5 s on head 1 and 20 s on head 2.
- The flow rate itself is never reported; Calibration Duration is one value for all channels and shows the
  last run only, whatever the channel.
- A run stopped early or late calibrates the channel wrong, and its scheduled doses come out wrong by the same
  ratio: run the channel again.
- Calibration Run and the manual channel switches pump liquid: keep them out of automations.
