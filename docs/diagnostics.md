# Serial diagnostics, fault history, and clock

Open Serial Monitor at **9600 baud** and choose **Newline** or **Both NL & CR**.

| Command | Result |
|---|---|
| `?` | Show the current A0 reading, lamp-off cutoff, selected digit, and saved mean and tolerance if present. |
| `L 150` | Replace the lit cutoff with the supplied ADC value. Replace 150 with a value between your measured off and lit ranges. Accepted range is 1–1019. |
| `LOG` | Print all committed error entries, oldest to newest. |
| `LOG 10` | Print the newest ten entries in chronological order. Counts from 1 through 51 are accepted. |
| `TIME` | Show the optional RTC's UTC time or its status. |
| `TIME SET 2026-12-09T18:42:00Z` | Set the DS3231 to a UTC time. Replace the example timestamp with the actual time. Accepted years are 2000–2099. |

## Read a replay trace

```text
Auto slot 1: A0=900 target=712-728 wait=30 ms.
Replay sent in 153 ms.
Check slot 1: A0=829 target=712-728 -> outside band
Retry slot 1: A0=829 target=712-728 wait=1535 ms.
Replay sent in 153 ms.
Check slot 1: A0=720 target=712-728 -> in band
```

`Recall` means a keypad press, `IR Recall` an IR number press, `Auto` a first automatic correction, and `Retry` the second attempt. `wait=` measures from the first out-of-band sample to the start of replay, including any remaining RF cooldown. `Replay sent in` measures the time spent sending the sequence, including its inter-command gaps. The `Check` line reports the observed light relative to the stored band.

## Read the persistent log

```text
Log: 2 of 2 saved. Queue drops: 0. *=new run.
#41 2026-12-09T18:42:00Z* slot=1 correction failed
  #41 A0=829 target=712-728
#42 +00:17:36* slot=3 preset learn no RF
```

Entries ending in `Z` use UTC. A leading `+` is time since the Mega's most recent boot when that error was recorded. An asterisk marks the first saved fault in a run. A dash in the slot column applies to shared functions such as power or lamp-off calibration. A second line with the same record number gives light readings. Record numbers preserve the order even when the clock is adjusted.

The journal keeps **51 records**. A new entry replaces the oldest when full. Reading preserves its contents. Repeated faults of the same kind for the same slot are recorded at most once per minute during a run. Successful corrections, ordinary button presses, and regular sensor readings stay out of the journal. `Queue drops` counts events lost because the eight-entry RAM queue filled since the last boot. Live messages may appear between complete log lines.

| Stored message | What happened |
|---|---|
| `correction failed` | Two attempts ended with readings outside the stored band. Check the final lamp setting and compare it with `A0` and `target`. |
| `replay below cutoff` or `replay saturated` | The light was unreadable before a burst, so the rest of the sequence was stopped. |
| `check below cutoff` or `check saturated` | After a replay, the light was unreadable. The guard waits for the target band. |
| `off cal too bright` or `preset light invalid` | Calibration was refused. `observed` contains the sample minimum and maximum. `A0` is the maximum for lamp-off calibration or the mean for preset calibration. |
| `power in preset` or `RF sequence too long` | A proposed sequence included the known power command or exceeded the recording limits. |
| `preset learn no RF` or `power learn no RF` | The learning window ended without a usable command. |
| `IR power missing` or `switch power missing` | Learn the original RF power command using keypad `A` then `B`. |

To verify persistence, select an unused digit and press `B`. Let ten seconds pass without pressing the original remote and read `LOG 1`. Once the timeout entry is visible, power-cycle the Mega and read `LOG 1` again. The same record and timestamp should appear. Then reselect the preset you normally use.

## Set the optional DS3231

Wire the clock using the [pin-to-pin table](wiring.md). Send `TIME`. If it says the time is invalid, set the time. If it says the clock is unavailable, check the connections. The journal continues to work with uptime.

On Fedora/Linux, get current UTC from a synchronized computer:

```sh
date -u +%Y-%m-%dT%H:%M:%SZ
```

Paste the output after `TIME SET ` and send it promptly. The sketch verifies the written time by reading it back. Send `TIME` again to see it advance. Use the module's specified backup battery if you want the clock to keep time while the controller is unpowered. Entries captured while the clock is absent, unset, or unreadable use uptime, and old entries keep their original timestamps. Wait until RF teaching or replay finishes before setting or reading the clock. [DS3231 datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/ds3231.pdf)

## Troubleshoot by symptom

| Symptom | Check |
|---|---|
| IR receiver shows no activity | Try a known good angle, check the remote battery and confirm the receiver's `S`, `5V`, and `GND` connections. |
| Receiver flashes but no action follows | Tap again after the blue LED goes out. An unused IR key such as VOL+ should produce an `IR … no action` line when decoded. |
| A recall lights blue but the lamp stays in the wrong mode | Try the same slot on the keypad, check the RF transmitter wiring and range, and confirm the original recording contained all the command steps. |
| The receiver learns only close up | Bring the original RF remote near the RF receiver and check live `step` and `hold` lines. Confirm the antenna connection if fitted. |
| `recall skipped: lamp light unreadable` | Inspect `?` for the current A0 value and lit cutoff. Check sensor wiring and aim. Recalibrate if the sensor moved. |
| Green stays off after a power toggle | The controller may be waiting to see its target after power-on. Once the lamp is lit, press the desired digit. Check whether automatic correction is paused. |
| The lamp changes and no automatic correction follows | Compare the wrong mode's A0 reading with the stored target. Two modes with overlapping readings are hard to distinguish. |
| Normal daylight produces false correction | Shade the sensor from the room and compare daytime and nighttime readings. Check the lamp-off cutoff again. |
| The second correction takes longer | Review `wait=` and `Replay sent in` separately. The retry observes the RF quiet interval and a light check after the first send. |
| Serial output is missing or garbled | Confirm the selected port and 9600 baud. If commands appear ignored, check the line ending. |

## Use the standalone light probe

Upload [light_probe.ino](../tools/light_probe/light_probe.ino) by itself to observe the existing `A0` sensor at 9600 baud. It starts streaming individual readings. Send `S` to capture a three-second minimum, maximum, and mean, or `P` to resume streaming. Use Arduino IDE's Serial Plotter to compare settings and spot drift. Restore the main firmware after probing. The probe reads A0 and uses no radio or EEPROM operations.
