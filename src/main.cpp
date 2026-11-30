// Dreo heater remote on the M5Stack Cardputer ADV.
//
// The screen shows the seven buttons of the Dreo remote. Each one has a key
// on the Cardputer's keyboard:
//
//   Enter       POWER
//   ; (up)      TEMP +
//   . (down)    TEMP -
//   m           MODE
//   t           TIMER
//   s           MUTE
//   r           LIGHTS (turns the heater's lights off)
//   a           set the wake time
//
// A key sends that button's code from the Cardputer's IR LED (GPIO 44), the
// same signal the heater's own remote sends.
//
// The wake alarm: the Cardputer sends POWER one hour before the wake time,
// every day. It joins the Wi-Fi in src/config.h to get the time. POWER
// toggles the heater, so the heater has to be off when the alarm goes.
//
// The codes come from the Flipper Zero IR database
// (Lucaslhm/Flipper-IRDB, Heaters/Dreo). POWER was confirmed on a Dreo
// Atom 316 on 2026-11-30.

#define DISABLE_CODE_FOR_RECEIVER  // we only send, never receive
#define SEND_PWM_BY_TIMER          // the ESP32 makes the 38 kHz carrier in hardware

#include <M5Cardputer.h>
#include <IRremote.hpp>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>

#if __has_include("config.h")
#include "config.h"
#else
#error "Copy src/config.example.h to src/config.h and put your Wi-Fi name and password in it."
#endif

const int IR_PIN = 44;        // the Cardputer's IR LED
const int CARRIER_KHZ = 38;   // the remote's carrier frequency

// ---------------------------------------------------------------------------
// The signals, one frame per button, copied from the captured remote.
//
// The numbers alternate: LED on for N microseconds, LED off for N microseconds.
// A long "on" then a short "off" is a 1 bit. A short "on" then a long "off" is
// a 0 bit. Every frame is 12 bits, 23 numbers: the last bit has no "off",
// because the pause after the frame takes its place.
//
// Every code starts 1101 1000; the last 4 bits pick the button.
// ---------------------------------------------------------------------------

const int FRAME_LENGTH = 23;

// POWER: 0xD81
//                              1          1          0          1          1          0
const uint16_t POWER_FRAME[] = {1293, 390, 1295, 392, 449, 1225, 1293, 390, 1295, 391, 450, 1224,
//                              0          0          0          0          0          1
                                449, 1225, 448, 1224, 450, 1226, 447, 1226, 447, 1225, 1293};

// TEMP_UP: 0xD82
//                                1          1          0          1          1          0
const uint16_t TEMP_UP_FRAME[] = {1303, 405, 1278, 406, 435, 1237, 1276, 407, 1275, 409, 432, 1240,
//                                0          0          0          0          1          0
                                  432, 1265, 407, 1265, 407, 1291, 381, 1290, 1223, 409, 432};

// TEMP_DOWN: 0xD92
//                                  1          1          0          1          1          0
const uint16_t TEMP_DOWN_FRAME[] = {1302, 406, 1276, 408, 433, 1239, 1274, 410, 1273, 411, 440, 1232,
//                                  0          1          0          0          1          0
                                    440, 1258, 1255, 403, 438, 1234, 438, 1260, 1253, 404, 437};

// MODE: 0xD84
//                             1          1          0          1          1          0
const uint16_t MODE_FRAME[] = {1306, 403, 1279, 404, 437, 1235, 1278, 405, 1278, 406, 435, 1238,
//                             0          0          0          1          0          0
                               434, 1211, 461, 1210, 462, 1236, 1277, 405, 436, 1236, 436};

// TIMER: 0xD88
//                              1          1          0          1          1          0
const uint16_t TIMER_FRAME[] = {1303, 380, 1302, 407, 434, 1238, 1275, 408, 1274, 410, 441, 1230,
//                              0          0          1          0          0          0
                                442, 1256, 405, 1266, 1247, 411, 440, 1231, 441, 1257, 415};

// MUTE: 0xDA0
//                             1          1          0          1          1          0
const uint16_t MUTE_FRAME[] = {1300, 406, 1276, 407, 434, 1215, 1298, 408, 1274, 410, 441, 1207,
//                             1          0          0          0          0          0
                               1296, 411, 440, 1208, 464, 1208, 463, 1208, 464, 1208, 464};

// LIGHTS: 0xD90. This button turns the heater's lights off.
//                               1          1          0          1          1          0
const uint16_t LIGHTS_FRAME[] = {1296, 411, 1271, 412, 439, 1233, 1280, 404, 1279, 405, 436, 1236,
//                               0          1          0          0          0          0
                                 436, 1236, 1277, 405, 436, 1236, 436, 1236, 436, 1235, 437};

// The real remote repeats the frame while the button is down.
// Sending it 4 times with an 8 ms pause matches a short press.
const int FRAMES_PER_PRESS = 4;
const int PAUSE_BETWEEN_FRAMES_MS = 8;

// ---------------------------------------------------------------------------
// The wake alarm.
// ---------------------------------------------------------------------------

const int HEAT_LEAD_MINUTES = 60;  // POWER goes this long before the wake time
const int MINUTES_PER_DAY = 24 * 60;

Preferences settings;   // the wake time is kept in flash, under "dreo"
int wakeMinutes = -1;   // minutes after midnight, or -1 for no alarm
int lastAlarmDay = -1;  // day of the year the alarm last went, so it goes once
int lastAlarmMinutes = -1;  // when the alarm last sent POWER, or -1 if it hasn't

// The minute of the day when the alarm sends POWER.
int heaterOnMinutes() {
    return (wakeMinutes - HEAT_LEAD_MINUTES + MINUTES_PER_DAY) % MINUTES_PER_DAY;
}

// "06:30" for 390.
String formatMinutes(int minutes) {
    char text[6];
    snprintf(text, sizeof(text), "%02d:%02d", minutes / 60, minutes % 60);
    return String(text);
}

// The clock starts at 1970 and jumps to the real time once the Cardputer
// reaches a time server. Any time after 2023 means it has.
bool clockIsSet() {
    return time(nullptr) > 1700000000;
}

// The wake time screen is open, and the digits typed on it so far.
bool settingWakeTime = false;
String typedDigits = "";

// ---------------------------------------------------------------------------
// The screen: 240 x 135 pixels, a grid of 3 columns and 3 rows.
//
//   POWER    MODE     TIMER
//   TEMP +   TEMP -   MUTE
//   LIGHTS   (the time, the alarm, and what was sent last)
// ---------------------------------------------------------------------------

const int CELL_W = 76;
const int CELL_H = 38;
const int COLUMN_X[] = {4, 82, 160};
const int ROW_Y[] = {4, 46, 88};

String lastSent = "";

// Draws one button. A pressed button is white; otherwise POWER is red and
// the rest are dark grey.
void drawButton(int column, int row, const char* name, const char* key, bool isPower, bool pressed) {
    int x = COLUMN_X[column];
    int y = ROW_Y[row];

    uint16_t fillColor = DARKGREY;
    uint16_t nameColor = WHITE;
    uint16_t keyColor = LIGHTGREY;
    if (isPower) {
        fillColor = RED;
    }
    if (pressed) {
        fillColor = WHITE;
        nameColor = BLACK;
        keyColor = BLACK;
    }

    M5Cardputer.Display.fillRoundRect(x, y, CELL_W, CELL_H, 8, fillColor);

    M5Cardputer.Display.setTextDatum(middle_center);
    M5Cardputer.Display.setTextColor(nameColor);
    M5Cardputer.Display.setFont(&fonts::FreeSans9pt7b);
    M5Cardputer.Display.drawString(name, x + CELL_W / 2, y + 14);

    M5Cardputer.Display.setTextColor(keyColor);
    M5Cardputer.Display.setFont(&fonts::Font0);
    M5Cardputer.Display.drawString(key, x + CELL_W / 2, y + 30);
}

// The space right of LIGHTS shows three lines: the time, the alarm, and the
// button sent last. Once the alarm has gone, the third line says when, and
// key presses don't replace it, so in the morning you can see that it went.
String drawnClockText = "";

// The first line: the time, or why there is no time yet.
String clockText() {
    if (clockIsSet()) {
        time_t now = time(nullptr);
        struct tm local;
        localtime_r(&now, &local);
        return formatMinutes(local.tm_hour * 60 + local.tm_min);
    }
    if (WiFi.status() != WL_CONNECTED) {
        return "Joining Wi-Fi";
    }
    return "Getting time";
}

void drawStatus() {
    int x = COLUMN_X[1];
    int y = ROW_Y[2];
    int width = COLUMN_X[2] + CELL_W - x;
    int middle = x + width / 2;

    drawnClockText = clockText();

    M5Cardputer.Display.fillRect(x, y, width, CELL_H, BLACK);
    M5Cardputer.Display.setTextDatum(middle_center);

    M5Cardputer.Display.setTextColor(WHITE);
    M5Cardputer.Display.setFont(&fonts::FreeSans9pt7b);
    M5Cardputer.Display.drawString(drawnClockText, middle, y + 10);

    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setFont(&fonts::Font0);
    if (wakeMinutes < 0) {
        M5Cardputer.Display.drawString("No alarm  [a]", middle, y + 25);
    } else {
        M5Cardputer.Display.drawString("Heater on at " + formatMinutes(heaterOnMinutes()) + "  [a]", middle, y + 25);
    }
    if (lastAlarmMinutes >= 0) {
        M5Cardputer.Display.setTextColor(GREEN);
        M5Cardputer.Display.drawString("Alarm sent POWER " + formatMinutes(lastAlarmMinutes), middle, y + 35);
    } else if (lastSent != "") {
        M5Cardputer.Display.drawString("Sent " + lastSent, middle, y + 35);
    }
}

void drawAllButtons() {
    M5Cardputer.Display.fillScreen(BLACK);
    drawButton(0, 0, "POWER", "Enter", true, false);
    drawButton(1, 0, "MODE", "m", false, false);
    drawButton(2, 0, "TIMER", "t", false, false);
    drawButton(0, 1, "TEMP +", "; (up)", false, false);
    drawButton(1, 1, "TEMP -", ". (down)", false, false);
    drawButton(2, 1, "MUTE", "s", false, false);
    drawButton(0, 2, "LIGHTS", "r", false, false);
    drawStatus();
}

// Sends one button press: the frame 4 times, 8 ms apart.
void sendFrame(const uint16_t frame[]) {
    for (int i = 0; i < FRAMES_PER_PRESS; i++) {
        IrSender.sendRaw(frame, FRAME_LENGTH, CARRIER_KHZ);
        delay(PAUSE_BETWEEN_FRAMES_MS);
    }
}

// Lights the button, sends its frame, then puts the button back.
void pressButton(int column, int row, const char* name, const char* key, bool isPower, const uint16_t frame[]) {
    drawButton(column, row, name, key, isPower, true);
    sendFrame(frame);
    Serial.printf("[Dreo] Sent %s\n", name);
    delay(150);  // keep the button white long enough to see
    drawButton(column, row, name, key, isPower, false);
    lastSent = name;
    drawStatus();
}

// ---------------------------------------------------------------------------
// The wake time screen. Type 4 digits, like 0730, and press Enter.
// ---------------------------------------------------------------------------

// The typed digits as a time, or -1 if they aren't 4 digits of a real time.
int typedMinutes() {
    if (typedDigits.length() != 4) {
        return -1;
    }
    int hours = typedDigits.substring(0, 2).toInt();
    int minutes = typedDigits.substring(2, 4).toInt();
    if (hours > 23 || minutes > 59) {
        return -1;
    }
    return hours * 60 + minutes;
}

void drawWakeTimeScreen() {
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setTextDatum(middle_center);

    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setFont(&fonts::FreeSans9pt7b);
    M5Cardputer.Display.drawString("Wake time", 120, 14);

    // "07:__" while typing
    String shown = typedDigits;
    while (shown.length() < 4) {
        shown += "_";
    }
    shown = shown.substring(0, 2) + ":" + shown.substring(2, 4);
    M5Cardputer.Display.setTextColor(WHITE);
    M5Cardputer.Display.setFont(&fonts::FreeSansBold18pt7b);
    M5Cardputer.Display.drawString(shown, 120, 52);

    M5Cardputer.Display.setFont(&fonts::FreeSans9pt7b);
    int minutes = typedMinutes();
    if (minutes >= 0) {
        int heaterOn = (minutes - HEAT_LEAD_MINUTES + MINUTES_PER_DAY) % MINUTES_PER_DAY;
        M5Cardputer.Display.setTextColor(GREEN);
        M5Cardputer.Display.drawString("Heater on at " + formatMinutes(heaterOn), 120, 90);
    } else if (typedDigits.length() == 4) {
        M5Cardputer.Display.setTextColor(RED);
        M5Cardputer.Display.drawString("Not a time", 120, 90);
    } else {
        M5Cardputer.Display.setTextColor(LIGHTGREY);
        M5Cardputer.Display.drawString("Type 4 digits, like 0730", 120, 90);
    }

    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setFont(&fonts::Font0);
    M5Cardputer.Display.drawString("Enter save   x no alarm   ` cancel", 120, 122);
}

void openWakeTimeScreen() {
    settingWakeTime = true;
    typedDigits = "";
    drawWakeTimeScreen();
}

void closeWakeTimeScreen() {
    settingWakeTime = false;
    drawAllButtons();
}

void saveWakeTime(int minutes) {
    wakeMinutes = minutes;
    settings.putInt("wake", wakeMinutes);
    // A new wake time can go off today, even if the old one already did.
    lastAlarmDay = -1;
    lastAlarmMinutes = -1;
    Serial.printf("[Dreo] Wake time %s\n", minutes < 0 ? "off" : formatMinutes(minutes).c_str());
}

void handleWakeTimeKeys(const Keyboard_Class::KeysState& keys) {
    if (keys.enter) {
        int minutes = typedMinutes();
        if (minutes >= 0) {
            saveWakeTime(minutes);
            closeWakeTimeScreen();
        }
        return;
    }
    if (keys.del && typedDigits.length() > 0) {
        typedDigits.remove(typedDigits.length() - 1);
    }
    for (char c : keys.word) {
        if (c == '`') {
            closeWakeTimeScreen();
            return;
        }
        if (c == 'x') {
            saveWakeTime(-1);
            closeWakeTimeScreen();
            return;
        }
        if (c >= '0' && c <= '9' && typedDigits.length() < 4) {
            typedDigits += c;
        }
    }
    drawWakeTimeScreen();
}

// Sends POWER once a day, HEAT_LEAD_MINUTES before the wake time.
void checkAlarm() {
    if (wakeMinutes < 0 || !clockIsSet()) {
        return;
    }
    time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    int nowMinutes = local.tm_hour * 60 + local.tm_min;
    if (nowMinutes != heaterOnMinutes() || local.tm_yday == lastAlarmDay) {
        return;
    }
    lastAlarmDay = local.tm_yday;
    lastAlarmMinutes = nowMinutes;
    Serial.printf("[Dreo] Alarm at %s\n", formatMinutes(nowMinutes).c_str());

    if (settingWakeTime) {
        sendFrame(POWER_FRAME);
    } else {
        pressButton(0, 0, "POWER", "Enter", true, POWER_FRAME);
    }
}

void handleRemoteKeys(const Keyboard_Class::KeysState& keys) {
    if (keys.enter) {
        pressButton(0, 0, "POWER", "Enter", true, POWER_FRAME);
    }

    // keys.word holds the character keys that are down right now
    for (char c : keys.word) {
        if (c == 'm') {
            pressButton(1, 0, "MODE", "m", false, MODE_FRAME);
        }
        if (c == 't') {
            pressButton(2, 0, "TIMER", "t", false, TIMER_FRAME);
        }
        if (c == ';') {
            pressButton(0, 1, "TEMP +", "; (up)", false, TEMP_UP_FRAME);
        }
        if (c == '.') {
            pressButton(1, 1, "TEMP -", ". (down)", false, TEMP_DOWN_FRAME);
        }
        if (c == 's') {
            pressButton(2, 1, "MUTE", "s", false, MUTE_FRAME);
        }
        if (c == 'r') {
            pressButton(0, 2, "LIGHTS", "r", false, LIGHTS_FRAME);
        }
        if (c == 'a') {
            openWakeTimeScreen();
            return;
        }
    }
}

void setup() {
    Serial.begin(115200);

    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);  // true = start the keyboard too
    // M5GFX 0.3.0 gives the Cardputer ADV panel a rotation offset of 1, so
    // rotation 0 is the 240 x 135 landscape screen with the keyboard below it.
    // Older M5Stack examples call setRotation(1), which is portrait here.
    M5Cardputer.Display.setRotation(0);

    IrSender.begin(DISABLE_LED_FEEDBACK);
    IrSender.setSendPin(IR_PIN);

    settings.begin("dreo", false);
    wakeMinutes = settings.getInt("wake", -1);

    // The Cardputer keeps reconnecting on its own if the Wi-Fi drops, and the
    // time server is asked again every hour.
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    configTzTime(TIME_ZONE, "pool.ntp.org", "time.google.com");

    drawAllButtons();
    Serial.printf("[Dreo] Ready. Wake time %s\n", wakeMinutes < 0 ? "off" : formatMinutes(wakeMinutes).c_str());
}

void loop() {
    M5Cardputer.update();

    if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
        Keyboard_Class::KeysState keys = M5Cardputer.Keyboard.keysState();
        if (settingWakeTime) {
            handleWakeTimeKeys(keys);
        } else {
            handleRemoteKeys(keys);
        }
    }

    checkAlarm();

    // Redraw the status when the minute changes or the clock gets set.
    if (!settingWakeTime && clockText() != drawnClockText) {
        drawStatus();
    }

    delay(10);
}
