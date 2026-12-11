# MOW "Smart 2.0" wavemakers (`model: mow`)

Jebao MOW wavemakers with the Gizwits Wi-Fi board (tested on the MOW-22M). The [Wi-Fi board](../board.md) talks to
the main board over the [MOW / MDP link](../link.md). The stock firmware keeps the day schedule ("program" in the
Jebao app) on the Wi-Fi board; see [Program](../program.md).

## Example

[examples/jebao-mow.yaml](../../examples/jebao-mow.yaml) (full device: Wi-Fi button, LCD icons, DS1302 RTC),
program package [examples/jebao-mow-program.yaml](../../examples/jebao-mow-program.yaml).

## Hub

```yaml
jebao:
  model: mow  # default
  time_id: sntp_time  # optional: sends the local time to the main board
  mcu_watchdog:  # optional, see the link doc
    action: reboot
```

## Entities

| Platform | Keys |
| --- | --- |
| `switch` | `power`, `feed` (pump paused for `feed_time`), `program` (Enabled, kept on the ESP; needs `program:`) |
| `select` | `mode` (Classic, Sine, Random, Constant), `wave` (Pulse, Cross-flow), `linkage` (Independent, Master, Slave) |
| `number` | `flow` 30-100 %, `frequency` 5-100 %, `feed_time` 1-60 min |
| `binary_sensor` | `timer_on` (the program flag, on while the program runs a slot) |
| `sensor` | `error_code` (the error byte as the main board reports it, 0 = no error), `auto_flow`, `auto_frequency` (as the main board reports them; kept between slots) |
| `text_sensor` | `model` (the main board's answer, `MOW-22M`; `unknown` until it answers), `error_message` (`OK`, or the meaning of each set error bit: `Locked rotor`), `auto_mode` (Stop, Classic, Sine, Random, Constant, Feed), `auto_wave` (as the main board reports them; kept between slots) |

Check after the first boot that `error_code` and `flow` have values and match the pump before changing anything.

## Status fields

Status frame `01` + 15 bytes. The set frame `02` is the same block without the error byte (fields after it move
down by one), without the unused last byte, ending in `00`.

| Status byte | Set byte | Field | Entity |
| --- | --- | --- | --- |
| 1 | 1 | power | `power` |
| 2 | 2 | mode (0 Classic, 1 Sine, 2 Random, 3 Constant) | `mode` |
| 3 | 3 | flow 30-100 % | `flow` |
| 4 | 4 | frequency 5-100 % | `frequency` |
| 5 | 5 | feed time 1-60 min | `feed_time` |
| 6 | 6 | linkage (0 Independent, 1 Master, 2 Slave) | `linkage` |
| 7 | 7 | wave (0 Pulse, 1 Cross-flow) | `wave` |
| 8 | - | error bits 0-5 | `error_code`, `error_message` |
| 9 | 8 | feed: 1 while the pause runs | `feed` |
| 10 | 9 | program flag | `timer_on` |
| 11-14 | 10-13 | auto mode (0 Stop, 1-4 as `mode`, 5 Feed), flow, frequency, wave (the running program slot) | `auto_mode`, `auto_flow`, `auto_frequency`, `auto_wave` |
| 15 | - | unused, always 00 | |

## Errors

`error_code` shows the error byte as a number (0 = no error); `error_message` shows `OK` or the meaning of each set
bit: 1 Overcurrent, 2 Overvoltage, 4 Over-temperature, 8 Undervoltage, 16 Locked rotor (LCD `ER04`), 32 No load.
Bits 3 and 4 are seen live; the others follow the stock app's fault list and are unconfirmed. Bits 6-7 are not used.

## Modes

The app shows frequency only in Classic and Sine and wave only in Classic. The component sends every change in any
mode and the main board decides. Feed pauses the pump in any mode.

## Feed

`feed` pauses the pump for `feed_time` minutes (1-60). The main board times the pause and turns `feed` off by itself;
the ESP only sends the start.

| Status byte | Set byte | Entity | Meaning |
| --- | --- | --- | --- |
| 5 | 5 | `feed_time` | pause length in minutes |
| 9 | 8 | `feed` | 1 while the pause runs |

- Tested on a MOW-22M (linkage Independent): `feed_time` 1 ended after 60.8 s, 2 after 121.1 s (to the 1.5 s poll).
- No time left is reported: during the pause every status frame is the same apart from the feed byte, so a countdown
  has to be computed from the start time and `feed_time`.
- `feed_time` is also the length of a program Feed slot (sent as the auto flow, see [Program](../program.md)).
- Not tested: turning `feed` off before the time is up, and whether a feed on the master reaches a linked slave.

## Linkage (master / slave)

Set with the `linkage` select: one pump Master, the other Slave. Tested on two MOW-22M:

- Mode and wave changes on the master reach the slave within 1-2 s, also the mode the master's program sets.
- Flow and frequency are not synced: each pump keeps its own values.
- A flow change on the slave does not reach the master.

So run the program on the master only, and set flow and frequency on each pump.
