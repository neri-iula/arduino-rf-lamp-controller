# Wiring and parts

The Mega, radio modules, keypad, indicators, and sensors form a separate 5 V controller. The floor lamp stays connected through its original supply. Its lamp electronics have no wired connection to the Arduino.

Disconnect power from the Mega before changing connections. Join the breadboard ground rails to Mega `GND` and use the Mega's `5V` supply for the modules. If a board has a split power rail, link the sections you use. Follow the markings on each module.

## Parts

| Part | Quantity | Notes |
|---|---:|---|
| Arduino Mega 2560 | 1 | ELEGOO Mega 2560 R3 or equivalent |
| 433.92 MHz ASK/OOK RF receiver and transmitter | 1 pair | The build used a simple 5 V receiver and an FS1000A transmitter |
| 4×4 membrane keypad | 1 | Eight row and column contacts |
| Maintained toggle switch | 1 | The build uses a covered cockpit-style switch |
| ELEGOO IR receiver module and remote | 1 each | IR number keys use the published ELEGOO codes |
| Photoresistor | 1 | Fixed against one part of the lamp diffuser |
| Green, yellow, blue, and red LEDs | 1 each | Optional external indicators |
| 330 Ω resistors | 4 | One in series with each external LED |
| 10 kΩ resistors | 2 | One for TX DATA and one for the photoresistor divider |
| Breadboards and jumpers | As needed | Shared 5 V and ground rails |
| DS3231 RTC module | 1 optional | Adds UTC timestamps to stored errors |
| 100 nF ceramic capacitor | 1 optional | Can filter brief spikes on a long photoresistor connection |

## Wiring diagram

[Open the wiring image at full size](cirkit/wiring.png) · [Open the pin-level schematic](wiring.svg)

### Open the editable diagram

1. Download [lamp-controller.ckt](cirkit/lamp-controller.ckt).
2. Open [Cirkit Designer](https://app.cirkitdesigner.com/project) and start with a blank canvas.
3. Choose **File → Import → Import Local Cirkit File → Open As New File** and select the downloaded file.
4. Click **Fit Screen To Bounds** in the top toolbar if the diagram is cropped. Use **File → Save Local Copy** to keep an edited copy.

The import works in the browser without signing in. The file includes both RF modules, the IR receiver, the guarded switch, the bare photoresistor, and the optional clock and capacitor. The four-pin receiver and guarded switch use custom drawings with editable connectors. The circuit is a physical wiring reference.

The diagram uses the breadboard's right-hand rails to distribute 5 V and ground. Place resistors and signal joints on separate strips as needed for your physical layout. Use the printed labels on the modules to confirm connector order. The earlier [Wokwi layout](wokwi/diagram.json) is also available.

## Pin-to-pin connections

| Part | Part pin or connection | Arduino Mega destination |
|---|---|---|
| RF receiver | `DATA` | `D2` |
| RF receiver | `VCC`, `GND` | `5V`, `GND` |
| RF transmitter | `DATA` | `D10` |
| RF transmitter | `VCC`, `GND` | `5V`, `GND` |
| TX pull-down resistor | 10 kΩ between the transmitter's DATA node and ground | `D10`/TX DATA node to `GND` |
| Cockpit switch | One switching contact, usually COM on an SPDT switch | `D4` |
| Cockpit switch | Other switching contact, usually NO | `GND` |
| Yellow LED | 330 Ω in series with LED anode | `D6`, cathode to `GND` |
| Blue LED | 330 Ω in series with LED anode | `D7`, cathode to `GND` |
| Red LED | 330 Ω in series with LED anode | `D8`, cathode to `GND` |
| Green LED | 330 Ω in series with LED anode | `D13`, cathode to `GND` |
| IR receiver | Signal `S` or `OUT` | `D11` |
| IR receiver | Supply, ground `-` | `5V`, `GND` |
| Photoresistor | Either leg | `5V` |
| Photoresistor | Other leg | `A0` sense node on breadboard |
| Photoresistor resistor | 10 kΩ between sense node and ground | `A0` node to `GND` |
| Ceramic capacitor, optional | 100 nF across the sense node and ground | `A0` node to `GND` |
| Keypad | `R1`, `R2`, `R3`, `R4` | `D22`, `D24`, `D26`, `D28` |
| Keypad | `C1`, `C2`, `C3`, `C4` | `D30`, `D32`, `D34`, `D36` |
| DS3231, optional | `SDA`, `SCL` | `D20/SDA`, `D21/SCL` |
| DS3231, optional | `VCC`, `GND` | `5V`, `GND` on the kit module |

### RF DATA and ground

Put the transmitter's DATA pin and the jumper to `D10` on the same connected breadboard strip. Put one end of the 10 kΩ pull-down in that strip and the other end in a ground strip. This gives DATA a low path when the Arduino output is idle or high-impedance. The transmitter's **GND pin** also connects directly to the ground rail. Keep the receiver's DATA strip separate.

Check the physical pin labels because the order varies between modules. On receiver boards with two labeled DATA pins, use one. Use the module's `ANT` pad for any antenna specified by its vendor. The project receiver had short range during learning, so first teach with the original remote close to the receiver and use the serial capture lines to confirm each step.

### Switch and keypad

The sketch enables the `D4` internal pull-up. The switch closes the path from `D4` to ground. Use its mechanical contacts. If the switch has an illumination terminal, identify it from the switch diagram before wiring the contacts.

The keypad uses eight signal wires. For an unlabeled keypad, test with a continuity meter. Pressing `1` closes R1–C1, `2` closes R1–C2, `4` closes R2–C1, and `A` closes R1–C4. The sketch expects the standard grid `123A / 456B / 789C / *0#D`.

### Sensor placement and longer wires

Aim the photoresistor at a fixed patch of the diffuser. Shield its sides from room light if daylight changes the readings. Take care to keep its distance and angle consistent after calibration.

To move the Mega farther away, extend the **two wires from the photoresistor** back to the breadboard and leave the 10 kΩ divider resistor at the Mega end. Power off before rewiring. Secure the wires so movement cannot tug on the sensor, keep the pair together, and route it away from the lamp power cord and the RF antenna. Minimize chained jumper joints. Compare readings with `?` while the lamp is off and at its dimmest saved setting before and after the move. If stable wiring still picks up short spikes, try a 100 nF ceramic capacitor between `A0` and `GND` near the Mega. [Microchip ADC input guidance](https://ww1.microchip.com/downloads/en/devicedoc/atmega640-1280-1281-2560-2561-datasheet-ds40002211a.pdf#page=275)

Aim the IR receiver's rounded face toward the usual remote positions. If useful, mount it separately on three jumpers. The ELEGOO module's middle pin is the supply on the version shown in the kit lesson. Match the labels on your board. [ELEGOO kit tutorial](https://www.manualslib.com/manual/1353374/elegoo-mega2560.html)

### References

- [Mega 2560 pinout](https://docs.arduino.cc/resources/pinouts/A000067-full-pinout.pdf)
- [RF modules used in the build](https://www.informaticait.it/746-KIT-RF-MODULO-TRASMETTITORE-E-RICEVITORE-433Mhz-Wireless-DC-5V-MX-05V.html)
- [ELEGOO kit RTC lesson](https://m.media-amazon.com/images/I/D1oC-c3G5TS.pdf#page=136)
