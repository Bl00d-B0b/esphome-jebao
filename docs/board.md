# Wi-Fi board

All supported models use the same blue Gizwits Wi-Fi board with a DOIT ESPC3-20-N4 module (ESP32-C3, 4 MB flash).

| GPIO | MOW, MDP | MD-4 |
| --- | --- | --- |
| 21 / 20 | main board UART TX / RX, 9600 8N1 | main board UART TX / RX, 115200 8N1 |
| 6 | Wi-Fi button (also read by the main board) | not used |
| 5 / 7 | LCD Wi-Fi / AP icon lines, active low | not used |
| 1 / 10 / 19 | DS1302 RTC: CE / SCLK / I/O | not used |

GPIO20/21 are the main board link, so the config needs `logger: baud_rate: 0`.

## RTC (DS1302)

The MOW and MDP Wi-Fi board carries a DS1302 clock with a coin cell: CE GPIO1, SCLK GPIO10, I/O GPIO19. Use the
[esphome-component-ds1302](https://github.com/trombik/esphome-component-ds1302) time platform for it. Its `main` does
not build on current ESPHome; the fork
[joaopedros2/esphome-component-ds1302](https://github.com/joaopedros2/esphome-component-ds1302) builds without
warnings (timezone log removed, actions declared synchronous).

```yaml
external_components:
  - source: github://joaopedros2/esphome-component-ds1302@main
    components: [ds1302]

esphome:
  on_boot:
    priority: 600
    then:
      - ds1302.read_time: rtc

time:
  - platform: ds1302
    id: rtc
    cs_pin: GPIO1
    clk_pin: GPIO10
    dio_pin: GPIO19
    update_interval: never
  - platform: sntp
    on_time_sync:
      - ds1302.write_time:
          id: rtc
```

The stock firmware keeps China time (UTC+8) in the chip; the first `ds1302.write_time` replaces it with UTC.
