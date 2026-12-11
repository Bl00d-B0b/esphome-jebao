# MOW / MDP main board link

The MOW wavemakers and the MDP return pumps share one link between the Wi-Fi board and the main board: a UART on
GPIO21 (TX) / GPIO20 (RX), 9600 8N1, with a small custom protocol (not the Gizwits MCU serial protocol). Each model
has its own status layout: [MOW](devices/mow.md#status-fields), [MDP](devices/mdp.md#status-fields).

- Frame `F5 0A LEN DATA SUM`, `LEN` = bytes from `LEN` to `SUM`, `SUM` = (`LEN` + `DATA`) mod 256, `DATA[0]` = command.
- `01` status poll `01 00`, ESP -> main board every 1.5 s; answered with the status: `01` + 15 bytes (MOW) or
  `01` + 9 bytes (MDP; `01` + 8 accepted too). The last status byte is unused; error bits 6-7 are dropped.
- `02` set, ESP -> main board: the status block without the error byte and the unused last byte, ending in `00`;
  acked with `02 00`, then a new status. Sent up to 3 times, 1 s apart, until the ack.
- `03` model query, answered with `00 01` + the model name (`MOW-22M`, `DMP-10000`).
- `04` clock, ESP -> main board, every 30 s, up to three times until the `04` ack; see [Clock](#clock-time-frame).
- `05` keypad request, main board -> ESP (key combination on the pump; the Wi-Fi functions of the stock firmware):
  data 1 = 1 BLE pairing, 2 Wi-Fi reset, 3 report. Acked with `05 00` and logged as `Keypad request N`; nothing else
  (the ESP does not reset Wi-Fi).
- `41` factory test (`AA 55` framing, not parsed): never answered (the stock answer rewrites the RTC).

Entity states follow the status frames, never the command.

## Model

About 4 s after the first status the ESP sends the `03` model query (`F5 0A 04 03 00 07`; reply
`F5 0A 0C 03 00 01 "MOW-22M" E1`), every 30 s until a valid answer, after 10 tries (logged as a warning) every 5 min.
The `model` text sensor shows `unknown` until then, after that the name as received. Answers with a bad checksum or a
non-ASCII name are ignored; NULs and spaces around the name are stripped. MDP: an answer that does not start with
`00 01` is shown as received, other bytes as `\xNN`.

## Clock (time frame)

The pump has no clock of its own. With `time_id:` on the hub, the ESP sends the local time with command `04`, as the
stock firmware does. MOW:

```
F5 0A 09 04 HH MM SS W C X SUM
```

| Byte | Value |
| --- | --- |
| `HH MM SS` | local time of `time_id`, binary (not BCD) |
| `W` | Wi-Fi state for the pump's display: `3` connected to the router, `2` not connected (stock also sends `1` / `0` during SoftAP / BLE setup, not used here) |
| `C` | `00` (a stock status bit, `00` in every capture) |
| `X` | `01` while a Home Assistant API client is connected, else `00` (stock: the app is connected over LAN) |

MDP: `04 HH MM SS wifi cloud 00`: `wifi` 1 when connected, `cloud` 1 while an API client is connected.

- Sent once the first status has arrived and the time is valid, then every 30 s.
- Repeated up to three times, one second apart, until the main board acks with `04`.
- Nothing is sent while the time is invalid (no NTP and no RTC read yet).

The stock firmware reads the time straight from the DS1302. Here `time_id` can be any time source; ESPHome time
platforms share the system clock, so with `ds1302.read_time` at boot (see [RTC](board.md#rtc-ds1302)) the SNTP
`time_id` already has the RTC time before the network is up.

## MCU watchdog

Optional, as on Tuya (`mcu_watchdog`); left out, there is no watchdog. Armed after the first status.

```yaml
jebao:
  mcu_watchdog:
    action: reboot  # reboot (default) or reset
    missed_polls: 6  # status polls in a row without an answer, 1-20, default 6 (one poll every 1.5 s)
    reset_time: 500ms  # reset only: how long TX is held low, 50 ms - 5 s
```

- `reboot`: reboots the ESP after `missed_polls` unanswered polls.
- `reset`: holds TX low for `reset_time` instead, then polls again; three resets without a status reboot the ESP.
  Needs a `uart` with TX break support, which no ESPHome release has yet (2026.11 refuses `reset`); the uart of
  `github://Bl00d-B0b/esphome@tuya-mcu-recovery-2026.11.3` has it.
