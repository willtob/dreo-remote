# Dreo heater remote for the Cardputer ADV

Firmware for the M5Stack Cardputer ADV that sends the power code of a Dreo heater remote from the Cardputer's IR LED. Built for a Dreo Atom 316 (DR-HSH006), which has an IR remote and no Wi-Fi.

The screen shows the remote's seven buttons. Each has a key:

| Key | Button |
|---|---|
| Enter | POWER |
| `;` (up arrow) | TEMP + |
| `.` (down arrow) | TEMP − |
| `m` | MODE |
| `t` | TIMER |
| `s` | MUTE |
| `r` | LIGHTS (turns the lights off) |
| `a` | Set the wake time |

## Wake alarm

The Cardputer sends POWER one hour before the wake time, every day. The heater's own TIMER button can't do this: on the Atom 316 it sets an auto-off timer and works only while the heater runs.

Press `a`, type the wake time as 4 digits (`0730`), and press Enter. `x` on that screen turns the alarm off, and `` ` `` closes it without a change. The wake time stays in flash through a restart. The space right of LIGHTS shows the time and when the heater turns on. After the alarm goes, it shows "Alarm sent POWER" and the time it went, and key presses don't replace that line.

The Cardputer joins your Wi-Fi to get the time, so it needs `src/config.h`:

```bash
cp src/config.example.h src/config.h
```

Put your Wi-Fi name and password in it, and change `TIME_ZONE` if you're not on Central European Time. Git ignores `src/config.h`.

For the alarm to work:

- The heater has to be off when the alarm goes. POWER toggles the heater, so a heater left on gets turned off.
- The Cardputer stays on USB power overnight, with the IR LED pointing at the heater.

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
