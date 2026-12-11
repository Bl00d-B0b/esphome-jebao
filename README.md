# ESPHome Jebao component

`jebao` is an [ESPHome](https://esphome.io) external component for Jebao aquarium pumps with a Gizwits Wi-Fi board.
ESPHome replaces the Gizwits GAgent firmware on the board and talks to the pump's main board over UART, so the pump
works locally with Home Assistant. Nothing here comes from Jebao documentation; the field layouts are from one device
per model, and other models may use other layouts.

## Use

```yaml
external_components:
  - source: github://Bl00d-B0b/esphome-jebao@main
    components: [jebao]
```

Pin a tag (`@v1.0.0`) for a version that does not change under you. Tested on ESPHome 2026.11.

## Supported devices

| Device | Model key | Link | Status | Docs | Example |
| --- | --- | --- | --- | --- | --- |
| MOW "Smart 2.0" wavemakers (tested: MOW-22M) | `mow` | F5 0A, 9600 | tested | [MOW](docs/devices/mow.md) | [config](examples/jebao-mow.yaml), [program](examples/jebao-mow-program.yaml) |
| MDP "Smart 2.0" DC return pumps (tested: MDP-10000) | `mdp` | F5 0A, 9600 | tested | [MDP](docs/devices/mdp.md) | [config](examples/jebao-mdp.yaml), [program](examples/jebao-mdp-program.yaml) |
| MD-4 smart dosers (built for: MD-4.4, 4 heads) | `md4` | Gizwits serial v4, 115200 | not tested on a device | [MD-4](docs/devices/md4.md) | [config](examples/jebao-md4.yaml) |

## Documentation

- [Configuration](docs/configuration.md): hub options and the entity keys of each model.
- [Wi-Fi board](docs/board.md): pins and the DS1302 RTC.
- [MOW / MDP main board link](docs/link.md): frames, model query, clock, MCU watchdog.
- [Program](docs/program.md): the day schedule of the MOW and MDP pumps.
- Devices: [MOW wavemakers](docs/devices/mow.md), [MDP return pumps](docs/devices/mdp.md),
  [MD-4 doser](docs/devices/md4.md).

## Other devices

Jebao uses the same Gizwits Wi-Fi board in other pumps. Each model has its own status layout. Open a
[new device issue](../../issues/new?template=new-device.md) with a UART capture between the Wi-Fi board and the main
board (9600 or 115200 8N1) and what each field does on the device. Do not post a full flash dump publicly: it holds
the Wi-Fi password and the Gizwits device keys.

## License

Like ESPHome: the C++ code is GPLv3, the Python code MIT. See [LICENSE](LICENSE).
