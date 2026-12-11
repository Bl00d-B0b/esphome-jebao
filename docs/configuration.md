# Configuration

One `jebao:` hub per device. A device on the [F5 0A link](jebao-serial.md) is described in the YAML, as `tuya`
datapoints are: the hub takes the layout of the main board's status, every entity the `field` it shows and sets. The
examples hold the tested descriptions of the [MOW](devices/mow.md) and the [MDP](devices/mdp.md). The MD-4 doser
speaks the Gizwits serial protocol and is described by datapoints, see [MD-4](devices/md4.md).

## Fields

A field is the index of a data byte in the status frame: field 1 is the first byte after the command byte `01`.
Entity states follow the status. To change a field the hub sends the whole last status back as a set frame with
that field changed, so `status_fields` and `error_field` have to match the main board: with a wrong layout a set
frame carries values in the wrong places.

```yaml
uart:
  tx_pin: GPIO21
  rx_pin: GPIO20
  baud_rate: 9600

logger:
  baud_rate: 0  # GPIO20/21 are the main board link

jebao:
  status_fields: 14
  error_field: 8

switch:
  - platform: jebao
    name: Power
    field: 1

number:
  - platform: jebao
    name: Flow
    field: 3
    min_value: 30
    max_value: 100
```

## Hub

- **status_fields** (**Required**, int): fields in a status, 1-30. One more byte may follow them; it is unused
  (always `00`; with another value the layout is wrong: an error is logged once and changes are blocked).
- **error_field** (*Optional*, int): the error byte. It is read-only: the set frame is the status without it. Its
  bits 6-7 are dropped.
- **program_field** (*Optional*, int): the main board's program flag. Every set frame sends it as 0 unless
  `program` is configured, which then sets it. Required by `program`.
- **time_id** (*Optional*, [time](https://esphome.io/components/time/)): the local time for the main board
  ([Clock](jebao-serial.md#clock-time-frame)). Required by `program`.
- **clock** (*Optional*): the three state bytes of the time frame; needs `wifi_byte` or `api_byte`. Left out, they
  are `00`.
  - **wifi_byte** (*Optional*, int): 1-3, the byte with the Wi-Fi state.
  - **wifi_connected**, **wifi_disconnected** (*Optional*, int): its values, default `3` and `2`.
  - **api_byte** (*Optional*, int): 1-3, the byte that tells whether an API client (Home Assistant) is connected.
  - **api_connected**, **api_disconnected** (*Optional*, int): its values, default `1` and `0`.
- **mcu_watchdog** (*Optional*): see [MCU watchdog](jebao-serial.md#mcu-watchdog). Left out, there is no watchdog.
  - **action** (*Optional*): `reboot` (default) or `reset`.
  - **missed_polls** (*Optional*, int): status polls in a row without an answer, 1-20, default `6`.
  - **reset_time** (*Optional*, time, `reset` only): 50 ms to 5 s, default `500ms`.
- **program** (*Optional*): the day schedule on the ESP, see [Program](program.md).

## Entities

One list entry per entity, with `field` and the options of the ESPHome platform (`name`, `icon`,
`unit_of_measurement`, `entity_category`, `device_id` and so on). A field above `status_fields` is refused. A
field takes one `switch`, `number` or `select`, and none on the error field, the program field or a field the
program sets; any number of read-only entities can show a field. The `uart` has to be 9600 8N1.

| Platform | Options | State and command |
| --- | --- | --- |
| `switch` | `field` | on while the field is not 0; sends 1 / 0. Never sends a restored state at boot |
| `number` | `field`, `min_value`, `max_value`, `step` (default 1) | the byte, 0-255 |
| `select` | `field`, `options` (value: name) | the option of the field's value; a value without an option leaves the state as it is |
| `sensor` | `field` | the byte |
| `binary_sensor` | `field`, `bitmask` (default `0xFF`) | on while a bit of the mask is set |
| `text_sensor` | `field` and `options` (value: name) | the option name; a value without an option as its number |
| `text_sensor` | `field` and `bits` (bit 0-7: name) | `OK`, or the names of the set bits (`Undervoltage, Locked rotor`) |

Two entries have no field:

```yaml
text_sensor:
  # the model the main board reports, unknown until it answers; options (reported: shown) can rename it
  - platform: jebao
    model:
      name: Model

switch:
  # runs the program slots; needs program: on the hub
  - platform: jebao
    program:
      name: Enabled
```

## Another device

The component fits a device whose main board works as the MOW and MDP do:

- frames `F5 0A LEN DATA SUM` at 9600 8N1, status poll `01 00`, status `01` + the fields;
- the set frame is `02`, the status fields in the same order without at most one read-only byte (the error
  field), then `00`;
- every setting is a whole byte, a switch 1 / 0;
- only bits 0-5 of the error field are reported.

A device that differs in one of these needs a change in the component.

1. Flash a config with the hub only, `status_fields` as a guess and the logger at `VERBOSE`. The log shows every
   frame (`RX 01 ...`); a status of another length is logged as `Unknown frame`.
2. Compare the status with a set frame of the stock firmware (`02 ...`, from a UART capture): it ends in `00` and
   leaves out the error field. `status_fields` is the number of bytes of the set frame less its `02` and `00`,
   plus one for the error field. A last status byte that is `00` is not proof that it is unused: with
   `status_fields` one too low or too high such a status still passes, and set frames are wrong.
3. Add `sensor` entries and change one setting at a time on the device to find the fields. A sensor never sends.
4. Add writable entities one at a time and check the device after each change.

Open a [new device issue](../../../issues/new?template=new-device.md) with the description that works, so the
example can be added.
