# ESPHome Jebao component

`jebao` is an [ESPHome](https://esphome.io) external component for Jebao aquarium devices with a Gizwits Wi-Fi
board. ESPHome replaces the Gizwits GAgent firmware on the board and talks to the device's main board over UART, so the
device works locally with Home Assistant.

A device is described in the YAML, as `tuya` datapoints are: the hub takes the layout of the main board's status,
every entity the field it shows and sets. Devices with another protocol have their own `model`. Nothing here comes
from Jebao documentation; the field layouts are from one device per model, and other models may use other layouts.

## Use

```yaml
external_components:
  - source: github://Bl00d-B0b/esphome-jebao@main
    components: [jebao]
```

Pin a tag (`@v1.0.0`) for a version that does not change under you.

## ESPHome version

| ESPHome | Support |
| --- | --- |
| 2026.12.0 and later | everything |
| 2026.11.x | everything except `mcu_watchdog` with `action: reset` |
| older | not supported |

## Supported devices

| Device | Described by | Link | Status | Docs | Example |
| --- | --- | --- | --- | --- | --- |
| MOW "Smart 2.0" wavemakers (tested: MOW-22M) | fields in the YAML | F5 0A, 9600 | tested | [MOW](docs/devices/mow.md) | [config](examples/jebao-mow.yaml), [program](examples/jebao-mow-program.yaml) |
| MDP "Smart 2.0" DC return pumps (tested: MDP-10000) | fields in the YAML | F5 0A, 9600 | tested | [MDP](docs/devices/mdp.md) | [config](examples/jebao-mdp.yaml), [program](examples/jebao-mdp-program.yaml) |
| MD-4 smart dosers (built for: MD-4.4, 4 heads) | `model: md4` | Gizwits serial v4, 115200 | not tested on a device | [MD-4](docs/devices/md4.md) | [config](examples/jebao-md4.yaml) |

## Documentation

- [Configuration](docs/configuration.md): hub and entity options, and how to describe another device.
- [Wi-Fi board](docs/board.md): pins and the DS1302 RTC.
- [MOW / MDP main board link](docs/link.md): frames, model query, clock, MCU watchdog.
- [Program](docs/program.md): the day schedule of the MOW and the MDP.
- Devices: [MOW wavemakers](docs/devices/mow.md), [MDP return pumps](docs/devices/mdp.md),
  [MD-4 doser](docs/devices/md4.md).

## Other devices

Jebao uses the same Gizwits Wi-Fi board in other devices. Each model has its own status layout. A device on the F5 0A
link whose set frame is built like that of the MOW and the MDP needs no code:
[describe its fields](docs/configuration.md#another-device) in the YAML. For anything else open a
[new device issue](../../issues/new?template=new-device.md) with a UART capture between the Wi-Fi board and the main
board (9600 or 115200 8N1) and what each field does on the device. Do not post a full flash dump publicly: it holds
the Wi-Fi password and the Gizwits device keys.

## License

Like ESPHome: the C++ code is GPLv3, the Python code MIT. See [LICENSE](LICENSE).
