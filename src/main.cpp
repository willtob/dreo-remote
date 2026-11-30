// Dreo heater remote on the M5Stack Cardputer ADV.
//
// The remote screen shows the seven buttons of the Dreo remote. Each one has
// a key on the Cardputer's keyboard, and the screen shows that key next to
// the button:
//
//   Enter       POWER
//   ; (up)      TEMP +
//   . (down)    TEMP -
//   m           MODE
//   t           TIMER
//   s           MUTE
//   l           LIGHTS (turns the heater's lights off)
//   a           open the wake time screen
//
// A key sends that button's code from the Cardputer's IR LED (GPIO 44), the
// same signal the heater's own remote sends.
//
// The wake alarm: the Cardputer sends POWER one hour before the wake time,
// every day. It joins the Wi-Fi in src/config.h to get the time. POWER
// toggles the heater, so the heater has to be off when the alarm goes.
//
// The wake time screen has these keys:
//
//   ; (up), . (down)     change the hours or the minutes
//   , (left), / (right)  move between the hours and the minutes
//   0 to 9               type the time
//   a                    turn the alarm off or on
//   Enter                save
//   `                    close without saving
//
// The screen dims after 30 seconds without a key and turns off after
// 2 minutes. The next key only turns it back on. The alarm still goes while
// the screen is off.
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

// The seven buttons, in the order of the remote.
enum ButtonId {
    BUTTON_POWER,
    BUTTON_TEMP_UP,
    BUTTON_TEMP_DOWN,
    BUTTON_MODE,
    BUTTON_TIMER,
    BUTTON_MUTE,
    BUTTON_LIGHTS,
    BUTTON_COUNT,
    NO_BUTTON = -1,
};

struct RemoteButton {
    const char* name;       // on the screen and in the serial log
    uint8_t key;            // the key that sends it
    const uint16_t* frame;  // the signal
    bool repeats;           // holding the key down sends it again
};

const RemoteButton BUTTONS[BUTTON_COUNT] = {
    {"POWER", KEY_ENTER, POWER_FRAME, false},
    {"TEMP +", ';', TEMP_UP_FRAME, true},
    {"TEMP -", '.', TEMP_DOWN_FRAME, true},
    {"MODE", 'm', MODE_FRAME, false},
    {"TIMER", 't', TIMER_FRAME, false},
    {"MUTE", 's', MUTE_FRAME, false},
    {"LIGHTS", 'l', LIGHTS_FRAME, false},
};

// The other keys.
const uint8_t KEY_WAKE_TIME = 'a';  // opens the wake time screen, and turns the alarm off or on there
const uint8_t KEY_UP = ';';         // the four keys with arrows printed on them
const uint8_t KEY_DOWN = '.';
const uint8_t KEY_LEFT = ',';
const uint8_t KEY_RIGHT = '/';
const uint8_t KEY_CANCEL = '`';

// ---------------------------------------------------------------------------
// The wake alarm.
// ---------------------------------------------------------------------------

const int HEAT_LEAD_MINUTES = 60;  // POWER goes this long before the wake time
const int MINUTES_PER_DAY = 24 * 60;
const int FIRST_WAKE_MINUTES = 7 * 60;  // the wake time screen shows 07:00 the first time

// After the alarm goes, the screen says so for this long. That covers the
// morning. In the evening the screen shows the next heater time again.
const long ALARM_NOTICE_SECONDS = 12L * 60 * 60;

Preferences settings;   // the wake time is kept in flash, under "dreo"
int wakeMinutes = -1;   // minutes after midnight, or -1 for no alarm
int rememberedWakeMinutes = FIRST_WAKE_MINUTES;  // the wake time saved last, kept while the alarm is off
int lastAlarmDay = -1;  // day of the year the alarm last went, so it goes once
int lastAlarmMinutes = -1;  // when the alarm last sent POWER, or -1 if it hasn't
time_t lastAlarmAt = 0;     // the same moment as a clock time

// The minute of the day when the alarm sends POWER for this wake time.
int heaterOnMinutes(int wake) {
    return (wake - HEAT_LEAD_MINUTES + MINUTES_PER_DAY) % MINUTES_PER_DAY;
}

// "06:30" for 390.
struct TimeText {
    char text[16];
};

TimeText formatMinutes(int minutes) {
    TimeText result;
    snprintf(result.text, sizeof(result.text), "%02d:%02d", minutes / 60, minutes % 60);
    return result;
}

// The clock starts at 1970 and jumps to the real time once the Cardputer
// reaches a time server. Any time after 2023 means it has.
bool clockIsSet() {
    return time(nullptr) > 1700000000;
}

// True for 12 hours after the alarm sent POWER.
bool alarmNoticeIsOn() {
    return lastAlarmMinutes >= 0 && time(nullptr) - lastAlarmAt < ALARM_NOTICE_SECONDS;
}

// ---------------------------------------------------------------------------
// What the screens show. The loop fills these in; the drawing code reads them.
// ---------------------------------------------------------------------------

// The status bar. pollStatus() refreshes these twice a second.
int clockMinutes = -1;   // the minute of the day, or -1 while the clock isn't set
int wifiBars = 0;        // 0 for no Wi-Fi, 1 to 4 for the signal strength
int batteryPercent = -1; // 0 to 100, or -1 if the board can't measure it

// The button sent last. Its cell stays lit for FLASH_MS and the status bar
// names it for SENT_NOTICE_MS.
const unsigned long FLASH_MS = 250;
const unsigned long SENT_NOTICE_MS = 2000;
int sentButton = NO_BUTTON;
unsigned long sentAtMs = 0;

bool flashIsOn() {
    return sentButton != NO_BUTTON && millis() - sentAtMs < FLASH_MS;
}

bool sentNoticeIsOn() {
    return sentButton != NO_BUTTON && millis() - sentAtMs < SENT_NOTICE_MS;
}

// The wake time screen. It edits a copy of the wake time, and Enter saves
// the copy.
enum Field { FIELD_HOURS, FIELD_MINUTES };

bool settingWakeTime = false;
int editHours = 0;
int editMinutes = 0;
bool editAlarmOn = true;        // when false, Enter turns the alarm off and keeps the time for later
Field editField = FIELD_HOURS;  // the part the up and down keys change
int digitsTyped = 0;            // digits typed into that part so far, 0 or 1
const int MINUTE_STEP = 5;      // up and down move the minutes this far

// ---------------------------------------------------------------------------
// Drawing. The screen is 240 x 135 pixels.
//
//   20:41  Sent MODE          Wi-Fi  battery     status bar
//   [Enter] POWER          [M] MODE              the buttons, each after its key
//   [up] [down] TEMP       [T] TIMER
//   [S] MUTE               [L] LIGHTS
//   [A] Wake 07:30              heat 06:30       the wake alarm
//
// Every screen is drawn into a canvas in memory and copied to the display in
// one go, so the display never shows a half-drawn screen.
// ---------------------------------------------------------------------------

const int SCREEN_W = 240;
const int SCREEN_H = 135;
const int STATUS_H = 20;
const int CELL_W = 116;
const int CELL_H = 26;
const int COLUMN_X[] = {3, 121};
const int ROW_Y[] = {23, 52, 81};
const int ALARM_Y = 110;
const int ALARM_H = 25;
const int KEY_H = 20;  // the height of a key badge

// The display's color format has 5 bits of red, 6 of green and 5 of blue.
constexpr uint16_t rgb(int red, int green, int blue) {
    return ((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3);
}

const uint16_t COLOR_BACKGROUND = rgb(0, 0, 0);
const uint16_t COLOR_BAR = rgb(26, 34, 46);         // the status bar and the alarm strip
const uint16_t COLOR_CELL = rgb(46, 58, 76);        // a button
const uint16_t COLOR_POWER = rgb(196, 36, 36);      // the POWER button
const uint16_t COLOR_TEXT = rgb(255, 255, 255);
const uint16_t COLOR_QUIET = rgb(150, 162, 178);    // labels and anything switched off
const uint16_t COLOR_KEY = rgb(214, 222, 232);      // a key badge
const uint16_t COLOR_DARK = rgb(12, 16, 24);        // text on a light fill
const uint16_t COLOR_ALARM = rgb(255, 184, 28);     // the wake time, and anything still waiting
const uint16_t COLOR_GOOD = rgb(72, 220, 120);      // sent
const uint16_t COLOR_BAD = rgb(255, 96, 80);        // off or missing

const lgfx::IFont* const FONT_BOLD = &fonts::FreeSansBold9pt7b;  // capitals 13 pixels tall
const lgfx::IFont* const FONT_PLAIN = &fonts::FreeSans9pt7b;
const lgfx::IFont* const FONT_SMALL = &fonts::DejaVu12;
const lgfx::IFont* const FONT_TIME = &fonts::FreeSansBold24pt7b;  // digits 34 pixels tall

M5Canvas canvas;
lgfx::LovyanGFX* gfx = &canvas;  // setup() points this at the display if the canvas doesn't fit in memory
bool screenDirty = true;         // the screen needs drawing again

// What the last drawing showed, so the loop can tell when one of them ends.
bool drawnFlash = false;
bool drawnSentNotice = false;
bool drawnAlarmNotice = false;

// Draws text with its baseline at y. The datum says which end x is.
void drawText(const char* text, int x, int y, const lgfx::IFont* font, uint16_t color,
              lgfx::textdatum_t datum = lgfx::textdatum_t::baseline_left) {
    gfx->setFont(font);
    gfx->setTextColor(color);
    gfx->setTextDatum(datum);
    gfx->drawString(text, x, y);
}

int textWidth(const char* text, const lgfx::IFont* font) {
    gfx->setFont(font);
    return gfx->textWidth(text);
}

// A key badge shows its label, or a drawing for the arrow keys and Enter.
enum KeySymbol { SYMBOL_NONE, SYMBOL_UP, SYMBOL_DOWN, SYMBOL_ENTER };

// Draws a key badge, a light box like a keycap, and returns its width. A lit
// badge is dark, for a cell that has turned white.
int drawKey(int x, int y, const char* label, KeySymbol symbol = SYMBOL_NONE, bool lit = false) {
    const lgfx::IFont* font = strlen(label) > 1 ? FONT_SMALL : FONT_BOLD;
    int width = 22;
    if (strlen(label) > 1) {
        width = textWidth(label, font) + 10;
    }
    uint16_t fill = lit ? COLOR_DARK : COLOR_KEY;
    uint16_t ink = lit ? COLOR_TEXT : COLOR_DARK;
    gfx->fillRoundRect(x, y, width, KEY_H, 4, fill);

    int middle = x + width / 2;
    if (symbol == SYMBOL_UP) {
        gfx->fillTriangle(middle, y + 5, middle - 6, y + 14, middle + 6, y + 14, ink);
    } else if (symbol == SYMBOL_DOWN) {
        gfx->fillTriangle(middle, y + 14, middle - 6, y + 5, middle + 6, y + 5, ink);
    } else if (symbol == SYMBOL_ENTER) {
        // The bent arrow printed on Enter keys. It goes down, then left.
        gfx->fillRect(x + 15, y + 4, 2, 8, ink);
        gfx->fillRect(x + 9, y + 10, 8, 2, ink);
        gfx->fillTriangle(x + 4, y + 11, x + 9, y + 6, x + 9, y + 16, ink);
    } else {
        int baseline = strlen(label) > 1 ? y + 14 : y + 16;
        drawText(label, middle, baseline, font, ink, lgfx::textdatum_t::baseline_center);
    }
    return width;
}

// The top line has the time, a message, the Wi-Fi signal and the battery.
void drawStatusBar() {
    gfx->fillRect(0, 0, SCREEN_W, STATUS_H, COLOR_BAR);

    if (clockMinutes >= 0) {
        drawText(formatMinutes(clockMinutes).text, 5, 16, FONT_BOLD, COLOR_TEXT);
    } else {
        drawText("--:--", 5, 16, FONT_BOLD, COLOR_QUIET);
    }

    // One message at a time. The button just sent comes first.
    if (drawnSentNotice) {
        char message[24];
        snprintf(message, sizeof(message), "Sent %s", BUTTONS[sentButton].name);
        drawText(message, 62, 16, FONT_PLAIN, COLOR_GOOD);
    } else if (settingWakeTime) {
        drawText("Wake time", 62, 16, FONT_PLAIN, COLOR_ALARM);
    } else if (clockMinutes < 0) {
        drawText(wifiBars > 0 ? "Getting time" : "Joining Wi-Fi", 62, 16, FONT_PLAIN, COLOR_ALARM);
    }

    // The Wi-Fi signal is four bars, lit by its strength. A red line crosses
    // them out when there is no Wi-Fi.
    const int wifiX = 193;
    for (int bar = 0; bar < 4; bar++) {
        int height = 4 + bar * 3;
        uint16_t color = bar < wifiBars ? COLOR_TEXT : COLOR_CELL;
        gfx->fillRect(wifiX + bar * 4, 16 - height, 3, height, color);
    }
    if (wifiBars == 0) {
        gfx->drawLine(wifiX, 4, wifiX + 14, 16, COLOR_BAD);
        gfx->drawLine(wifiX + 1, 4, wifiX + 15, 16, COLOR_BAD);
    }

    // The battery is green down to 50%, amber down to 20% and red below.
    if (batteryPercent >= 0) {
        const int batteryX = 214;
        uint16_t color = COLOR_GOOD;
        if (batteryPercent < 20) {
            color = COLOR_BAD;
        } else if (batteryPercent < 50) {
            color = COLOR_ALARM;
        }
        gfx->drawRect(batteryX, 5, 20, 11, COLOR_QUIET);
        gfx->fillRect(batteryX + 20, 8, 2, 5, COLOR_QUIET);
        int fillWidth = batteryPercent * 16 / 100;
        if (fillWidth < 2) {
            fillWidth = 2;  // an empty battery still shows a red sliver
        }
        gfx->fillRect(batteryX + 2, 7, fillWidth, 7, color);
    }
}

// Draws one button's cell, its key badge first and then its name. The cell
// is white while the button is being sent.
void drawButtonCell(int column, int row, ButtonId id, const char* keyLabel, KeySymbol symbol = SYMBOL_NONE) {
    int x = COLUMN_X[column];
    int y = ROW_Y[row];
    bool lit = drawnFlash && sentButton == id;

    uint16_t fill = COLOR_CELL;
    if (id == BUTTON_POWER) {
        fill = COLOR_POWER;
    }
    if (lit) {
        fill = COLOR_TEXT;
    }
    gfx->fillRoundRect(x, y, CELL_W, CELL_H, 5, fill);

    int keyWidth = drawKey(x + 3, y + 3, keyLabel, symbol, lit);
    drawText(BUTTONS[id].name, x + 3 + keyWidth + 6, y + 19, FONT_BOLD, lit ? COLOR_DARK : COLOR_TEXT);
}

// TEMP + and TEMP - share one cell, with an arrow badge each. They sit on
// the up and down arrow keys.
void drawTempCell(int column, int row) {
    int x = COLUMN_X[column];
    int y = ROW_Y[row];
    bool upLit = drawnFlash && sentButton == BUTTON_TEMP_UP;
    bool downLit = drawnFlash && sentButton == BUTTON_TEMP_DOWN;
    bool lit = upLit || downLit;

    gfx->fillRoundRect(x, y, CELL_W, CELL_H, 5, lit ? COLOR_TEXT : COLOR_CELL);
    int upWidth = drawKey(x + 3, y + 3, "", SYMBOL_UP, upLit);
    int downWidth = drawKey(x + 3 + upWidth + 3, y + 3, "", SYMBOL_DOWN, downLit);
    drawText("TEMP", x + 3 + upWidth + 3 + downWidth + 6, y + 19, FONT_BOLD, lit ? COLOR_DARK : COLOR_TEXT);
}

// The bottom line has the wake time on the left. On the right it shows when
// the heater turns on, or when the alarm sent POWER.
void drawAlarmStrip() {
    const int x = 3;
    const int y = ALARM_Y;
    const int right = SCREEN_W - 9;
    const int baseline = y + 18;

    gfx->fillRoundRect(x, y, SCREEN_W - 6, ALARM_H, 5, COLOR_BAR);
    int textX = x + 3 + drawKey(x + 3, y + 2, "A") + 6;

    if (wakeMinutes < 0) {
        drawText("No wake time", textX, baseline, FONT_PLAIN, COLOR_QUIET);
        return;
    }

    drawText("Wake", textX, baseline, FONT_PLAIN, COLOR_QUIET);
    textX += textWidth("Wake ", FONT_PLAIN);
    drawText(formatMinutes(wakeMinutes).text, textX, baseline, FONT_BOLD, COLOR_ALARM);

    char detail[24];
    if (clockMinutes < 0) {
        // Without the time the alarm can't go.
        drawText("no clock", right, baseline, FONT_PLAIN, COLOR_BAD, lgfx::textdatum_t::baseline_right);
    } else if (drawnAlarmNotice) {
        snprintf(detail, sizeof(detail), "sent %s", formatMinutes(lastAlarmMinutes).text);
        drawText(detail, right, baseline, FONT_PLAIN, COLOR_GOOD, lgfx::textdatum_t::baseline_right);
    } else {
        snprintf(detail, sizeof(detail), "heat %s", formatMinutes(heaterOnMinutes(wakeMinutes)).text);
        drawText(detail, right, baseline, FONT_PLAIN, COLOR_TEXT, lgfx::textdatum_t::baseline_right);
    }
}

void drawRemoteScreen() {
    drawButtonCell(0, 0, BUTTON_POWER, "", SYMBOL_ENTER);
    drawTempCell(0, 1);
    drawButtonCell(0, 2, BUTTON_MUTE, "S");
    drawButtonCell(1, 0, BUTTON_MODE, "M");
    drawButtonCell(1, 1, BUTTON_TIMER, "T");
    drawButtonCell(1, 2, BUTTON_LIGHTS, "L");
    drawAlarmStrip();
}

// Draws one entry of the key legend, a badge and what it does, and returns
// the x for the next entry.
int drawLegend(int x, int y, const char* keyLabel, KeySymbol symbol, const char* action) {
    x += drawKey(x, y, keyLabel, symbol) + 4;
    drawText(action, x, y + 15, FONT_SMALL, COLOR_TEXT);
    return x + textWidth(action, FONT_SMALL) + 18;
}

// The wake time screen shows the time in large digits, with a box on the
// part the arrow keys change. Under it are the heater time and the keys.
void drawWakeTimeScreen() {
    const int centerX = SCREEN_W / 2;
    const int baseline = 72;  // of the large digits

    char hours[8];
    char minutes[8];
    snprintf(hours, sizeof(hours), "%02d", editHours);
    snprintf(minutes, sizeof(minutes), "%02d", editMinutes);

    // Every digit of this font is the same width, so the layout stays put.
    int fieldWidth = textWidth("00", FONT_TIME);
    int hoursX = centerX - 14 - fieldWidth;
    int minutesX = centerX + 14;
    int boxX = (editField == FIELD_HOURS ? hoursX : minutesX) - 5;
    int boxMiddle = boxX + (fieldWidth + 10) / 2;

    uint16_t accent = editAlarmOn ? COLOR_ALARM : COLOR_QUIET;
    uint16_t digits = editAlarmOn ? COLOR_TEXT : COLOR_QUIET;

    // The box, with an arrow above and below it for the up and down keys,
    // and an arrow at each side of the time for the left and right keys.
    gfx->fillRoundRect(boxX, baseline - 39, fieldWidth + 10, 44, 6, accent);
    gfx->fillTriangle(boxMiddle, 23, boxMiddle - 6, 29, boxMiddle + 6, 29, accent);
    gfx->fillTriangle(boxMiddle, 87, boxMiddle - 6, 81, boxMiddle + 6, 81, accent);
    gfx->fillTriangle(28, baseline - 17, 35, baseline - 23, 35, baseline - 11, COLOR_CELL);
    gfx->fillTriangle(212, baseline - 17, 205, baseline - 23, 205, baseline - 11, COLOR_CELL);

    drawText(hours, hoursX, baseline, FONT_TIME, editField == FIELD_HOURS ? COLOR_DARK : digits);
    drawText(":", centerX + 1, baseline, FONT_TIME, digits, lgfx::textdatum_t::baseline_center);
    drawText(minutes, minutesX, baseline, FONT_TIME, editField == FIELD_MINUTES ? COLOR_DARK : digits);

    if (editAlarmOn) {
        char detail[32];
        int heaterOn = heaterOnMinutes(editHours * 60 + editMinutes);
        snprintf(detail, sizeof(detail), "Heater on at %s", formatMinutes(heaterOn).text);
        drawText(detail, centerX, 105, FONT_PLAIN, COLOR_ALARM, lgfx::textdatum_t::baseline_center);
    } else {
        drawText("Alarm off", centerX, 105, FONT_PLAIN, COLOR_BAD, lgfx::textdatum_t::baseline_center);
    }

    int x = 6;
    x = drawLegend(x, 113, "", SYMBOL_ENTER, "Save");
    x = drawLegend(x, 113, "Esc", SYMBOL_NONE, "Cancel");
    drawLegend(x, 113, "A", SYMBOL_NONE, editAlarmOn ? "Off" : "On");
}

// ---------------------------------------------------------------------------
// The screen's light. It dims after 30 seconds without a key and turns off
// after 2 minutes, so the Cardputer can sit by the bed all night.
// ---------------------------------------------------------------------------

enum ScreenLight { LIGHT_FULL, LIGHT_DIM, LIGHT_OFF };

const uint8_t BRIGHTNESS_FULL = 128;  // out of 255
const uint8_t BRIGHTNESS_DIM = 48;    // still readable, because keys act on a dim screen
const unsigned long DIM_AFTER_MS = 30UL * 1000;
const unsigned long OFF_AFTER_MS = 120UL * 1000;

ScreenLight screenLight = LIGHT_FULL;
unsigned long lastKeyMs = 0;

void setScreenLight(ScreenLight light) {
    if (light == screenLight) {
        return;
    }
    screenLight = light;
    uint8_t brightness = BRIGHTNESS_FULL;
    if (light == LIGHT_DIM) {
        brightness = BRIGHTNESS_DIM;
    } else if (light == LIGHT_OFF) {
        brightness = 0;
    }
    M5Cardputer.Display.setBrightness(brightness);
    screenDirty = true;
}

// Draws the whole screen and copies it to the display. Nothing is drawn
// while the screen is off; it is drawn when a key turns it back on.
void render() {
    if (screenLight == LIGHT_OFF) {
        screenDirty = true;
        return;
    }
    drawnFlash = flashIsOn();
    drawnSentNotice = sentNoticeIsOn();
    drawnAlarmNotice = alarmNoticeIsOn();

    gfx->startWrite();
    gfx->fillScreen(COLOR_BACKGROUND);
    drawStatusBar();
    if (settingWakeTime) {
        drawWakeTimeScreen();
    } else {
        drawRemoteScreen();
    }
    gfx->endWrite();

    if (gfx == &canvas) {
        canvas.pushSprite(&M5Cardputer.Display, 0, 0);
    }
    screenDirty = false;
}

// ---------------------------------------------------------------------------
// Sending.
// ---------------------------------------------------------------------------

// Sends one button press: the frame 4 times, 8 ms apart.
void sendFrame(const uint16_t frame[]) {
    for (int i = 0; i < FRAMES_PER_PRESS; i++) {
        IrSender.sendRaw(frame, FRAME_LENGTH, CARRIER_KHZ);
        delay(PAUSE_BETWEEN_FRAMES_MS);
    }
}

// Lights the button on the screen, then sends its frame. The loop puts the
// button back after FLASH_MS.
void sendButton(ButtonId id) {
    sentButton = id;
    sentAtMs = millis();
    render();  // show the lit button first, because the frames take 110 ms
    sendFrame(BUTTONS[id].frame);
    Serial.printf("[Dreo] Sent %s\n", BUTTONS[id].name);
    sentAtMs = millis();
}

// ---------------------------------------------------------------------------
// The wake time.
// ---------------------------------------------------------------------------

void saveWakeTime(int minutes) {
    if (minutes != wakeMinutes) {
        // A new wake time can go off today, even if the old one already did.
        lastAlarmDay = -1;
        lastAlarmMinutes = -1;
    }
    wakeMinutes = minutes;
    settings.putInt("wake", wakeMinutes);
    if (minutes >= 0) {
        rememberedWakeMinutes = minutes;
        settings.putInt("remembered", rememberedWakeMinutes);
    }
    Serial.printf("[Dreo] Wake time %s\n", minutes < 0 ? "off" : formatMinutes(minutes).text);
}

// Opens the wake time screen on the wake time, or on the one saved last if
// the alarm is off. Enter then turns the alarm on.
void openWakeTimeScreen() {
    int minutes = wakeMinutes >= 0 ? wakeMinutes : rememberedWakeMinutes;
    editHours = minutes / 60;
    editMinutes = minutes % 60;
    editAlarmOn = true;
    editField = FIELD_HOURS;
    digitsTyped = 0;
    settingWakeTime = true;
    screenDirty = true;
}

void closeWakeTimeScreen() {
    settingWakeTime = false;
    screenDirty = true;
}

void selectField(Field field) {
    editField = field;
    digitsTyped = 0;
}

// Up or down on the wake time screen. Hours move by 1 and minutes move to
// the next multiple of 5. Both wrap around.
void stepField(bool up) {
    digitsTyped = 0;
    if (editField == FIELD_HOURS) {
        editHours = (editHours + (up ? 1 : 23)) % 24;
    } else if (up) {
        editMinutes = (editMinutes / MINUTE_STEP + 1) * MINUTE_STEP % 60;
    } else {
        editMinutes = ((editMinutes + MINUTE_STEP - 1) / MINUTE_STEP - 1) * MINUTE_STEP;
        if (editMinutes < 0) {
            editMinutes += 60;
        }
    }
}

// A digit typed on the wake time screen. Two digits fill the hours, then the
// box moves to the minutes, so 0730 still sets 07:30. A first digit that
// can't start a two-digit number fills the part alone, so 7 is 07.
void typeDigit(int digit) {
    int& value = editField == FIELD_HOURS ? editHours : editMinutes;
    int highest = editField == FIELD_HOURS ? 23 : 59;

    if (digitsTyped == 1) {
        if (value * 10 + digit > highest) {
            return;  // 27 isn't an hour, so wait for a digit that fits
        }
        value = value * 10 + digit;
    } else {
        value = digit;
        if (digit * 10 <= highest) {
            digitsTyped = 1;
            return;
        }
    }

    // The part is full.
    digitsTyped = 0;
    if (editField == FIELD_HOURS) {
        editField = FIELD_MINUTES;
    }
}

// Handles a key on the wake time screen. Returns true if holding the key
// down repeats it.
bool handleWakeTimeKey(uint8_t key) {
    screenDirty = true;

    if (key == KEY_ENTER) {
        saveWakeTime(editAlarmOn ? editHours * 60 + editMinutes : -1);
        closeWakeTimeScreen();
    } else if (key == KEY_CANCEL) {
        closeWakeTimeScreen();
    } else if (key == KEY_WAKE_TIME) {
        editAlarmOn = !editAlarmOn;
    } else if (key == KEY_UP || key == KEY_DOWN) {
        stepField(key == KEY_UP);
        return true;
    } else if (key == KEY_LEFT || key == KEY_BACKSPACE) {
        selectField(FIELD_HOURS);
    } else if (key == KEY_RIGHT) {
        selectField(FIELD_MINUTES);
    } else if (key >= '0' && key <= '9') {
        typeDigit(key - '0');
    }
    return false;
}

// Handles a key on the remote screen. Returns true if holding the key down
// repeats it.
bool handleRemoteKey(uint8_t key) {
    if (key == KEY_WAKE_TIME) {
        openWakeTimeScreen();
        return false;
    }
    for (int id = 0; id < BUTTON_COUNT; id++) {
        if (BUTTONS[id].key == key) {
            sendButton((ButtonId)id);
            return BUTTONS[id].repeats;
        }
    }
    return false;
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
    if (nowMinutes != heaterOnMinutes(wakeMinutes) || local.tm_yday == lastAlarmDay) {
        return;
    }
    lastAlarmDay = local.tm_yday;
    lastAlarmMinutes = nowMinutes;
    lastAlarmAt = now;
    Serial.printf("[Dreo] Alarm at %s\n", formatMinutes(nowMinutes).text);

    sendButton(BUTTON_POWER);
    screenDirty = true;
}

// ---------------------------------------------------------------------------
// The keyboard.
//
// A key acts once, when it goes down. The keyboard reports every key that is
// down, so the keys from the last pass are kept and only new ones act. A
// second key pressed while the first is still down can't send the first one
// again. Shift, Fn and the other modifiers change nothing.
// ---------------------------------------------------------------------------

const int MAX_KEYS_DOWN = 8;
const unsigned long REPEAT_DELAY_MS = 500;         // hold a key this long before it repeats
const unsigned long REPEAT_EVERY_MS = 300;         // then a remote button repeats this often
const unsigned long REPEAT_EVERY_EDIT_MS = 120;    // and the wake time moves this often
const int MAX_REPEATS = 40;                        // a key that reads as stuck stops repeating

uint8_t keysDown[MAX_KEYS_DOWN];
int keysDownCount = 0;

bool repeating = false;  // a key that repeats is down
uint8_t repeatKey = 0;
unsigned long repeatAtMs = 0;
int repeatsDone = 0;

bool contains(const uint8_t keys[], int count, uint8_t key) {
    for (int i = 0; i < count; i++) {
        if (keys[i] == key) {
            return true;
        }
    }
    return false;
}

bool handleKey(uint8_t key) {
    if (settingWakeTime) {
        return handleWakeTimeKey(key);
    }
    return handleRemoteKey(key);
}

void readKeyboard() {
    uint8_t keysNow[MAX_KEYS_DOWN];
    int keysNowCount = 0;
    for (const auto& position : M5Cardputer.Keyboard.keyList()) {
        if (keysNowCount < MAX_KEYS_DOWN) {
            keysNow[keysNowCount++] = M5Cardputer.Keyboard.getKeyValue(position).value_first;
        }
    }

    for (int i = 0; i < keysNowCount; i++) {
        uint8_t key = keysNow[i];
        if (contains(keysDown, keysDownCount, key)) {
            continue;
        }
        // A new key. If the screen was off, the key only turns it on, because
        // nobody should send POWER from a screen they can't read.
        bool screenWasOff = screenLight == LIGHT_OFF;
        lastKeyMs = millis();
        setScreenLight(LIGHT_FULL);
        repeating = false;
        if (screenWasOff) {
            continue;
        }
        if (handleKey(key)) {
            repeating = true;
            repeatKey = key;
            repeatAtMs = millis() + REPEAT_DELAY_MS;
            repeatsDone = 0;
        }
    }

    if (repeating && !contains(keysNow, keysNowCount, repeatKey)) {
        repeating = false;
    }
    if (repeating && (long)(millis() - repeatAtMs) >= 0) {
        lastKeyMs = millis();
        setScreenLight(LIGHT_FULL);
        repeating = handleKey(repeatKey) && ++repeatsDone < MAX_REPEATS;
        repeatAtMs = millis() + (settingWakeTime ? REPEAT_EVERY_EDIT_MS : REPEAT_EVERY_MS);
    }

    keysDownCount = keysNowCount;
    for (int i = 0; i < keysNowCount; i++) {
        keysDown[i] = keysNow[i];
    }
}

// Dims the screen, then turns it off, as the time since the last key grows.
void updateScreenLight() {
    unsigned long idleMs = millis() - lastKeyMs;
    if (idleMs >= OFF_AFTER_MS) {
        if (screenLight != LIGHT_OFF && settingWakeTime) {
            closeWakeTimeScreen();  // an unsaved wake time is dropped
        }
        setScreenLight(LIGHT_OFF);
    } else if (idleMs >= DIM_AFTER_MS) {
        setScreenLight(LIGHT_DIM);
    }
}

// ---------------------------------------------------------------------------
// The status bar's numbers.
// ---------------------------------------------------------------------------

const unsigned long STATUS_EVERY_MS = 500;
const unsigned long BATTERY_EVERY_MS = 10UL * 1000;

// Reads the clock, the Wi-Fi signal and the battery, and asks for a new
// drawing if one of them changed.
void pollStatus() {
    static unsigned long statusAtMs = 0;
    static unsigned long batteryAtMs = 0;
    static bool polled = false;

    unsigned long nowMs = millis();
    if (polled && nowMs - statusAtMs < STATUS_EVERY_MS) {
        return;
    }
    statusAtMs = nowMs;

    int minutes = -1;
    if (clockIsSet()) {
        time_t now = time(nullptr);
        struct tm local;
        localtime_r(&now, &local);
        minutes = local.tm_hour * 60 + local.tm_min;
    }

    int bars = 0;
    if (WiFi.status() == WL_CONNECTED) {
        int signal = WiFi.RSSI();  // dBm, closer to 0 is stronger
        bars = signal >= -55 ? 4 : signal >= -67 ? 3 : signal >= -78 ? 2 : 1;
    }

    int battery = batteryPercent;
    if (!polled || nowMs - batteryAtMs >= BATTERY_EVERY_MS) {
        batteryAtMs = nowMs;
        battery = M5Cardputer.Power.getBatteryLevel();
        if (battery < 0) {
            battery = -1;
        }
    }
    polled = true;

    if (minutes != clockMinutes || bars != wifiBars || battery != batteryPercent) {
        clockMinutes = minutes;
        wifiBars = bars;
        batteryPercent = battery;
        screenDirty = true;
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
    M5Cardputer.Display.setBrightness(BRIGHTNESS_FULL);

    // The canvas takes 65 KB. The Cardputer ADV has no PSRAM, so it goes in
    // the main memory. If it doesn't fit, draw straight to the display.
    canvas.setPsram(false);
    canvas.setColorDepth(16);
    if (canvas.createSprite(SCREEN_W, SCREEN_H) == nullptr) {
        Serial.println("[Dreo] No memory for the canvas. Drawing to the display.");
        gfx = &M5Cardputer.Display;
    }

    IrSender.begin(DISABLE_LED_FEEDBACK);
    IrSender.setSendPin(IR_PIN);

    settings.begin("dreo", false);
    wakeMinutes = settings.getInt("wake", -1);
    rememberedWakeMinutes = settings.getInt("remembered", wakeMinutes >= 0 ? wakeMinutes : FIRST_WAKE_MINUTES);

    // The Cardputer keeps reconnecting on its own if the Wi-Fi drops, and the
    // time server is asked again every hour.
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    configTzTime(TIME_ZONE, "pool.ntp.org", "time.google.com");

    lastKeyMs = millis();
    pollStatus();
    render();
    Serial.printf("[Dreo] Ready. Wake time %s\n", wakeMinutes < 0 ? "off" : formatMinutes(wakeMinutes).text);
}

void loop() {
    M5Cardputer.update();

    readKeyboard();
    checkAlarm();
    updateScreenLight();
    pollStatus();

    // Draw again when a lit button, a "Sent" message or the alarm's "sent"
    // note has run out.
    if (sentButton != NO_BUTTON && millis() - sentAtMs >= SENT_NOTICE_MS) {
        sentButton = NO_BUTTON;
    }
    if (drawnFlash != flashIsOn() || drawnSentNotice != sentNoticeIsOn() || drawnAlarmNotice != alarmNoticeIsOn()) {
        screenDirty = true;
    }
    if (screenDirty) {
        render();
    }

    delay(10);
}
