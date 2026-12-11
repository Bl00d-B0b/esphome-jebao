# MD-4 smart dosers (`model: md4`)

Jebao MD-4 smart dosing pumps (MD-4.x: Gizwits protocol v4, x heads) with the same [Wi-Fi board](../board.md).
Built against the MD-4.4 (4 heads, Gizwits product "4-Head Dosing Pump (WiFi+BLE)"); not tested with ESPHome on a
device: the link follows the public Gizwits Wi-Fi/MCU serial protocol v4 and the product's data points, and the notes
marked "verified" come from the doser with its stock firmware and the Jebao app. Writes need the MD-4.4 product key
(see [Protocol](#protocol)): another MD-4.x model reads, but its writes stay blocked until its key and layout are
checked.

The doser's main board is a standard Gizwits MCU: the ESP acts as the Gizwits module on UART1 (TX GPIO21, RX GPIO20,
**115200** 8N1). The stock firmware uses no other GPIOs on this board (no button, LCD icon lines or RTC); the doser's
clock lives in the main board MCU.

## Example

[examples/jebao-md4.yaml](../../examples/jebao-md4.yaml).

## Hub

```yaml
uart:
  tx_pin: GPIO21
  rx_pin: GPIO20
  baud_rate: 115200
  rx_buffer_size: 2048  # a status frame is about 800 bytes

jebao:
  model: md4
  time_id: sntp_time  # time requests and the clock sync
  channels: 4  # dosing heads, options of calibration_channel
```

`rx_buffer_size` is required, 1024 or more. `channels` is 1-8 (default 4) and sets the options of
`calibration_channel`; keys of higher channels are not refused.

## Entities

| Platform | Keys |
| --- | --- |
| `switch` | `power`, `channel_1`..`channel_8` (manual, pumps), `schedule_1`..`schedule_8`, `calibration_run` (pumps) |
| `number` | `interval_1`..`interval_8` (0-30 d), `calibration_volume` (10-100 mL, step 1) |
| `select` | `calibration_channel` (Channel 1..`channels`) |
| `sensor` | `daily_volume_1`..`daily_volume_8` (mL), `last_calibration_duration` (s) |
| `binary_sensor` | `open_circuit` |
| `text_sensor` | `model` (product key and versions), `clock` (MCU clock), `schedule_times_1`..`schedule_times_8` |
| `button` | `sync_clock` |
| `event` | `wifi_key` (`config`, `reset`) |

## Protocol

- Frame `FF FF | len (2 B) | cmd | sn | 00 00 | payload | sum`, `sum` = (`len` .. payload) mod 256; a `FF` after the
  header is followed by a stuffed `55`.
- Handshake `01` / `02` (protocol, P0, hardware and software versions, product key), then a status read (`03` action
  `02`), heartbeat `07` every 55 s. Requests are resent up to 3 times (200 ms); after 2 missed heartbeats, or without an
  answer to the status read, the handshake starts again.
- Wi-Fi status `0D`: station + router + RSSI level while connected, plus cloud once the time is valid. The LCD shows
  Wi-Fi with the cloud bit, and the MCU then asks for the time with `17`.
- Time `18`: local year (2 B), month, day, hour, minute, second and the UTC epoch (4 B). Not answered without a valid
  time (stock answers 1970 while offline).
- Clock: YMDData `[year / 100, year % 100, month, day]` and HMSData `[0, hour, minute, second]` (flags 37 and 38), set
  by the `sync_clock` button and on its own after boot, daily at 03:00 and when the UTC offset changes (DST).
- The MCU reports changes with `05` (acked `06`); the Wi-Fi key requests config mode (`09`) or a reset (`0B`), both
  acked and reported by the `wifi_key` event, never acted on.
- The product key must be `1aa33c38ba9d4b78a9e7796705b2fad7` ("4-Head Dosing Pump (WiFi+BLE)"); another key blocks every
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
- `schedule_N` (TimerNON) runs the channel's schedule; off keeps the slots, on uses them again.
- `interval_N` (IntervalTN, 0-30 days): 0 = every day (verified with the stock firmware: doses the same day); N = skip N
  days, i.e. every N + 1 days (from the manual, not verified for N > 0). The day count restarts after a power loss.
- No "dosing now" in the status: the manual channel bits (1-8) stay 0 while a scheduled dose runs, and nothing else
  changes.
- The main board's clock (`clock`) drives the schedule: the component sets it after boot, daily at 03:00 and on a UTC
  offset change (`sync_clock`), so the doses follow local time across DST.

Entities: `schedule_times_N` lists the dosing slots by time of day, `08:00 1ml, 20:30 300ml` (`none` without one,
cut at Home Assistant's 255 characters); `daily_volume_N` is the sum of the slots in ml. Both are per day: with an
interval of N, a channel doses that amount every N + 1 days. The schedules are read-only here: set them in the app or on
the doser.

## Manual dosing

Each channel has a manual switch (`channe1`..`channe8`, schema: "channel N manual switch") in status bits 1-8,
exposed as `channel_1`..`channel_8` ("Channel N Manual").

| Status | Entity | Meaning |
| --- | --- | --- |
| bit 0 (switch) | `power` | master switch: off stops every pump, scheduled doses included (verified with the stock firmware) |
| bits 1-8 (channe1-8) | `channel_N` | on: channel N pumps, off: it stops |

- A manual run has no volume: the pump runs until the switch is turned off (no automatic stop is known). For a
  measured dose, use a schedule slot (see [Doser schedules](#schedules)).
- The switch state lives in the main board, so a running pump is not stopped by Home Assistant or the Wi-Fi board
  going away; turn the switch or `power` off.
- The bits show the manual switches only: they stay 0 while a scheduled dose runs, so they cannot tell whether a
  channel is pumping.
- Manual runs are from the protocol and schema only.
- The switches pump liquid: the example sets them `disabled_by_default: true`; keep them out of automations.

## Calibration

Calibration (app: Settings -> Liquid Calibration) teaches the main board each head's flow rate, which turns the
scheduled ml into pump run time. It is per channel and stored in the main board.

| Status | Entity | Meaning |
| --- | --- | --- |
| byte 12 (Calib1) | `calibration_volume` | the reference volume, 10-100 ml, whole ml |
| bits 18-20 (CALSet) | `calibration_channel` | the channel to calibrate, 0-7 = channel 1-8 |
| bit 17 (CALSW) | `calibration_run` | on: the channel pumps, off: stop and store |
| byte 789 (time1) | `last_calibration_duration` | seconds of the last run, one byte (schema 10-250; 2 and 5 seen with the stock firmware) |

1. Put the channel's tube into a measuring cup.
2. Set `calibration_volume` to the volume to measure and `calibration_channel` to the channel.
3. Turn `calibration_run` on: the pump runs until it is turned off again.
4. Turn it off when the cup holds the set volume. The main board stores the run time for that volume as the channel's
   flow rate and reports it as `last_calibration_duration`.

- The flow rate itself is never reported; `last_calibration_duration` is one value for all channels and shows the
  last run only, whatever the channel.
- A run stopped early or late calibrates the channel wrong, and its scheduled doses come out wrong by the same
  ratio: run the channel again.
- `calibration_run` and the manual channel switches pump liquid: the example sets them
  `disabled_by_default: true`; keep them out of automations.
