# Jebao serial protocol

The MOW wavemakers and the MDP return pumps share one link between the Wi-Fi board and the main board: a UART on
GPIO21 (TX) / GPIO20 (RX), 9600 8N1, with a small custom protocol. The dosers use another one, [Gizwits serial
v4](gizwits.md). Each model has its own status layout, given in the YAML: [MOW](devices/mow.md#fields),
[MDP](devices/mdp.md#fields).

- Frame `F5 0A LEN DATA SUM`, `LEN` = bytes from `LEN` to `SUM`, `SUM` = (`LEN` + `DATA`) mod 256, `DATA[0]` = command.
- `01` status poll `01 00`, ESP -> main board every 1.5 s; answered with the status: `01`, the fields
  (`status_fields`: MOW 14, MDP 8) and one unused byte, which may be missing. Error bits 6-7 are dropped.
- `02` set, ESP -> main board: the status block without the error byte (`error_field`) and the unused byte, ending
  in `00`; acked with `02 00`, then a new status. Each time it is the latest status with the changes no status
  shows yet. Sent up to 3 times: again after 1 s without the ack, or 3.5 s after it while the status keeps other
  values; then the change is dropped with a warning. No set frame is sent without a current status (more than 3 polls
  unanswered, 3 sends without an ack, or a link reset) or with a status of another layout: a change is dropped then, and
  the entity goes back to the pump's value.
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
The model text sensor shows `unknown` until then, after that the name as received, or its name in `options`. Answers
with a bad checksum or a non-ASCII name are ignored; NULs and spaces around the name are stripped. An answer that does
not start with `00 01` is shown as received, other bytes as `\xNN`.

## Clock (time frame)

The pump has no clock of its own. With `time_id:` on the hub, the ESP sends the local time with command `04`, as the
stock firmware does:

```
F5 0A 09 04 HH MM SS B1 B2 B3 SUM
```

`HH MM SS` is the local time of `time_id`, binary (not BCD). `clock:` on the hub says which of the three state
bytes carry the Wi-Fi and the API state; the others are `00`.

| Byte | Stock | Here |
| --- | --- | --- |
| `B1` | Wi-Fi: `3` on the router, `2` not (`1` / `0` during SoftAP / BLE setup) | `wifi_byte: 1`, values `3` / `2` |
| `B2` | `1` while an app is connected over BLE | `00` |
| `B3` | `1` while an app is connected | `api_byte: 3`: `1` while an API client (Home Assistant) is connected |

The MOW and the MDP stock firmware fill the bytes alike; the cloud state is not in the frame.

- Sent once the first status has arrived and the time is valid, then every 30 s.
- Repeated up to three times, one second apart, until the main board acks with `04`. The ack is optional: the
  MOW and MDP main boards do not send it.
- Nothing is sent while the time is invalid (no NTP and no RTC read yet).

The stock firmware reads the time straight from the DS1302. Here `time_id` can be any time source; ESPHome time
platforms share the system clock, so with `ds1302.read_time` at boot (see [RTC](board.md#rtc-ds1302)) the SNTP
`time_id` already has the RTC time before the network is up.

## MCU watchdog

Optional, as on Tuya (`mcu_watchdog`); left out, there is no watchdog. Armed after the first status.

```yaml
jebao:
  mcu_watchdog:
    action: reset  # reboot (default) or reset
    missed_polls: 6  # status polls in a row without an answer, 1-20, default 6 (one poll every 1.5 s)
    reset_time: 500ms  # reset only: how long TX is held low, 50 ms - 5 s
```

- `reboot`: reboots the ESP after `missed_polls` unanswered polls. A main board that answers now and then reboots it
  again and again: leave `mcu_watchdog` out to work on such a link.
- `reset`: holds TX low for `reset_time` instead, then polls again; three resets without a status reboot the ESP.
