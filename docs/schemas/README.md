# Gizwits schemas

The Gizwits datapoint schema of each supported device, as served by
`https://api.gizwits.com/app/datapoint?product_key=<key>`, and how its datapoints map to the YAML.

| Device | Product key | Datapoints |
| --- | --- | --- |
| [MD-4.4 doser](#md-44-doser) | `1aa33c38ba9d4b78a9e7796705b2fad7` | 42 |
| [MD-4.5 doser](#md-45-doser) | `5ab6019f2dbb4ae7a42b48d2b8ce0530` | 42 |
| [MDP return pump](#mdp-return-pump) | `6a5c47b3ea364ecb841b47f5997a1775` | 66 |
| [MOW wavemaker](#mow-wavemaker) | `54114ccdac1e41c0bb17e222887c07ba` | 71 |

A schema describes the cloud datapoints. On a Gizwits serial device (FF FF frames) it is also the layout of the
status; on an F5 0A device it is not. For another model, confirm the layout with a UART capture.

## MD-4.4 doser

Product key `1aa33c38ba9d4b78a9e7796705b2fad7`, [schema](1aa33c38ba9d4b78a9e7796705b2fad7.json). The main board link
carries this layout as it is, so the YAML of [the MD-4 base](../../examples/jebao-md4.yaml) and its [channel
package](../../examples/jebao-md4-channel.yaml) uses the schema's numbers (the channel package computes them from the
head number `n`): `bit` is the bit offset, `attribute` the id and `byte` the byte offset. Hub: `status_bytes: 792`,
`writable_bytes: 789`, `writable_attributes: 39`, `bit_bytes: 3`.

| Id | Datapoint | YAML | Entity |
| --- | --- | --- | --- |
| 0 | switch | `bit: 0` | switch Power |
| 1-4 | channe1 .. channe4 | `bit: 1-4` | switches Channel 1-4 |
| 5-8 | channe5 .. channe8 | `bit: 5-8` | heads 5-8, no entity |
| 9-12 | Timer1ON .. Timer4ON | `bit: 9-12` | switch Enabled of the program of channel 1-4 |
| 13-16 | Timer5ON .. Timer8ON | `bit: 13-16` | heads 5-8, no entity |
| 17 | CALSW | `bit: 17` | switch Calibration Run |
| 18 | CALSet | `bit: 18`, `width: 3` | select Calibration Channel (options 0-3 of 8) |
| 19 | channelTTL | byte 3 | number of heads (1-8), no entity |
| 20-23 | IntervalT1 .. IntervalT4 | `attribute: 20-23`, `byte: 4-7` | number Interval of the program of channel 1-4, 0-30 days |
| 24-27 | IntervalT5 .. IntervalT8 | byte 8 .. | heads 5-8, no entity |
| 28 | Calib1 | `attribute: 28`, `byte: 12` | number Calibration Volume, 10-100 mL |
| 29-32 | CH1SWTime .. CH4SWTime | `schedules:` `attribute: 29-32`, `byte: 13, 109, 205, 301` | slots of the program of channel 1-4 |
| 33-36 | CH5SWTime .. CH8SWTime | byte 397, 96 bytes .. | heads 5-8, no entity |
| 37, 38 | YMDData, HMSData | `mcu_clock:` `date` 37 / 781, `time` 38 / 785 | `jebao.sync_clock` |
| 39 | time1 | `byte: 789` | sensor Calibration Duration |
| 40 | OpenCircuit | `byte: 790`, bit 0 | sensor Error Code, text sensor Error Message |
| 41 | Fault_UART | byte 791 bit 0 | no entity |

## MD-4.5 doser

Product key `5ab6019f2dbb4ae7a42b48d2b8ce0530`, [schema](5ab6019f2dbb4ae7a42b48d2b8ce0530.json). The datapoints are
those of the MD-4.4, so the table above applies, with head 5 in use. Not tested on a device; see [Another
model](../devices/md4.md#another-model).

## MDP return pump

Product key `6a5c47b3ea364ecb841b47f5997a1775`, [schema](6a5c47b3ea364ecb841b47f5997a1775.json). The main board link
does not carry this layout: the Wi-Fi board translates each datapoint to a field of the [F5 0A
frames](../jebao-serial.md). Fields and entities as in [MDP](../devices/mdp.md).

| Id | Datapoint | Field | Entity |
| --- | --- | --- | --- |
| 0 | SwitchON | 1 | switch Power |
| 1 | Mode | - | AP or wireless control; not on the link |
| 2 | FeedSwitch | 2 | switch Feed |
| 3 | TimerON | 6 | binary sensor Active (program package) |
| 4 | AutoMode | 7 | program slots, text sensor Mode |
| 5 | Motor_Speed | 3 | number Speed |
| 6 | FeedTime | 4 | number Feed Time |
| 7 | AutoGears | 8 | program slots, sensor Gears |
| 8 | AutoFeedTime | - | not on the link |
| 9 | YMDData | - | not on the link; the [time frame](../jebao-serial.md#clock-time-frame) carries the time |
| 10 | HMSData | - | not on the link; the [time frame](../jebao-serial.md#clock-time-frame) carries the time |
| 11-58 | AutoTime00 .. AutoTime47 | - | 48 slots kept on the Wi-Fi board; here the [program](../program.md) |
| 59-64 | Fault_Overcurrent .. Fault_no_liveload | 5 | sensor Error Code, text sensor Error Message |
| 65 | Fault_UART | - | set by the Wi-Fi board, not on the link |

## MOW wavemaker

Product key `54114ccdac1e41c0bb17e222887c07ba`, [schema](54114ccdac1e41c0bb17e222887c07ba.json). As on the MDP, the
Wi-Fi board translates each datapoint to a field of the [F5 0A frames](../jebao-serial.md). Fields and entities as in
[MOW](../devices/mow.md).

| Id | Datapoint | Field | Entity |
| --- | --- | --- | --- |
| 0 | SwitchON | 1 | switch Power |
| 1 | PulseTide | 7 | select Wave |
| 2 | FeedSwitch | 9 | switch Feed |
| 3 | TimerON | 10 | binary sensor Active (program package) |
| 4 | AutoPulseTide | 14 | program slots, text sensor Wave |
| 5 | Mode | 2 | select Mode |
| 6 | Linkage | 6 | select Linkage |
| 7 | AutoMode | 11 | program slots, text sensor Mode |
| 8 | Flow | 3 | number Flow |
| 9 | Frequency | 4 | number Frequency |
| 10 | FeedTime | 5 | number Feed Time |
| 11 | AutoFlow | 12 | program slots, sensor Flow |
| 12 | AutoFreq | 13 | program slots, sensor Frequency |
| 13 | AutoFeedTime | - | not on the link |
| 14-61 | AutoTime00 .. AutoTime47 | - | 48 slots kept on the Wi-Fi board; here the [program](../program.md) |
| 62 | YMDData | - | not on the link; the [time frame](../jebao-serial.md#clock-time-frame) carries the time |
| 63 | HMSData | - | not on the link; the [time frame](../jebao-serial.md#clock-time-frame) carries the time |
| 64-69 | Fault_Overcurrent .. Fault_no_liveload | 8 | sensor Error Code, text sensor Error Message |
| 70 | Fault_UART | - | set by the Wi-Fi board, not on the link |
