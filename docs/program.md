# Program (MOW, MDP)

While the main board's program flag (status data 10) is set, it runs the pump on the auto fields (data 11-14:
mode, flow, frequency, wave) instead of the manual ones. With auto mode Feed the pump pauses for `feed_time` (sent as
the auto flow, as stock does); with Stop the auto flow is 0.

Flow and frequency have the same limits everywhere (manual, program slots): flow 30-100 %, frequency 5-100 %.

[examples/jebao-mow-program.yaml](../examples/jebao-mow-program.yaml) adds the program as one package, on its own
Home Assistant device:

```yaml
packages:
  program: !include jebao-mow-program.yaml
```

It holds the `Enabled` switch and a day schedule on the ESP like the stock firmware, which keeps running without
Wi-Fi (time from the DS1302 at boot), plus the main board's program fields, read-only: `Active` (the program
flag), `Mode`, `Flow`, `Frequency` and `Wave` (the auto fields).

```yaml
esphome:
  devices:
    - id: wavemaker_program
      name: Jebao Wavemaker Program
      relation: child  # ESPHome 2026.11+

jebao:
  time_id: sntp_time  # required for program
  program:
    device_id: wavemaker_program  # optional: slot entities on this sub-device
    slot_name: Slot  # default Program
    slots: 6  # 1-48, default 6
```

## Slots

Each slot gets config entities, kept in flash (survive reboots and OTA):

| Entity | Default | Values |
| --- | --- | --- |
| `<slot_name> <n>` | off | on / off |
| `<slot_name> <n> Start`, `<slot_name> <n> Stop` | 00:00 | time of day, minute resolution |
| `<slot_name> <n> Mode` | Classic | Stop, Classic, Sine, Random, Constant, Feed |
| `<slot_name> <n> Flow` | 100 % | 30-100 % |
| `<slot_name> <n> Frequency` | 50 % | 5-100 % |
| `<slot_name> <n> Wave` | Pulse | Pulse, Cross-flow |

## How the schedule runs

- `Enabled` is kept on the ESP (flash), default off. It is not the main board's program flag.
- A slot covers start <= now < stop. Stop before start runs over midnight; start = stop never runs.
- The lowest enabled slot that covers the time wins, as in the stock firmware.
- Enabled and a slot running: one set frame carries the program flag 1 and the slot's mode, flow, frequency and
  wave in the four auto fields. A Feed slot sends `feed_time` as the flow (the pump pauses for that long), a Stop
  slot sends flow 0.
- Enabled and no slot running, or Enabled off: program flag 0, so the pump runs its manual settings and a gap in the
  schedule never stops it (stock sends auto mode Stop there).
- The schedule is checked every second and at once on any slot, time or `Enabled` change. A set is sent when the
  status differs from it, again every 6 s up to 5 times, then a warning is logged.
- With `Enabled` on, nothing is sent while the time is not valid (no NTP sync and no RTC read yet).
- A Stop slot sends auto flow 0, which stops the pump; its frequency and wave are sent too.
- With two linked pumps, run the program on the master: the slave follows its mode and wave, not flow and frequency
  (see [Linkage](devices/mow.md#linkage-master--slave)).

## Example: a reef day

Six slots, no feeding: a day curve with alternating surge at midday and in the afternoon, random reef-crest
turbulence at the peak and a gentle random flow at night. Run on two independent MOW-22M on one end of an 800 l tank,
3 m long, both pumps with the same program.

| Slot | Start | Stop | Mode | Flow | Frequency | Wave |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 07:00 | 10:00 | Sine | 55 % | 40 % | Pulse |
| 2 | 10:00 | 13:00 | Classic | 75 % | 50 % | Cross-flow |
| 3 | 13:00 | 16:00 | Random | 85 % | 60 % | Pulse |
| 4 | 16:00 | 19:00 | Classic | 70 % | 30 % | Cross-flow |
| 5 | 19:00 | 22:00 | Sine | 50 % | 30 % | Pulse |
| 6 | 22:00 | 07:00 | Random | 35 % | 20 % | Pulse |

Slot 6 runs over midnight. Random ignores the frequency. Set the slots and turn on each slot's switch and `Enabled`,
on the device page or once from a Home Assistant script (entity ids of the example package, device
`Jebao Wavemaker Program`):

```yaml
script:
  wavemaker_reef_day:
    sequence:
      - action: time.set_value
        target: {entity_id: time.jebao_wavemaker_program_slot_1_start}
        data: {time: "07:00:00"}
      - action: time.set_value
        target: {entity_id: time.jebao_wavemaker_program_slot_1_stop}
        data: {time: "10:00:00"}
      - action: select.select_option
        target: {entity_id: select.jebao_wavemaker_program_slot_1_mode}
        data: {option: Sine}
      - action: number.set_value
        target: {entity_id: number.jebao_wavemaker_program_slot_1_flow}
        data: {value: 55}
      - action: number.set_value
        target: {entity_id: number.jebao_wavemaker_program_slot_1_frequency}
        data: {value: 40}
      - action: select.select_option
        target: {entity_id: select.jebao_wavemaker_program_slot_1_wave}
        data: {option: Pulse}
      - action: switch.turn_on
        target: {entity_id: switch.jebao_wavemaker_program_slot_1}
      # slots 2-6 the same way
      - action: switch.turn_on
        target: {entity_id: switch.jebao_wavemaker_program_enabled}
```

## MDP

| Entity | Default | Values |
| --- | --- | --- |
| `<slot_name> <n>` | off | on / off |
| `<slot_name> <n> Start`, `<slot_name> <n> Stop` | 00:00 | time of day, minute resolution |
| `<slot_name> <n> Mode` | Auto | Stop, Auto, Feed |
| `<slot_name> <n> Gears` | 66 % | 30-100 % |

`program:` under `jebao:` takes the same options as on the MOW (`slots`, `slot_name`, `device_id`)
and needs `time_id`. Gears is used by Auto only. Slot settings are kept in flash.

- Runs as on the MOW (see [How the schedule runs](#how-the-schedule-runs)); the program flag is TimerON and the
  auto fields are AutoMode and AutoGears (0 for Stop and Feed). The main board then reports the slot's gears as
  `speed` too.
- After a slot the main board keeps the slot's gears as `speed` (the MOW keeps the slot's flow as `flow`).

Example: [examples/jebao-mdp-program.yaml](../examples/jebao-mdp-program.yaml).
