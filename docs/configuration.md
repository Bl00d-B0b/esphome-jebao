# Configuration

One `jebao:` hub per pump; `model` picks the main board link. The entities are platforms of the hub (`switch`,
`number`, `select`, `sensor`, `binary_sensor`, `text_sensor`, `event`, `button`): each platform takes one block with
the keys it needs, every key a normal entity config (`name:` and so on). A key of another model is refused.

```yaml
uart:
  tx_pin: GPIO21
  rx_pin: GPIO20
  baud_rate: 9600  # MOW, MDP; MD-4: 115200 and rx_buffer_size: 2048

logger:
  baud_rate: 0  # GPIO20/21 are the main board link

jebao:
  model: mow
  time_id: sntp_time
```

## Hub

- **model** (*Optional*): `mow` (default), `mdp` or `md4`. MD-4 needs `uart` `rx_buffer_size` 1024 or more.
- **time_id** (*Optional*, [time](https://esphome.io/components/time/)): MOW, MDP: the local time for the main board
  ([Clock](link.md#clock-time-frame)); MD-4: answers the MCU's time requests and sets its clock. Required by
  `program`.
- **mcu_watchdog** (*Optional*, MOW and MDP): see [MCU watchdog](link.md#mcu-watchdog). Left out, there is no
  watchdog.
  - **action** (*Optional*): `reboot` (default) or `reset`. `reset` needs a `uart` with TX break support, which no
    ESPHome release has yet.
  - **missed_polls** (*Optional*, int): status polls in a row without an answer, 1-20, default `6`.
  - **reset_time** (*Optional*, time, `reset` only): 50 ms to 5 s, default `500ms`.
- **program** (*Optional*, MOW and MDP): the day schedule on the ESP, see [Program](program.md). `program:` with no
  options takes the defaults. The Enabled and slot switches restore from flash; `restore_mode` has no effect on them.
  - **slots** (*Optional*, int): 1-48, default `6`.
  - **slot_name** (*Optional*, string): slot entity names, `<slot_name> <n> Start` and so on; default `Program`.
  - **device_id** (*Optional*): put the slot entities on this sub-device.
- **channels** (*Optional*, int, MD-4): dosing heads, 1-8, the options of `calibration_channel`; default `4`. Keys
  of higher channels are not refused.

## Entity keys

Each device page lists its keys: [MOW](devices/mow.md), [MDP](devices/mdp.md), [MD-4](devices/md4.md).
