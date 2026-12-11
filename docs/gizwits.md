# Gizwits serial protocol v4

The link between the Wi-Fi board and the main board of the [MD-4 dosers](devices/md4.md): a UART on GPIO21 (TX) /
GPIO20 (RX), 115200 8N1. The main board is a standard Gizwits MCU and the ESP acts as its Gizwits module. The pumps use
another protocol, [Jebao serial](jebao-serial.md). The status layout is given in the YAML:
[datapoints of the MD-4.4](devices/md4.md#datapoints-of-the-md-44).

## Frames

- Frame `FF FF | len (2 B) | cmd | sn | 00 00 | payload | sum`, `sum` = (`len` .. payload) mod 256; a `FF` after the
  header is followed by a stuffed `55`.

## Handshake and heartbeat

- Handshake `01` / `02` (protocol, P0, hardware and software versions, product key), then a status read (`03` action
  `02`), heartbeat `07` every 55 s. Requests are sent up to 3 times, 300 ms and the time of the frame apart; after 2
  missed heartbeats, or without an answer to the status read, the handshake starts again.

## MCU watchdog

- `mcu_watchdog` (optional, as for the pumps: `action`, `missed_polls`, `reset_time`): a poll is a heartbeat or a
  handshake without an answer after its 3 sends. Any valid frame starts the count again. With the default
  `missed_polls: 6` it acts 1.3 to 2.2 minutes after the main board went silent. Armed after the first status.

## Wi-Fi status and time

- Wi-Fi status `0D` (acked `0E`), a 2-byte word, sent on every change and every 10 minutes:

  | Bit | Meaning | Set |
  | --- | --- | --- |
  | 1 | Station mode | always |
  | 4 | Router connected | always |
  | 5 | Cloud connected | while an API client (Home Assistant) is connected and the time is valid |
  | 8-10 | RSSI level 0-7 | read every 3 minutes, 0 without Wi-Fi |
  | 11 | App connected | as bit 5 |

  RSSI levels: 0 below -99 dBm, 1 to -81, 2 to -76, 3 to -71, 4 to -66, 5 to -61, 6 to -56, 7 from -55 dBm. The other
  bits (SoftAP, onboarding, binding, factory test, BLE) are never set. The status LED is green with bits 5 and 11 and
  red without them; without bit 4 it stays green, so that one is always set. With the cloud bit the MCU asks for the
  time with `17`.
- Time `18`: local year (2 B), month, day, hour, minute, second and the UTC epoch (4 B). Not answered without a valid
  time.
- Clock: with `mcu_clock`, date and time are written by the `jebao.sync_clock` action.

## Log

- Log: one line per frame at `DEBUG`, `TX 0x07 heartbeat sn=83 len=0` or
  `RX 0x05 status report sn=32 len=793: 04 00 7E ...` (direction, command, name, sn, payload length, the first 32
  payload bytes). Other lines name a frame the same way (`No reply to 0x03 write request sn=6 after 3 tries`). The
  whole payload and up to 24 changed status bytes per report at `VERBOSE`. Frame names:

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

## Status and writes

- The MCU reports changes with `05` (acked `06`); the Wi-Fi key requests config mode (`09`) or a reset (`0B`), both
  acked and reported by the `wifi_key` event, never acted on.
- Writes: action `01`, a 40-bit big-endian flag mask (bit k = attribute k), then the 789-byte writable area: the
  latest status with the changes no status shows yet. One attribute per write; the clock writes its two together.
  Every send is built from the latest status.
- A change is dropped with a warning when it has no ack after 3 sends, when no status shows it 10 s after the ack, or
  when the link goes down. The status is then read again before the next write, and without a current status changes are
  refused: a start is never sent late, nor again once a status showed it on.
- A bool turned off (Power, a manual or calibration run, a schedule) goes ahead of the other writes and is tried for
  5 minutes, also over a lost link and before the first status, until a status shows it. `mcu_watchdog` does not reboot
  the ESP during that time.
