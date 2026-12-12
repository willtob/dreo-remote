# Heater and AC remote for the Cardputer ADV

Firmware for the M5Stack Cardputer ADV that sends IR remote codes from the Cardputer's IR LED to two devices:

- a Dreo heater. It was built for a Dreo Atom 316 (DR-HSH006), which has an IR remote and no Wi-Fi.
- a Daitsu air conditioner that uses the Gree protocol, the one with YK1F-style remotes.

Tab switches between the heater screen and the AC screen. The top line has a tab for each, and the open one is light. The Cardputer opens on the screen used last.

A phone on the same Wi-Fi can control both devices and the wake alarm at `http://dreoremote.local/`. See [The phone page](#the-phone-page).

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
| `A` | Open the alarm list |
| `W` | Show the Cardputer's IP address for 6 seconds, for the phone page |
| `U` | Look for a new build on GitHub now. See [Updates](#updates). |

A key sends its button once per press. The button turns white on the screen, and the top line says which button went, like "Sent MODE", for 2 seconds. Hold the TEMP + or TEMP − key for half a second and it sends again about 3 times a second. The other keys don't repeat. Shift and Fn change nothing.

Until the Cardputer has the time, the top line says "Joining Wi-Fi" or "Getting time". A red line through the Wi-Fi bars means there is no Wi-Fi. The clock keeps running without it.

The screen dims after 30 seconds without a key and turns off after 2 minutes. When the screen is off, the first key only turns it back on.

The `-` key makes the screen darker and the `=` key, the one with `+` printed on it, makes it brighter. They work on every screen and repeat while held. There are 8 levels, and the top line shows the level, like "Brightness 6 of 8". The dim light after 30 seconds follows the level you pick. The level stays in flash through a restart.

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

The alarm has four wake times:

| Key | Wake time | Heater on |
|---|---|---|
| `1` | School, 06:00 | 05:00 |
| `2` | Late, 08:00 | 07:00 |
| `3` | Weekend, 09:00 | 08:00 |
| `4` | Custom, any time you set | one hour before |

Each evening you pick one for the next morning, and the Cardputer sends POWER one hour before it. The heater's own TIMER button can't do this: on the Atom 316 it sets an auto-off timer and works only while the heater runs.

After the alarm goes, nothing is picked. A morning without a pick has no alarm, so pick one every evening. The pick goes off at the next heater time, so a pick made after midnight still goes off that morning.

Press `A` to open the alarm list. It shows the four wake times in two rows of two. It boxes the wake time picked, or, with nothing picked, Weekend if the next morning is a Saturday or Sunday and School if not.

| Key | On the alarm list |
|---|---|
| `1`, `2`, `3` | Pick School, Late or Weekend and close |
| `4` | Set the Custom time. Enter on the time screen picks it. |
| `0` | No alarm, and close |
| Arrow keys `;` `.` `,` `/` | Move the box |
| Enter | Pick the boxed wake time and close. On Custom it asks for the time first. |
| `E` | Change the boxed wake time without picking it |
| `T` | Open the timer |
| `` ` `` (Esc, the top-left key) or `A` | Close without a change |

"picked" in green marks the wake time picked. So `A`, `1` picks School, `A`, `4`, `0715`, Enter picks 07:15, and `A`, `0` turns the alarm off.

The bottom line of the heater screen shows the pick and when the heater turns on, like "School 06:00 heat 05:00". With nothing picked it says "No alarm set" in amber. For 12 hours after the alarm goes it also shows "sent 05:00" in green, so in the morning you can see that it went. "no clock" in red means the Cardputer doesn't have the time yet. The alarm can't go without it.

`E` opens the time screen on the boxed wake time. A box marks the hours or the minutes.

| Key | On the time screen |
|---|---|
| `;` (up arrow), `.` (down arrow) | Change the hours by 1, or the minutes to the next multiple of 5. Hold the key to keep going. |
| `,` (left arrow), `/` (right arrow) | Move the box between the hours and the minutes |
| `0` to `9` | Type the time. `0730` and `730` both give 07:30. |
| Del | Move the box back to the hours |
| Enter | Save. After `E` it goes back to the list. For Custom and the timer it also picks and closes. |
| `` ` `` (Esc) | Go back to the list without a change |

### Timer

The timer sends POWER after a number of hours and minutes, like "heater on in 2 hours 30 minutes". Press `A`, then `T`. The time screen opens on the length used last, with "Heater on at 23:45" under it. Set the hours and minutes the same way as a wake time and press Enter to start it.

The timer takes the place of the alarm, because only one can be picked at a time. Starting a timer drops the wake time picked, and picking a wake time stops the timer. The bottom line shows "Timer 23:45 in 2:30", and the time left goes down each minute. The timer needs the clock, so it doesn't start while the top line says "Joining Wi-Fi" or "Getting time". It can run up to 23 hours 59 minutes.

The wake times, the pick and a running timer stay in flash through a restart. If the Cardputer was off when the alarm or timer was due, it still goes up to 15 minutes late, and later than that it is dropped. If the screen turns itself off while the alarm list or the time screen is open, the screen closes without a change.

The Cardputer joins your Wi-Fi to get the time, so the first build you install needs `src/config.h`:

```bash
cp src/config.example.h src/config.h
```

Put your Wi-Fi name and password in it, and change `TIME_ZONE` if you're not on Central European Time. Git ignores `src/config.h`. A build made with it saves the Wi-Fi name, the password, the time zone and the PIN to the Cardputer's flash. The builds from GitHub have no `config.h` and use what is saved there. Without saved settings, the top line says "No Wi-Fi set up".

For the alarm to work:

- The heater has to be off when the alarm goes. POWER toggles the heater, so a heater left on gets turned off.
- The Cardputer stays on USB power overnight, with the IR LED pointing at the heater. Its screen turns off after 2 minutes, and the alarm still goes.

## The phone page

The Cardputer serves a page at `http://dreoremote.local/`. Open it on a phone on the same Wi-Fi. It has the heater's seven buttons, the AC's settings and the wake alarm, with a time box and a Pick button for each wake time, and hours and minutes boxes for the timer. It checks the Cardputer every 3 seconds, so changes made on the keyboard show up on the phone. In Safari, Share and then Add to Home Screen makes it open like an app.

If the phone can't open `dreoremote.local`, which happens on some Android phones, press `W` on the Cardputer and open the IP address it shows, like `http://192.168.1.40/`. Your router may give the Cardputer a new address after a while. A DHCP reservation for it on the router keeps the address fixed.

The page works only on your home Wi-Fi, because the Cardputer has to be in the room to send IR anyway. POWER on the heater toggles it, and the Cardputer can't see whether the heater is on, so press POWER from the phone only when you know what state the heater is in. The AC doesn't have this problem, because each AC frame says on or off.

Anyone on the Wi-Fi can use the page. To ask for a PIN, define `WEB_PIN` in `src/config.h`, as `src/config.example.h` shows, and install that build once from a computer.

The page calls these URLs, and Apple Shortcuts can call them too with "Get contents of URL", for example "Hey Siri, AC on". Each one takes GET or POST and answers with the whole state as JSON.

| URL | Does |
|---|---|
| `/api/state` | Nothing, only answers |
| `/api/heater?button=power` | Sends a heater button: `power`, `temp_up`, `temp_down`, `mode`, `timer`, `mute` or `lights` |
| `/api/ac?power=1&mode=1&temp=22` | Changes any of `power`, `mode`, `temp`, `fan`, `swing`, `light` and `turbo` |
| `/api/alarm?preset=0` | Picks a wake time: `0` School, `1` Late, `2` Weekend, `3` Custom, `-1` no alarm |
| `/api/wake?preset=3&time=06:15` | Changes a wake time |
| `/api/timer?minutes=150` | Starts the timer: heater POWER in 2 hours 30 minutes |

AC modes are `0` auto, `1` cool, `2` dry, `3` fan and `4` heat. Fans are `0` auto, `1` low, `2` medium and `3` high. With a PIN, add `&pin=1234` to every URL but `/api/state`.

## Updates

A GitHub Action builds every push to `main` that changes `src/`, `platformio.ini` or the Action itself. It publishes each build as a release named `build-N`, with the firmware as `DreoRemote.bin` and the number in `version.txt`. N is the Action's run number and goes up by 1 each time.

The Cardputer checks GitHub a minute after it gets the time and then every 6 hours. When the newest release has a higher number than its own build, it downloads `DreoRemote.bin` to the SD card as `apps/DreoRemote.bin`. A green arrow then shows in the top line, between the tabs and the Wi-Fi bars. To install it, open Launcher's SD menu and pick `apps/DreoRemote.bin`. If the top line says "No Wi-Fi set up" after the install, Launcher erased the saved settings, so install a build made with `src/config.h` again.

The Cardputer doesn't install the build itself. Launcher keeps each app in its own flash slot, and an app can't write over the slot it runs from. The usual self-update writes into the next slot, which can hold another Launcher app.

The download runs in the background, so the keys, the phone page and the alarm keep working. `U` checks at once and shows the result in the top line, like "Up to date, build 12" or "Build 13 is on SD card". The bottom of the phone page shows the build number and the same result. A build made on a computer is build 0, so it always finds the newest GitHub build.

The Cardputer checks GitHub's certificate with the root certificates built into ESP-IDF, so the clock has to be set before a check.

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

These were captured from another Dreo heater. All seven work on an Atom 316 (tested 2026-12-02).

### The AC frame

`src/gree_ac.h` builds the AC frame. It is a port of `encoder.py` from [abgagu/hass-daitsu-ir](https://github.com/abgagu/hass-daitsu-ir) (MIT license), without the timers. The state is 8 bytes on a 38 kHz carrier: a 9000 µs on, 4500 µs off header, then 4 bytes, a 3-bit connector, a 20 ms gap and 4 more bytes. Each bit is 610 µs on, then 610 µs off for a 0 or 1665 µs off for a 1. The high half of the last byte is a checksum.

On a computer, the port gives the same bytes and timings as `encoder.py` for all 960 combinations of power, mode, temperature (16, 24 and 30), fan, swing, light and turbo. The main settings work on a Daitsu AC (tested 2026-12-02).

## Build

```bash
~/.platformio/penv/bin/pio run
```

Libraries: M5Cardputer and IRremote. The build works without `src/config.h`, and then uses the Wi-Fi settings saved in flash. The IR LED is on GPIO 44.

## Loading it next to Launcher

`pio run -t upload` writes a new partition table and erases bmorcelli's Launcher. To keep Launcher, write `firmware.bin` into one of Launcher's app slots and point the OTA data at it with esptool. Read the partition table at 0x8000 first, because the slot addresses depend on the Launcher setup.
