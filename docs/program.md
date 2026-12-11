# Program

While the main board's program flag is set, it runs the pump on its program fields instead of the manual ones. On
the MOW the flag is field 10 and the program fields are 11-14 (mode, flow, frequency, wave). With mode Feed the
pump pauses for the feed time (sent as the flow, as stock does); with Stop the flow is 0.

[examples/jebao-mow-program.yaml](../examples/jebao-mow-program.yaml) adds the program as one package, on its own
Home Assistant device:

```yaml
packages:
  program: !include jebao-mow-program.yaml
```

It holds the `Enabled` switch and a day schedule on the ESP like the stock firmware, which keeps running without
Wi-Fi (time from the DS1302 at boot), plus the main board's program fields, read-only: `Active` (the program
flag), `Mode`, `Flow`, `Frequency` and `Wave`.

```yaml
jebao:
  time_id: sntp_time
  program_field: 10
  program:
    device_id: wavemaker_program
    slot_name: Slot
    slots: 6
    mode:
      field: 11
      initial_option: Classic
      options:
        0: Stop
        1: Classic
        2: Sine
        3: Random
        4: Constant
        5: Feed
    values:
      - name: Flow
        field: 12
        min_value: 30
        max_value: 100
        initial_value: 100
        overrides:
          - mode: Stop
            value: 0
          - mode: Feed
            field: 5
      - name: Wave
        field: 14
        options:
          0: Pulse
          1: Cross-flow
```

## Options

`program:` needs `time_id` and `program_field` on the hub.

- **slots** (*Optional*, int): 1-48, default `6`.
- **slot_name** (*Optional*, string): slot entity names, `<slot_name> <n> Start` and so on; default `Program`.
- **device_id** (*Optional*): put the slot entities on this sub-device.
- **mode** (**Required**): the program mode, a select in every slot.
  - **field** (**Required**, int), **options** (**Required**, value: name).
  - **initial_option** (*Optional*): default the first option.
  - **name** (*Optional*): default `Mode`. Other select options (`icon`) are passed on.
- **values** (*Optional*, list, up to 6): the other fields a slot sets. An entry with `options` is a select, one
  with `min_value` and `max_value` a number; other entity options (`icon`, `unit_of_measurement`) are passed on.
  - **name** (**Required**), **field** (**Required**, int).
  - **options** (value: name) and **initial_option**, or **min_value**, **max_value** and **initial_value**
    (default `min_value`).
  - **overrides** (*Optional*, list): what the field carries in a slot of one mode instead of the slot's setting:
    **mode** (a mode option, once per value) with **value** (a fixed byte) or **field** (the value of that status
    field, not one the program sets).

The Enabled and slot switches restore from flash; `restore_mode` has no effect on them. A slot select is stored as
the position of its option, so keep the order of `options` once slots are set. `program:` needs exactly one
Enabled switch (`switch` with `program:`). The mode and value fields, and the program field, take no other
`switch`, `number` or `select`.

## Slots

Each slot gets config entities, kept in flash (survive reboots and OTA). With the MOW example:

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
- Slot times are local time: the hub's `time_id` with its `timezone`, DST included. A slot starts within a few
  seconds of its start time.
- A slot covers start <= now < stop. Stop before start runs over midnight. Start = stop runs the whole day, as
  stock: 00:00-00:00 is always on. A lower slot still wins while it runs.
- The lowest enabled slot that covers the time wins, as in the stock firmware.
- Enabled and a slot running: one set frame carries the program flag 1 and the slot's mode and values in their
  fields, with the `overrides` of the slot's mode. MOW: a Feed slot sends the feed time as the flow (the pump pauses
  for that long), a Stop slot sends flow 0.
- Every other set frame (a change of flow, feed time and so on) carries the program flag and, while a slot runs,
  the slot's fields too.
- Enabled and no slot running, or Enabled off: program flag 0, so the pump runs on with its manual fields and a gap in
  the schedule never stops it. The main board has set the flow (MOW) or the speed (MDP) to the last slot's value by
  then: set it again for another one. This differs from stock on purpose: stock keeps the flag at 1 there and sends auto
  mode Stop.
- The schedule is checked every second, and on the next loop after a slot setting or `Enabled` changes. A set is
  sent when the status differs from it, again every 6 s up to 5 times, then a warning is logged and it is tried every
  5 min. While the main board does not answer nothing is sent; the slot follows once it does.
- With `Enabled` on, the program sends nothing while the time is not valid (no NTP sync and no RTC read yet). A change
  of another entity carries the program fields as the main board reports them then.
- When the clock is changed (DST, a sync after a wrong RTC time), the slot of the new time runs: skipped minutes do not
  run, repeated ones run again.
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

The program flag is field 6 (TimerON), the mode field 7 (AutoMode) and the one value field 8 (AutoGears), with
`overrides` that send 0 in Stop and Feed slots: gears is used by Auto only. Slot settings are kept in flash.

- Runs as on the MOW (see [How the schedule runs](#how-the-schedule-runs)). The main board then reports the slot's
  gears as the speed (field 3) too, and keeps them after it.

Example: [examples/jebao-mdp-program.yaml](../examples/jebao-mdp-program.yaml).
