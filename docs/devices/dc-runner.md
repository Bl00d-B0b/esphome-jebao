# Aqua Medic DC Runner x.3 return pumps

Aqua Medic DC Runner x.3 pumps are Jebao hardware, Gizwits product "DC_Runner" (product key
`00276aa006684c05805c297f60058c3d`).

**Not tested with this component.** Pins, frames and error bits are those
[RafaelKa/ESPHome_Aqua-Medic_DC-Runner_x.3](https://github.com/RafaelKa/ESPHome_Aqua-Medic_DC-Runner_x.3) found on a
DC Runner 3.3. The frames have the length and the first five fields of the [MDP](mdp.md), and the two products have the
same datapoints.

## Wi-Fi board

Jebao v1.4 board with an AI-Thinker ESP-13 module (ESP8266, 4 MB flash), not the [board](../board.md) of the MDP.

| GPIO | Use |
| --- | --- |
| 1 / 3 | main board UART TX / RX, 9600 8N1 |
| 12 | Wi-Fi icon line, active low |

Back up the stock firmware before flashing, and keep the backup private: it holds the Wi-Fi password and the Gizwits
device keys.

## Example

[examples/aqua-medic-dc-runner.yaml](../../examples/aqua-medic-dc-runner.yaml)

## Fields

Frames as on the [Jebao serial link](../jebao-serial.md), `status_fields: 8`, `error_field: 5`, `program_field: 6`.

| Field | Meaning | Entity |
| --- | --- | --- |
| 1 | power | switch Power |
| 2 | feed pause | switch Feed |
| 3 | speed 30-100 % | number Speed |
| 4 | feed time 10-60 min | number Feed Time |
| 5 | error bits, read-only | sensor Error Code, text sensor Error Message |
| 6-8 | not confirmed; TimerON, AutoMode and AutoGears on the MDP | no entity |

- RafaelKa's config sends a Wi-Fi state in field 7 and 71 in field 8. Here field 6 is sent as 0, fields 7 and 8 as the
  main board last reported them.
- No clock frame (`time_id`) and no [program](../program.md) in the example: neither was seen on this pump.

## Errors

The bits have other names than on the [MOW and the MDP](mow.md#errors).

| Bit | Error Code | Display | Error Message |
| --- | --- | --- | --- |
| 0 | 1 | Er01 | Overcurrent |
| 1 | 2 | Er02 | Over-temperature |
| 2 | 4 | Er03 | Dry run |
| 3 | 8 | Er05 | Undervoltage (also when the pump loses power) |
| 4 | 16 | Er04 | Locked rotor (also when the motor is not connected) |

## First test

Check that Speed and Feed Time match the pump before changing anything, then change one value at a time. Please report
the result, with the name the Model entity shows, in an [issue](../../../../issues/new?template=new-device.md).
