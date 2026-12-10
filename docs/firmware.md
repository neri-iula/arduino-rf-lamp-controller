# Firmware internals

The [main sketch](../firmware/lamp_optical/lamp_optical.ino) is a standalone Arduino IDE project. The [light probe](../tools/light_probe/light_probe.ino) is a separate sketch for calibration diagnostics.

## Input and output

- The keypad and the ELEGOO IR digit commands converge on the same preset recall path. With a valid lit reading, a manual recall starts immediately even when the current brightness resembles the target.
- The switch and IR Power share one stored RF code. Both send a single three-frame burst. Each detected switch position change is debounced for 30 ms.
- The 433 MHz receiver uses the external interrupt on `D2`. IRremote uses Timer5 on the Mega. The IR sampling timer pauses around RF transmission and during RF capture so it does not disturb RF pulse timing.
- The controller samples the photoresistor divider on A0 and compares it with the stored band. This is a measurement of light at one physical location rather than lamp state readback.

## Capture and replay

RF teaching listens for 10 seconds. The selected sequence can contain up to 20 steps based on supported rc-switch frames. Closely spaced identical decoded reports extend the previous burst. Between distinct commands, estimated gaps are limited to 65–250 ms. A recorded burst is limited to about 3 seconds of calculated RF transmission, and the sum of burst times in one sequence is limited to about 7 seconds. Frame counts and relative gaps are estimates from the decoded traffic.

The sketch waits 300 ms after the capture, then samples A0 every 25 ms for three seconds. The stored average is rounded, and tolerance is the greater of eight counts or the largest observed deviation plus four counts.

## Optical guard

| State | Behavior |
|---|---|
| Waiting | Require the selected preset's normal light to return before monitoring. Enter on startup, after power toggles, or after sustained unreadable light. |
| Watching | Sample every 15 ms. Three consecutive out-of-band, lit readings can trigger an automatic replay. |
| Playing | Send the saved bursts in order and observe each step's gap. Abort between bursts if the sensor reading becomes unreadable. |
| Checking | Wait 300 ms after the final RF burst and check the light again. A confirmed match returns to watching. One retry is possible. |
| Fault | After two failed attempts, red stays on and automatic sends stop until the user intervenes. |

A quiet interval gates automatic sends. The interval is at least 1,000 ms and increases to twelve times the measured RF transmission duration if that is longer. This explains why a first correction can start quickly and a retry can have a longer `wait=` value. Manual keypad and IR recalls use the immediate recall path.

## EEPROM layout

| Address range | Bytes | Contents |
|---|---:|---|
| 0–139 | 140 | Historical numbered-preset region, reserved for layout compatibility |
| 140–153 | 14 | Learned power command and checksum |
| 154 | 1 | Selected slot and pause setting |
| 155–158 | 4 | Preset format marker |
| 159–162 | 4 | Lit cutoff and its check value |
| 163–2652 | 2,490 | Ten sequence records, 249 bytes each |
| 2653–3071 | 419 | Outside the active storage regions |
| 3072–4091 | 1,020 | Error journal with 51 records of 20 bytes |
| 4092–4095 | 4 | Remainder of the journal allocation |

Numbers below follow the packed little-endian AVR layout for a version-one error record.

| Offset | Field |
|---|---|
| 0–3 | Sequential record number |
| 4–7 | UTC seconds since 2000-01-01 or uptime seconds |
| 8–9 | A0 reading, when applicable |
| 10–13 | Lower and upper target or observed boundaries |
| 14–15 | Fault code and slot |
| 16 | Flags for UTC and first fault after boot |
| 17–18 | CRC-16 with polynomial `0x1021` and initial value `0xFFFF`, covering bytes 0–16 |
| 19 | Completion marker |

Fault entries are queued in RAM. The firmware clears the slot's completion marker, writes the record one ready EEPROM byte per idle loop, writes the marker last, and then advances. At startup it finds the newest intact record by checking markers, checksums, and record numbers. Power loss during a write can lose an in-flight record or the oldest slot being replaced. Other committed slots are recoverable. A readout snapshots the journal and queues whole UART lines when space is available. EEPROM writes and log output pause while teaching or replaying.

A missing RTC, an oscillator-stop flag, or an invalid calendar causes new errors to use uptime. A clock timestamp belongs to the event capture, so later time adjustments leave previous entries as recorded. The optional timekeeping uses the Mega's Wire library with an I²C timeout.
