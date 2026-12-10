# Setup and operation

Finish the [wiring](wiring.md) and upload the [main sketch](../firmware/lamp_optical/lamp_optical.ino). Serial Monitor runs at **9600 baud**. Select **Newline** or **Both NL & CR** for commands.

## 1. Measure the lamp-off cutoff

1. Aim the photoresistor at one fixed patch of the diffuser.
2. With the lamp off and the room as bright as it normally gets, press **`D`** on the keypad. Yellow blinks while the sketch samples for three seconds.
3. The cutoff is twelve ADC counts above the highest sampled value. Further `D` measurements can raise the cutoff. Compare the brightest off reading with the dimmest lit preset you need to detect. There needs to be a gap between them.
4. Use Serial command `?` to see the current reading and cutoff. After changing the sensor placement or room lighting, use `L <cutoff>` to set a new measured lower limit if a different value is needed. A typical workflow is to run the [light probe](../tools/light_probe/light_probe.ino) and measure the actual off and lit ranges before choosing a cutoff.

The controller treats readings below the cutoff and readings at or above 1020 as unreadable. If sunlight makes an off reading overlap a dim preset, shade or reposition the sensor and remeasure. If the sensor is close to saturation with the lamp on, move it slightly away from the diffuser.

## 2. Teach the power command

Press **`A` then `B`** on the keypad. While the yellow LED is solid, tap Power on the lamp's **original RF remote** once, close to the RF receiver. Look for `Cockpit power command saved.` in Serial Monitor. The power code is stored separately from the ten numbered presets.

Flip the cockpit switch once or tap Power on the ELEGOO IR remote. Both send the saved toggle command. Each movement of the cockpit switch sends a toggle, so the lever position may differ from the actual lamp state after you use the remote. Rebooting the Mega leaves the lamp state as it was.

## 3. Record a preset

1. Turn the lamp on. Press a keypad digit then **`B`**. Choosing an occupied slot recalls its current sequence before recording.
2. During the **10-second** recording window, hold the original RF remote close to the RF receiver. Start with a preset button that sets a known mode, then make the adjustments you want. For example, press the base preset and hold brightness-down until you reach the desired level.
3. Watch the live `RF … step` and `hold` messages in Serial Monitor. A `step` adds a command, while a `hold` extends the matching previous burst. Leave the lamp alone after the yellow LED starts blinking. The Arduino lets the light settle briefly, then averages its light output for three seconds.
4. Wait for the save message. Green comes on when the guard confirms the saved light band. Put the lamp in a visibly different mode and recall the new slot. Check the actual lamp setting as well as the final `Check … in band` line.

Each slot holds up to **20 bursts** within the RF duration limits. The sketch discards the waits before the first and after the last command and bounds the delays between bursts. Closely spaced presses of the same key can merge. Some very quick taps can be missed by the RF receiver. If you need distinct taps, space them apart during recording and check the serial trace. Start from an absolute lamp preset so the adjustments apply consistently. Reserve the RF power command for the separate power slot.

An empty capture, unsupported or oversized sequence, or unusable light reading leaves the existing slot intact. Several recorded steps can still form a valid but incomplete capture. Testing a saved preset from a different starting mode is the way to catch that case.

## Everyday controls

| Control | Action |
|---|---|
| Keypad or IR `0`–`9` | Select a slot and immediately recall it while the lamp is lit. With an unreadable light reading, the selection is saved for later. |
| Keypad `B` | Record a new RF sequence for the selected slot. |
| Keypad `A`, then `B` | Learn the shared lamp power command from the original RF remote. |
| Keypad `D` | Measure lamp-off light for three seconds. |
| Keypad `*` or IR Play/Pause | Toggle automatic correction. Manual recalls still work while paused. |
| Keypad `#` | Cancel teaching, or stop a replay between RF bursts. |
| Cockpit switch or IR Power | Toggle the lamp with its learned RF command. |

After a reboot, power toggle, or sustained unreadable light, the controller waits for the selected preset's normal light level. If the lamp comes on in a different mode, press the desired digit. If you want to use the lamp's original remote or touch controls freely, pause the guard first.

| Controller LED | Meaning |
|---|---|
| Yellow, solid | Listening for the original RF remote |
| Yellow, blinking | Waiting for the lamp to settle or measuring light |
| Green | Optical guard active and treating the lamp as lit |
| Blue | Sending the RF power command or replaying a preset sequence |
| Red, brief | Empty slot, failed teaching, or interrupted replay |
| Red, steady | Two correction attempts failed |

The receiver module's own red LED indicates IR activity. Held-button repeat frames from the IR remote are ignored. The receiver pauses during an RF burst and while the Arduino is learning RF. If a button press lands during a burst, tap again when blue is off.

## Hardware checklist

- Recall the same saved slot once from the keypad and once from the IR remote.
- Toggle the lamp with both the cockpit switch and IR Power.
- While green is on, change the lamp to a clearly different mode and observe an `Auto` send and the `Check` result.
- Verify lamp-off and dim-preset readings in both bright and dim room conditions.
- If the clock is fitted, check `TIME` before and after a minute with the Mega powered off.
- Use an unused digit to produce a learning timeout, then check `LOG 1` before and after a power cycle. See [diagnostics](diagnostics.md).

The controller preserves its saved sequences, calibration, selected digit, pause setting, and power command on restart. The first upgrade from the historical single-command firmware clears its numbered presets because the stored format changed, while retaining the separate power command.
