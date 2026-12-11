# MDP "Smart 2.0" DC return pumps (`model: mdp`)

Jebao MDP "Smart 2.0" DC return pumps, Gizwits product "水族泵WIFI_BLE" (aquarium pump Wi-Fi + BLE, product key
`6a5c47b3ea364ecb841b47f5997a1775`, stock GAgent 4.1.4, hw `04D30Q37`). Tested with ESPHome on an MDP-10000, which
reports its model as `DMP-10000`. The field layout comes from the stock firmware of that pump; the field meanings were
checked in the Jebao Aqua app against the Gizwits status.

The [Wi-Fi board](../board.md) is the one of the MOW wavemakers, with the same wiring, and talks to the main board
over the [MOW / MDP link](../link.md) with its own status layout.

## Example

[examples/jebao-mdp.yaml](../../examples/jebao-mdp.yaml) (full device: Wi-Fi button, LCD icons, DS1302 RTC), program
package [examples/jebao-mdp-program.yaml](../../examples/jebao-mdp-program.yaml).

## Hub

```yaml
jebao:
  model: mdp
  time_id: sntp_time  # optional: sends the local time to the main board
  mcu_watchdog:  # optional, see the link doc
    action: reboot
```

## Entities

| Platform | Keys |
| --- | --- |
| `switch` | `power`, `feed` (as on the MOW: on starts the feed pause, the main board turns it off), `program` (needs `program:`) |
| `number` | `speed` (30-100 %), `feed_time` (1-60 min) |
| `binary_sensor` | `timer_on` (TimerON, on while the program runs a slot) |
| `sensor` | `error_code` (the error byte, 0 = no error), `auto_gears` (as the main board reports it; 0 in Stop and Feed slots, kept between slots) |
| `text_sensor` | `model`, `error_message`, `auto_mode` (Stop / Auto / Feed, as the main board reports it; kept between slots) |

Check after the first boot that `error_code` and `speed` have values and `speed` matches the pump before changing
anything.

## Status fields

Status frame `01` + 9 bytes. The set frame `02` is the same block without the error byte and the unused last byte,
ending in `00`, built from the last status.

| Status byte | Set byte | Field |
| --- | --- | --- |
| 1 | 1 | SwitchON |
| 2 | 2 | FeedSwitch: 1 while the feed pause runs; the main board ends it after FeedTime |
| 3 | 3 | Motor_Speed 30-100 % |
| 4 | 4 | FeedTime 1-60 min |
| 5 | - | error bits, as on the MOW (see [Errors](mow.md#errors)); bit 4 seen live with the motor unplugged (LCD `ER04`) |
| 6 | 5 | TimerON (program mode) |
| 7-8 | 6-7 | AutoMode (0 stop, 1 auto, 2 feed), AutoGears |
| 9 | - | unused, always 00 (the stock firmware never reads it); any other value is logged once as a warning. Frames without it (`01` + 8 bytes) are accepted too |

- Without `program:` TimerON is always sent as 0 (program mode with no program runs auto mode Stop, the pump at
  minimum speed); see [Program](../program.md#mdp).

## Behavior

Checked in the app (Gizwits status read over the LAN after each change):

- `power` on/off is SwitchON; `speed` keeps its value while the pump is off.
- `speed` is the app's dial, 30-100 %.
- `feed` pauses the pump for `feed_time` minutes (1-60) and the pump ends the pause itself: with 1 min, the
  switch went off after 62 s. `speed` does not change during the pause, so the switch is the only sign of it.
- Program mode (stock: 48 slots `[start h, start m, end h, end m, mode, gears]` kept and run by the Wi-Fi board) sets
  both `speed` and `auto_gears` to the running slot's speed. With program mode on and no slot, the pump ran auto mode
  Stop at speed 30 and stayed at 30 after program mode went off, until the speed was set again.
- The pump keeps the clock the app sets (stored, it does not count on); the ESP's time frame supplies the time of
  day. The Gizwits `Mode` bit (AP or wireless control) is not on the main board link.
