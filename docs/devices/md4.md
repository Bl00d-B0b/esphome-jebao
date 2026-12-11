# MD-4 smart dosers

Jebao MD-4 smart dosing pumps (MD-4.x: Gizwits protocol v4, x heads) with the same [Wi-Fi board](../board.md).
Tested on the MD-4.4 (4 heads, Gizwits product "4-Head Dosing Pump (WiFi+BLE)").

The doser's main board is a standard Gizwits MCU: the ESP acts as the Gizwits module on UART1 (TX GPIO21, RX GPIO20,
**115200** 8N1). No other GPIOs of the board are used (no button, LCD icon lines or RTC); the doser's clock lives in
the main board MCU.

The device is described in the YAML: the hub by its product key and the layout of its status, every entity by its
datapoint. Another Gizwits device needs its own product key, layout and datapoints, no change in the component.

## Example

Three kinds of files:

- [examples/jebao-md4.yaml](../../examples/jebao-md4.yaml): the base every MD-4 model shares (board, hub, Power,
  calibration, clock). Not a device on its own.
- [examples/jebao-md4-channel.yaml](../../examples/jebao-md4-channel.yaml): one head (manual switch, schedule switch,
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

The product key is the Gizwits key of the model. The main board reports it at the handshake (log line
`MCU link up: <key> ...`, and the Model text sensor), and it names the model's [schema](../schemas/README.md). A head
without an include has no entities. The layout has room for 8 heads (`n` 1-8).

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
  - **slot_name** (*Optional*, default `Dose`): the entities are `<slot_name> <n> Time` and `<slot_name> <n> Volume`.
  - **device_id** (*Optional*): puts them on a sub-device (`esphome:` `devices:`).
- **mcu_watchdog** (*Optional*): see [Protocol](#protocol).

## Entities

One list entry per entity, with its datapoint and the options of the ESPHome platform.

| Platform | Datapoint | Shows / sets |
| --- | --- | --- |
| `switch` | `bit`, `attribute` (default: the bit) | one bool |
| `select` | `bit`, `width` (bits), `attribute` (default: the bit), `options` (value: name) | one enum |
| `number` | `byte`, `attribute`, `min_value`, `max_value`, `step` | one byte |
| `sensor` | `byte` | one byte |
| `sensor` | `schedule_byte` | the volumes of one schedule added up (mL), computed on the ESP |
| `binary_sensor` | `byte`, `bitmask` (default `0xFF`) | on while a bit of the mask is set |
| `text_sensor` | `schedule_byte` | one schedule as `08:00 1ml, 20:30 300ml`, `none` without a dose |
| `text_sensor` | key `model` | product key and versions |
| `text_sensor` | key `clock` | the clock of `mcu_clock` |
| `button` | key `sync_clock` | as the [`jebao.sync_clock`](#clock) action |
| `event` | key `wifi_key` | the device's Wi-Fi key: `config`, `reset` |

An `attribute` takes one `switch`, `number` or `select`.

## Datapoints of the MD-4.4

Bits count from the lowest bit of the bit block (bytes 0-2). N is the head, 1-8.

| Attribute | Datapoint | Place | Values |
| --- | --- | --- | --- |
| 0 | Power | bit 0 | |
| 1-8 | Manual run of head N (pumps while on) | bit N | |
| 9-16 | Schedule of head N on/off | bit 8 + N | |
| 17 | Calibration run (pumps until switched off) | bit 17 | |
| 18 | Calibration head | bit 18, width 3 | 0-7 = head 1-8 |
| 19 | Number of heads | byte 3 | 1-8 |
| 20-27 | Interval of head N | byte 3 + N | 0 = every day, N = skip N days; 0-30 |
| 28 | Calibration volume | byte 12 | 10-100 mL |
| 29-36 | Schedule of head N | byte 13 + 96 x (N - 1) | 24 slots of hour, minute, mL (2 B) |
| 37 | Date | byte 781 | year / 100, year % 100, month, day |
| 38 | Time | byte 785 | 0, hour, minute, second |
| | Calibration duration | byte 789 | seconds |
| | Open circuit | byte 790, bit 0 | |
| | UART fault | byte 791, bit 0 | |

## Protocol

- Frame `FF FF | len (2 B) | cmd | sn | 00 00 | payload | sum`, `sum` = (`len` .. payload) mod 256; a `FF` after the
  header is followed by a stuffed `55`.
- Handshake `01` / `02` (protocol, P0, hardware and software versions, product key), then a status read (`03` action
  `02`), heartbeat `07` every 55 s. Requests are sent up to 3 times (300 ms apart); after 2 missed heartbeats, or without an
  answer to the status read, the handshake starts again.
- `mcu_watchdog` (optional, as for the pumps: `action`, `missed_polls`, `reset_time`): a poll is a heartbeat or a
  handshake without an answer after its 3 sends. With the default `missed_polls: 6` it acts about 2.5 minutes after
  the main board went silent. Armed after the first status.
- Wi-Fi status `0D` (acked `0E`), a 2-byte word, sent on every change and every 10 minutes:

  | Bit | Meaning | Set |
  | --- | --- | --- |
  | 1 | Station mode | always |
  | 4 | Router connected | while Wi-Fi is connected |
  | 5 | Cloud connected | while Wi-Fi is connected and the time is valid |
  | 8-10 | RSSI level 0-7 | read every 3 minutes |
  | 11 | App connected | while an API client (Home Assistant) is connected |

  RSSI levels: 0 below -99 dBm, 1 to -81, 2 to -76, 3 to -71, 4 to -66, 5 to -61, 6 to -56, 7 from -55 dBm. The other
  bits (SoftAP, onboarding, binding, factory test, BLE) are never set. The LCD shows Wi-Fi with the cloud bit, and the
  MCU then asks for the time with `17`.
- Time `18`: local year (2 B), month, day, hour, minute, second and the UTC epoch (4 B). Not answered without a valid
  time.
- Clock: with `mcu_clock`, date and time are written by the `jebao.sync_clock` action and the `sync_clock` button.
- Log: one line per frame at `DEBUG`, `TX 0x07 heartbeat sn=83 len=0` or
  `RX 0x05 status report sn=32 len=793: 04 00 7E ...` (direction, command, name, sn, payload length, the first 32
  payload bytes). Other lines name a frame the same way (`No reply to 0x03 write request sn=6 after 3 tries`). The
  whole payload and each changed status byte at `VERBOSE`. Frame names:

  | Command | Name | From |
  | --- | --- | --- |
  | `01` / `02` | device info request / ack | Wi-Fi board |
  | `03` / `04` | write request / ack (action `01`), status request / ack (action `02` / `03`), otherwise p0 request / ack | Wi-Fi board |
  | `05` / `06` | status report / ack (action `04`), otherwise p0 report | MCU |
  | `07` / `08` | heartbeat / ack | Wi-Fi board |
  | `09` / `0A` | Wi-Fi config request / ack | MCU |
  | `0B` / `0C` | Wi-Fi reset request / ack | MCU |
  | `0D` / `0E` | Wi-Fi status report / ack | Wi-Fi board |
  | `0F` / `10` | MCU reboot request / ack | Wi-Fi board |
  | `11` / `12` | illegal message report / ack | either |
  | `13` / `14` | production test request / ack | MCU |
  | `15` / `16` | binding mode request / ack | MCU |
  | `17` / `18` | time request / ack | MCU |
  | `19` / `1A` | OTA request / ack | Wi-Fi board |
  | `1B` / `1C` | OTA ready / ack | MCU |
  | `1D` / `1E` | OTA data / ack | Wi-Fi board |
  | `1F` / `20` | OTA stop / ack | Wi-Fi board |
  | `21` / `22` | module info request / ack | MCU |
  | `27` / `28` | OTA abort request / ack | MCU |
  | `29` / `2A` | module reboot request / ack | MCU |

  `0F`, `13`, `15`, `19` to `22` and `27` to `2A` are named only. Like the stock module, the component never sends
  `0F`; a command it does not handle gets an empty ack below `90` and an illegal message report (error 2) from
  `90`, and a frame with a bad checksum gets an illegal message report (error 1) unless it is an ack. The device
  info (`02`) is logged up to its attributes (74 bytes): a secret of the main board follows them.
- The MCU reports changes with `05` (acked `06`); the Wi-Fi key requests config mode (`09`) or a reset (`0B`), both
  acked and reported by the `wifi_key` event, never acted on.
- The reported product key must be the configured one (MD-4.4: `1aa33c38ba9d4b78a9e7796705b2fad7`,
  "4-Head Dosing Pump (WiFi+BLE)"); another key blocks every
  write.
- Writes: action `01`, a 40-bit big-endian flag mask (bit k = writable attribute k: 0 switch, 1-8 channel, 9-16 timer,
  17 CALSW, 18 CALSet, 19 channelTTL, 20-27 interval, 28 Calib1, 29-36 schedules, 37-38 clock), then the 789-byte
  writable area: the latest status with the change patched in.

Status (792 bytes): bytes 0-2 are one big-endian integer of bits: 0 power, 1-8 manual channel, 9-16 schedule on,
17 CALSW, 18-20 CALSet (channel 1-8 as 0-7). Byte 3 channelTTL (ignored), 4-11 intervals, 12 calibration volume,
13 + 96 (n - 1) the schedule of channel n, 781-788 clock, 789 last calibration seconds, 790 open circuit, 791 UART fault.

## Schedules

The schedule lives in the main board: it doses on its own clock, also without Wi-Fi. Each channel n has 24 slots in
status bytes `13 + 96 (n - 1)` .. `108 + 96 (n - 1)` (CH1SWTime .. CH8SWTime), 4 bytes per slot:

| Byte | Meaning |
| --- | --- |
| 0 | hour, 0-23 |
| 1 | minute, 0-59 |
| 2-3 | volume, whole ml, uint16 big-endian (the app allows 0-9999) |

- An empty slot is `00 00 00 00`; a slot with 0 ml does not dose, whatever its time. The slots need not be in time
  order.
- Examples: `08 00 00 01` = 08:00 1 ml, `14 1E 01 2C` = 20:30 300 ml, `09 0F 00 05` at byte 109 = channel 2, first slot,
  09:15 5 ml. A large volume pumps for minutes (9999 ml = `27 0F`).
- Schedule on/off (TimerNON, bit 8 + N) runs the channel's schedule; off keeps the slots, on uses them again.
- Interval (IntervalTN, byte 3 + N, 0-30 days): 0 = every day; N = skip N days, i.e. every N + 1 days. The day count restarts
  after a power loss.
- No "dosing now" in the status: the manual channel bits (1-8) stay 0 while a scheduled dose runs, and nothing else
  changes.
- The main board's clock drives the schedule: set it with [`jebao.sync_clock`](#clock), also after a DST change, so
  the doses follow local time.

Entities: a `text_sensor` with `schedule_byte` lists the dosing slots by time of day, `08:00 1ml, 20:30 300ml` (`none` without one,
cut at Home Assistant's 255 characters); a `sensor` with `schedule_byte` is the sum of the slots in ml. Both are
per day: with an interval of N, a channel doses that amount every N + 1 days.

A schedule under `schedules` is set from Home Assistant: each of its first `slots` slots has a Time and a Volume
entity (0-9999 mL). They show what the main board holds; a change writes that slot only. A slot with volume 0 does
not dose. The channel package of the example puts them, with the schedule switch and the interval of the head, on a child
device per head.

## Manual dosing

Each channel has a manual switch (`channe1`..`channe8`, schema: "channel N manual switch") in status bits 1-8
("Channel N Manual" in the example).

| Status | Entity | Meaning |
| --- | --- | --- |
| bit 0 (switch) | Power | master switch: off stops every pump, scheduled doses included |
| bits 1-8 (channe1-8) | Channel N Manual | on: channel N pumps, off: it stops |

- A manual run has no volume: the pump runs until the switch is turned off. For a
  measured dose, use a schedule slot (see [Doser schedules](#schedules)).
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

The draft has one entity per datapoint, named as in the schema: bool and enum datapoints of the bit block, one-byte
values, the clock and 96-byte schedules. The rest is listed at its end. Before use, check that the main board link
carries FF FF frames at 115200 baud and that the Wi-Fi board is the same. With another product key on the device
every write is blocked, so a first boot changes nothing.

## Clock

The `jebao.sync_clock` action writes the local time of `time_id` to the datapoints of `mcu_clock`. When it runs is
set in the YAML, with the triggers of the time platform:

```yaml
time:
  - platform: sntp
    id: sntp_time
    on_time_sync:
      - jebao.sync_clock: doser
    on_time:
      - cron: '0 5 4 * * *'
        then:
          - jebao.sync_clock: doser
```

- `on_time_sync` runs each time the network time arrives: after boot and at every `update_interval` of the platform.
- `on_time` is free: here once a day after the hour of a DST change.
- Without a valid time or a status from the main board the write waits and goes out once both are there.
- Without an action the clock is never written.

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
