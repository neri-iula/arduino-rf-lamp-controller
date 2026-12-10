# Arduino RF Lamp Controller

A standalone Arduino Mega 2560 controller for a floor lamp that occasionally changes mode by itself. It learns presets from the lamp's 433.92 MHz remote and uses a photoresistor to check whether the lamp stays in the selected setting. Press a number on the keypad or ELEGOO IR remote to recall a preset. If the light later drifts outside that preset's measured range, the controller sends the saved sequence again.

The project was built and tested with the HPL601RF floor lamp. The Arduino hardware stays outside the lamp and communicates with it over RF. The optical feedback measures brightness at one spot on the diffuser, so two settings with similar readings can look alike to the controller.

## Why this project started

My floor lamp would sometimes jump to a different lighting mode with nobody touching the controls. It still happened with the batteries removed from the original RF-remote. I suspect the lamp's RF receiver was detecting signals from nearby radio stations, but the cause remaines uncertain. 

Pressing the desired preset on the original remote reliably brought the lamp back to that setting.

That made it possible to build a workaround outside the lamp. The first Arduino prototype learned and replayed the remote's RF commands on a timer. Adding a photoresistor let the controller check the lamp's light output and replay the selected preset when it detected a change. The lamp's internal wiring stayed intact.

## What it does

- Stores up to **10 RF sequences**, including a base preset followed by adjustments such as brightness-down.
- Recalls the matching slot from **keypad or IR digits 0–9**. The IR remote's number buttons work directly.
- Uses the **cockpit switch or IR Power** to send the same learned on/off command.
- Uses **keypad `*` or IR Play/Pause** to pause or resume automatic correction.
- Checks the result after replay, allows one retry, and indicates faults with an LED and Serial Monitor.
- Keeps the **51 most recent saved errors** in EEPROM. An optional **DS3231** adds UTC timestamps. Without a valid clock, entries use elapsed time since boot.

```mermaid
flowchart LR
    Controls["Keypad, IR remote, switch"] --> Mega["Arduino Mega"]
    Original["Original lamp remote"] -->|433.92 MHz| Mega
    Mega -->|433.92 MHz| Lamp["Floor lamp"]
    Lamp -->|Light at diffuser| Sensor["Photoresistor"]
    Sensor -->|A0| Mega
```

## Getting started

1. Gather the Mega 2560, the ELEGOO kit parts, and the separate RF transmitter and receiver listed in the [wiring guide](docs/wiring.md).
2. Wire the controller and upload [the main sketch](firmware/lamp_optical/lamp_optical.ino), using the dependencies below.
3. Measure the lamp-off light in the brightest expected room conditions. Teach the power command, then record and test one preset. Follow the [setup and operating guide](docs/operation.md).
4. Open Serial Monitor at **9600 baud** with **Newline**. Send `?` to inspect the light sensor or `LOG 10` to read the latest ten saved errors. See [diagnostics and clock setup](docs/diagnostics.md).

## Build and upload

In Arduino IDE, select **Arduino Mega or Mega 2560**, choose the board's serial port, and open `firmware/lamp_optical/lamp_optical.ino`. Keep that file in its `lamp_optical` directory so Arduino IDE can recognize the sketch.

| Dependency | Verified version |
|---|---|
| Arduino AVR Boards | 1.8.8 |
| rc-switch | 2.6.4 |
| Keypad | 3.1.1 |
| IRremote | 4.7.1 |
| EEPROM and Wire | Included with Arduino AVR Boards |

Install the three libraries in Arduino IDE's Library Manager. To compile with Arduino CLI, run these commands from the repository root:

```sh
arduino-cli core update-index
arduino-cli core install arduino:avr@1.8.8
arduino-cli lib install "rc-switch@2.6.4" "Keypad@3.1.1" "IRremote@4.7.1"
arduino-cli compile --fqbn arduino:avr:mega:cpu=atmega2560 firmware/lamp_optical
```

Upload from the IDE or use `arduino-cli upload --fqbn arduino:avr:mega:cpu=atmega2560 --port PORT firmware/lamp_optical`, replacing `PORT` with the Mega's port as listed by `arduino-cli board list`.

## Wiring diagram

[![Arduino Mega wiring with the RF modules, clock, keypad, switch, IR receiver, and photoresistor](docs/cirkit/wiring.png)](docs/cirkit/wiring.png)

[Editable Cirkit Designer project](docs/wiring.md#open-the-editable-diagram) · [Pin-to-pin wiring table](docs/wiring.md#pin-to-pin-connections)

## Documentation

| Guide | What it covers |
|---|---|
| [Wiring and parts](docs/wiring.md) | Components, Cirkit Designer import, and pin-to-pin connections |
| [Setup and operation](docs/operation.md) | Calibration, recording custom presets, power, keypad and remote controls, and a hardware checklist |
| [Diagnostics and clock](docs/diagnostics.md) | USB commands, persistent faults, UTC setup, and troubleshooting |
| [Firmware internals](docs/firmware.md) | Guard state transitions, capture and replay timing, and EEPROM layout |
| [Light probe](tools/light_probe/light_probe.ino) | A separate sketch for plotting `A0` and measuring stable three-second ranges |

## Optional improvements

| Idea | When it would help |
|---|---|
| **Count successful automatic corrections** | Measure how often the lamp changes itself, even when recovery succeeds. Keep the counter separate from the error journal so successful recoveries can't crowd out faults. |
| **Restore the last preset after power-on** | Avoid pressing a digit when the lamp wakes in a different mode. Trigger only after an intentional power-on and a confirmed dark-to-lit transition. |
| **Use a color sensor** | Distinguish modes with overlapping photoresistor readings. Compare brightness and color across the modes in use before choosing how to classify them. |

## Upstream references

- [Arduino Mega 2560](https://docs.arduino.cc/hardware/mega-2560)
- [rc-switch](https://github.com/sui77/rc-switch)
- [Keypad](https://github.com/Chris--A/Keypad)
- [Arduino-IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote)
- [ELEGOO Mega starter kit](https://www.elegoo.com/products/elegoo-mega-2560-the-most-complete-starter-kit)
- [DS3231 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/ds3231.pdf)
