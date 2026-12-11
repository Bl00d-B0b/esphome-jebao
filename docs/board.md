# Wi-Fi board

The MOW, the MDP and the MD-4 use the same blue Gizwits Wi-Fi board with a DOIT ESPC3-20-N4 module (ESP32-C3, 4 MB
flash).

| GPIO | MOW, MDP | MD-4 |
| --- | --- | --- |
| 21 / 20 | main board UART TX / RX, 9600 8N1 | main board UART TX / RX, 115200 8N1 |
| 6 | Wi-Fi button (also read by the main board) | not used |
| 5 / 7 | LCD Wi-Fi / AP icon lines, active low | not used |
| 1 / 10 / 19 | DS1302 RTC: CE / SCLK / I/O | not used |

The Aqua Medic DC Runner has an older board with an ESP8266, see [DC Runner](devices/dc-runner.md#wi-fi-board).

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

The stock firmware keeps China time (UTC+8) in the chip; the first `ds1302.write_time` replaces it with UTC. Until then
the time is 8 hours ahead: let a new device sync once (log line `Write ...`) before turning its program on.

How the time flows:

- Boot: `ds1302.read_time` sets the system clock from the chip, so the time is valid before the network is up and
  without internet.
- Every SNTP sync: `ds1302.write_time` writes the chip. It holds UTC, so it has no time zone and no DST change.
- The `timezone` of the SNTP platform turns it into local time; left out, it is that of the computer that builds the
  firmware. The [clock frame](jebao-serial.md#clock-time-frame) and the [program](program.md) slots use that local
  time, DST included.

A sync in the log, with `timezone: Europe/Vilnius` in winter (UTC+2):

```
[C][time:049]: Timezone: UTC+2:00 (DST UTC+3:00)
[D][sntp:099]: Synchronized time: 2026-12-14 17:46:57
[D][ds1302:162]: Write 15:46:57 2026-12-14  CH:OFF RS:1 DS:ON TCS:2
```
