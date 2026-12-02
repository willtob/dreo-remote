# Heater and AC remote for the Cardputer ADV

Firmware for the M5Stack Cardputer ADV that sends IR remote codes from the Cardputer's IR LED to two devices:

- a Dreo heater. It was built for a Dreo Atom 316 (DR-HSH006), which has an IR remote and no Wi-Fi.
- a Daitsu air conditioner that uses the Gree protocol, the one with YK1F-style remotes.

Tab switches between the heater screen and the AC screen. The top line has a tab for each, and the open one is light. The Cardputer opens on the screen used last.

## The heater screen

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

## The AC screen

An AC remote sends all of the AC's settings with every press. The Cardputer keeps the settings, shows them, and sends all of them with every change.

| Key | Setting |
|---|---|
| Enter | POWER |
| `;` (up arrow), `.` (down arrow) | Temperature, 16 to 30 °C |
| `M` | MODE: auto, cool, dry, fan, heat |
| `F` | FAN: auto, low, medium, high |
| `S` | SWING on or off |
| `L` | LIGHT on the indoor unit on or off |
| `T` | TURBO on or off |

The right side shows the temperature in large digits, colored by mode, with the mode and On or Off next to it. The digits are grey while the AC is off. SWING, LIGHT and TURBO are green while on and grey while off.

POWER sends at once. Other keys change the screen at once and send 0.4 seconds after the last key, so pressing MODE three times sends one frame. A held arrow key sends when you let go. While the AC is off, changes are kept and go with the next POWER.

Auto mode always uses 25 °C, so the arrow keys do nothing in it. Dry mode always uses the low fan, so `F` does nothing in it.

The settings stay in flash through a restart. If someone uses the AC's own remote, the Cardputer doesn't know. Its next frame sets the AC back to what the Cardputer shows.

The heater's wake alarm still goes while the AC screen is open. The top line then says "Heater POWER".

## Wake alarm

The Cardputer sends POWER one hour before the wake time, every day. The heater's own TIMER button can't do this: on the Atom 316 it sets an auto-off timer and works only while the heater runs.

The bottom line of the heater screen shows the wake time and when the heater turns on, like "Wake 07:30 heat 06:30". For 12 hours after the alarm goes, it shows "sent 06:30" in green in place of the heater time, and key presses don't replace it, so in the morning you can see that it went. "no clock" in red means the Cardputer doesn't have the time yet. The alarm can't go without it.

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

### The AC frame

`src/gree_ac.h` builds the AC frame. It is a port of `encoder.py` from [abgagu/hass-daitsu-ir](https://github.com/abgagu/hass-daitsu-ir) (MIT license), without the timers. The state is 8 bytes on a 38 kHz carrier: a 9000 µs on, 4500 µs off header, then 4 bytes, a 3-bit connector, a 20 ms gap and 4 more bytes. Each bit is 610 µs on, then 610 µs off for a 0 or 1665 µs off for a 1. The high half of the last byte is a checksum.

On a computer, the port gives the same bytes and timings as `encoder.py` for all 960 combinations of power, mode, temperature (16, 24 and 30), fan, swing, light and turbo. Nobody has tried it on a Daitsu AC yet.

## Build

```bash
~/.platformio/penv/bin/pio run
```

Libraries: M5Cardputer and IRremote. The build stops with an error until `src/config.h` exists. The IR LED is on GPIO 44.

## Loading it next to Launcher

`pio run -t upload` writes a new partition table and erases bmorcelli's Launcher. To keep Launcher, write `firmware.bin` into one of Launcher's app slots and point the OTA data at it with esptool. Read the partition table at 0x8000 first, because the slot addresses depend on the Launcher setup.
