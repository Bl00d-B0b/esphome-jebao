# ESPHome Jebao component

`jebao` is an [ESPHome](https://esphome.io) external component for Jebao aquarium devices with a Gizwits Wi-Fi
board. ESPHome replaces the Gizwits GAgent firmware on the board and talks to the device's main board over UART, so the
device works locally with Home Assistant.

A device is described in the YAML, as `tuya` datapoints are: the hub takes the layout of the main board's status,
every entity the field it shows and sets. Devices on the Gizwits serial protocol are described the same way, by datapoints. Nothing here comes
from Jebao documentation; the field layouts are from one device per model, and other models may use other layouts.

## Use

```yaml
external_components:
  - source: github://Bl00d-B0b/esphome-jebao@main
    components: [jebao]
```

Pin a tag (`@v1.0.0`) for a version that does not change under you.

## ESPHome version

ESPHome 2026.12.0 or later.

## Supported devices

| Device | Main board protocol | Status | Docs | Example |
| --- | --- | --- | --- | --- |
| MOW "Smart 2.0" wavemakers (tested: MOW-22M) | Jebao serial (F5 frames), 9600 baud | tested | [MOW](docs/devices/mow.md) | [config](examples/jebao-mow.yaml), [program](examples/jebao-mow-program.yaml) |
| MDP "Smart 2.0" DC return pumps (tested: MDP-10000) | Jebao serial (F5 frames), 9600 baud | tested | [MDP](docs/devices/mdp.md) | [config](examples/jebao-mdp.yaml), [program](examples/jebao-mdp-program.yaml) |
| MD-4.4 smart doser (4 heads) | Gizwits serial v4 (FF FF frames), 115200 baud | tested | [MD-4](docs/devices/md4.md) | [config](examples/jebao-md44.yaml) = [base](examples/jebao-md4.yaml) + [channel](examples/jebao-md4-channel.yaml) |
| MD-4.5 smart doser (5 heads) | Gizwits serial v4 (FF FF frames), 115200 baud | untested | [MD-4](docs/devices/md4.md#another-model) | [config](examples/jebao-md45.yaml) = [base](examples/jebao-md4.yaml) + [channel](examples/jebao-md4-channel.yaml) |

The other MDP sizes (MDP-2500 to MDP-20000) report the same Gizwits product key as the MDP-10000, so the MDP config
is the one to try on them; none was tested, see [MDP](docs/devices/mdp.md#other-sizes).

## Documentation

- [Configuration](docs/configuration.md): hub and entity options, and how to describe another device.
- [Wi-Fi board](docs/board.md): pins and the DS1302 RTC.
- [MOW / MDP main board link](docs/link.md): frames, model query, clock, MCU watchdog.
- [Program](docs/program.md): the day schedule of the MOW and the MDP.
- Devices: [MOW wavemakers](docs/devices/mow.md), [MDP return pumps](docs/devices/mdp.md),
  [MD-4 doser](docs/devices/md4.md).
- [Gizwits schemas](docs/schemas/README.md): the datapoint schema of each device and how it maps to the YAML.

## Other devices

Jebao uses the same Gizwits Wi-Fi board in other devices. Each model has its own status layout. A device on the F5 0A
link whose set frame is built like that of the MOW and the MDP needs no code:
[describe its fields](docs/configuration.md#another-device) in the YAML. For anything else open a
[new device issue](../../issues/new?template=new-device.md) with a UART capture between the Wi-Fi board and the main
board (9600 or 115200 8N1) and what each field does on the device. Do not post a full flash dump publicly: it holds
the Wi-Fi password and the Gizwits device keys.

## License

Like ESPHome: the C++ code is GPLv3, the Python code MIT. See [LICENSE](LICENSE).
