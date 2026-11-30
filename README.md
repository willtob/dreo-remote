# Dreo heater remote for the Cardputer ADV

Firmware for the M5Stack Cardputer ADV that sends the power code of a Dreo heater remote from the Cardputer's IR LED. Built for a Dreo Atom 316 (DR-HSH006), which has an IR remote and no Wi-Fi.

## The remote screen

The top line shows the time, the Wi-Fi signal and the battery. Under it are the remote's seven buttons, each after its key:

| Key | Button |
|---|---|
| Enter | POWER |
| `;` (up arrow) | TEMP + |
| `.` (down arrow) | TEMP − |
| `M` | MODE |
| `T` | TIMER |
| `S` | MUTE |
| `L` | LIGHTS (turns the lights off) |
| `A` | Open the wake time screen |

A key sends its button once per press. The button turns white on the screen, and the top line says which button went, like "Sent MODE", for 2 seconds. Hold the TEMP + or TEMP − key for half a second and it sends again about 3 times a second. The other keys don't repeat. Shift and Fn change nothing.

Until the Cardputer has the time, the top line says "Joining Wi-Fi" or "Getting time". A red line through the Wi-Fi bars means there is no Wi-Fi. The clock keeps running without it.

The screen dims after 30 seconds without a key and turns off after 2 minutes. When the screen is off, the first key only turns it back on.

## Wake alarm

The Cardputer sends POWER one hour before the wake time, every day. The heater's own TIMER button can't do this: on the Atom 316 it sets an auto-off timer and works only while the heater runs.

The bottom line of the remote screen shows the wake time and when the heater turns on, like "Wake 07:30 heat 06:30". For 12 hours after the alarm goes, it shows "sent 06:30" in green in place of the heater time, and key presses don't replace it, so in the morning you can see that it went. "no clock" in red means the Cardputer doesn't have the time yet. The alarm can't go without it.

Press `A` to open the wake time screen. It starts on the current wake time, on the one saved last if the alarm is off, or on 07:00 the first time. A box marks the hours or the minutes.

| Key | On the wake time screen |
|---|---|
| `;` (up arrow), `.` (down arrow) | Change the hours by 1, or the minutes to the next multiple of 5. Hold the key to keep going. |
| `,` (left arrow), `/` (right arrow) | Move the box between the hours and the minutes |
| `0` to `9` | Type the time. `0730` and `730` both give 07:30. |
| Del | Move the box back to the hours |
| `A` | Turn the alarm off or on. The time stays. |
| Enter | Save and close |
| `` ` `` (Esc, the top-left key) | Close without a change |

The screen shows "Heater on at 06:30" under the time, or "Alarm off". Nothing changes until Enter. To turn the alarm off, press `A`, `A`, Enter. To turn it on again with the same time, press `A`, Enter. The wake time stays in flash through a restart. If the screen turns itself off while the wake time screen is open, the screen closes without a change.

The Cardputer joins your Wi-Fi to get the time, so it needs `src/config.h`:

```bash
cp src/config.example.h src/config.h
```

Put your Wi-Fi name and password in it, and change `TIME_ZONE` if you're not on Central European Time. Git ignores `src/config.h`.

For the alarm to work:

- The heater has to be off when the alarm goes. POWER toggles the heater, so a heater left on gets turned off.
- The Cardputer stays on USB power overnight, with the IR LED pointing at the heater. Its screen turns off after 2 minutes, and the alarm still goes.

## The codes

`Dreo_Heater.ir` comes from the Flipper Zero IR database ([Lucaslhm/Flipper-IRDB](https://github.com/Lucaslhm/Flipper-IRDB/tree/main/Heaters/Dreo)). Each button is a 12-bit code on a 38 kHz carrier. A 1 bit is about 1250 µs on and 400 µs off, and a 0 bit is about 400 µs on and 1250 µs off.

| Button | Code |
|---|---|
| Power | `0xD81` |
| Temp + | `0xD82` |
| Temp − | `0xD92` |
| Mode | `0xD84` |
| Timer | `0xD88` |
| Mute | `0xDA0` |
| Lights off | `0xD90` |

These were captured from another Dreo heater. POWER works on an Atom 316 (tested 2026-11-30); the other buttons have not been tested on one yet.

## Build

```bash
~/.platformio/penv/bin/pio run
```

Libraries: M5Cardputer and IRremote. The build stops with an error until `src/config.h` exists. The IR LED is on GPIO 44.

## Loading it next to Launcher

`pio run -t upload` writes a new partition table and erases bmorcelli's Launcher. To keep Launcher, write `firmware.bin` into one of Launcher's app slots and point the OTA data at it with esptool. Read the partition table at 0x8000 first, because the slot addresses depend on the Launcher setup.
