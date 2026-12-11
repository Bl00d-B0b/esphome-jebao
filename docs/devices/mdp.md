# MDP "Smart 2.0" DC return pumps

Jebao MDP "Smart 2.0" DC return pumps, Gizwits product "水族泵WIFI_BLE" (aquarium pump Wi-Fi + BLE, product key
`6a5c47b3ea364ecb841b47f5997a1775`, stock GAgent 4.1.4, hw `04D30Q37`). Tested on the MDP-10000, which reports its
model as `DMP-10000`.

The [Wi-Fi board](../board.md) is the one of the MOW wavemakers, with the same wiring, and talks to the main board
over the [Jebao serial link](../jebao-serial.md) with its own status layout.

## Other sizes

The product key names the pump family, not a size. An MDP-5000 reports the same key
([jebao_aqua-homeassistant issue 52](https://github.com/chrisc123/jebao_aqua-homeassistant/issues/52)), and
[homeassistant-jebao](https://github.com/jrigling/homeassistant-jebao) lists the MDP-2500, MDP-3500, MDP-5000,
MDP-15000 and MDP-20000 as one family with the same key and datapoints. Four more Gizwits products have the same
[schema](../schemas/README.md), datapoint for datapoint: `00276aa0...` ([DC_Runner](dc-runner.md)), `02039876...`, `35abf13f...` and
`954b3e52...`.

- The config holds no product key: the main board link does not carry it. The main board reports its own model name
  (Model entity), `DMP-10000` on the MDP-10000.
- The example is the config to try on another size. Only the MDP-10000 was tested: the schema describes the cloud
  side, and whether the main board link of another size is the same is not confirmed.

## Example

[examples/jebao-mdp.yaml](../../examples/jebao-mdp.yaml) (full device: Wi-Fi button, LCD icons, DS1302 RTC), program
package [examples/jebao-mdp-program.yaml](../../examples/jebao-mdp-program.yaml).

## Hub

```yaml
jebao:
  status_fields: 8
  error_field: 5
  program_field: 6
  time_id: sntp_time  # optional: sends the local time to the main board
  clock:
    wifi_byte: 1
    api_byte: 3
  mcu_watchdog:  # optional, see the link doc
    action: reboot
```

## Fields

Status frame `01` + 9 bytes: 8 fields and an unused byte (always 00; frames without it are accepted too). The set
frame `02` is the same block without the error byte and the unused byte, ending in `00`. Entities are the ones of the
example.

| Field | Meaning | Entity |
| --- | --- | --- |
| 1 | SwitchON | switch Power |
| 2 | FeedSwitch: 1 while the feed pause runs; the main board ends it after FeedTime | switch Feed |
| 3 | Motor_Speed 30-100 % | number Speed |
| 4 | FeedTime 1-60 min | number Feed Time |
| 5 | error bits, read-only, as on the MOW (see [Errors](mow.md#errors)) | sensor Error Code, text sensor Error Message |
| 6 | TimerON (program mode) | binary sensor Active (program package) |
| 7 | AutoMode: 0 Stop, 1 Auto, 2 Feed | program slots, text sensor Mode |
| 8 | AutoGears | program slots, sensor Gears |

- `program_field: 6` without `program:` sends TimerON as 0 in every set frame (program mode with no program runs
  auto mode Stop, the pump at minimum speed); see [Program](../program.md#mdp).
- The main board calls itself `DMP-10000`; the `options` of the Model text sensor show it as `MDP-10000`.

Check after the first boot that Error Code and Speed have values and Speed matches the pump before changing
anything.

## Behavior

- Power on/off is SwitchON; Speed keeps its value while the pump is off.
- Speed is the app's dial, 30-100 %.
- Feed pauses the pump for Feed Time minutes (1-60); the main board ends the pause itself and turns the switch
  off. Speed does not change during the pause, so the switch is the only sign of it.
- Program mode sets both Motor_Speed and AutoGears to the running slot's speed. With program mode on and no slot,
  the pump runs auto mode Stop at speed 30 and stays at 30 after program mode goes off, until the speed is set again.
- The main board has no running clock; the ESP's time frame supplies the time of day.
