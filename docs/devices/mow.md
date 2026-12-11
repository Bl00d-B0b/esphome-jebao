# MOW "Smart 2.0" wavemakers

Jebao MOW wavemakers with the Gizwits Wi-Fi board (tested on the MOW-22M). The [Wi-Fi board](../board.md) talks to the
main board over the [Jebao serial link](../jebao-serial.md). The stock firmware keeps the day schedule ("program" in
the Jebao app) on the Wi-Fi board; see [Program](../program.md).

## Example

[examples/jebao-mow.yaml](../../examples/jebao-mow.yaml) (full device: Wi-Fi button, LCD icons, DS1302 RTC),
program package [examples/jebao-mow-program.yaml](../../examples/jebao-mow-program.yaml).

## Hub

```yaml
jebao:
  status_fields: 14
  error_field: 8
  program_field: 10
  time_id: sntp_time  # optional: sends the local time to the main board
  clock:
    wifi_byte: 1
    api_byte: 3
  mcu_watchdog:  # optional, see the link doc
    action: reboot
```

## Fields

Status frame `01` + 15 bytes: 14 fields and an unused byte. The set frame `02` is the same block without the error
byte and the unused byte, ending in `00`. Entities are the ones of the example.

| Field | Meaning | Entity |
| --- | --- | --- |
| 1 | power | switch Power |
| 2 | mode: 0 Classic, 1 Sine, 2 Random, 3 Constant | select Mode |
| 3 | flow 30-100 % (the pump does not run below 30) | number Flow |
| 4 | frequency 5-100 % (lower values are ignored) | number Frequency |
| 5 | feed time 1-60 min | number Feed Time |
| 6 | linkage: 0 Independent, 1 Master, 2 Slave | select Linkage |
| 7 | wave: 0 Pulse, 1 Cross-flow | select Wave |
| 8 | error bits 0-5, read-only | sensor Error Code, text sensor Error Message |
| 9 | feed: 1 while the pause runs | switch Feed |
| 10 | program flag | binary sensor Active (program package) |
| 11 | auto mode: 0 Stop, 1-4 as mode + 1, 5 Feed | program slots, text sensor Mode |
| 12 | auto flow | program slots, sensor Flow |
| 13 | auto frequency | program slots, sensor Frequency |
| 14 | auto wave | program slots, text sensor Wave |

Fields 11-14 are the running program slot; the main board keeps them between slots. Without the program package
`program_field: 10` sends the program flag as 0 in every set frame, so a program left by the stock firmware ends with
the first change. The model text sensor shows the main board's answer (`MOW-22M`), `unknown` until it answers.

Check after the first boot that Error Code and Flow have values and match the pump before changing anything.

## Errors

Error Code is the error byte as a number, 0 = no error. Error Message is `OK` or the names of the set bits. Several
errors at once add up: 24 = Undervoltage, Locked rotor.

| Bit | Error Code | Error Message |
|---|---|---|
| 0 | 1 | Overcurrent |
| 1 | 2 | Overvoltage |
| 2 | 4 | Over-temperature |
| 3 | 8 | Undervoltage |
| 4 | 16 | Locked rotor |
| 5 | 32 | No load |

The names come from the `bits` option of the text sensor.

## Modes

The app shows frequency only in Classic and Sine and wave only in Classic. The component sends every change in any
mode and the main board decides. Feed pauses the pump in any mode.

## Feed

Feed (field 9) pauses the pump for Feed Time (field 5) minutes, 1-60. The main board times the pause and turns
Feed off by itself; the ESP only sends the start.

- No time left is reported: during the pause every status frame is the same apart from the feed byte, so a countdown
  has to be computed from the start time and Feed Time.
- Feed Time is also the length of a program Feed slot (sent as the auto flow, see [Program](../program.md)): the
  program's Flow sensor shows these minutes then, not a flow.

## Linkage (master / slave)

Set with the Linkage select: one pump Master, the other Slave.

- Mode and wave changes on the master reach the slave within 1-2 s, also the mode the master's program sets.
- Flow and frequency are not synced: each pump keeps its own values.
- A flow change on the slave does not reach the master.

So run the program on the master only, and set flow and frequency on each pump.
