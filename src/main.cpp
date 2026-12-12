// Heater and AC remote on the M5Stack Cardputer ADV.
//
// Tab switches between two remote screens: the Dreo heater and a Daitsu air
// conditioner. The tabs in the status bar show which one is open.
//
// The heater screen shows the seven buttons of the Dreo remote. Each one has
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
//   a           open the alarm list
//   w           show the Cardputer's IP address, for the phone page
//   u           look for a new build on GitHub, see updater.h
//   - and +     make the screen darker or brighter, on every screen
//
// A key sends that button's code from the Cardputer's IR LED (GPIO 44), the
// same signal the heater's own remote sends.
//
// The wake alarm has four wake times: School, Late, Weekend and Custom. Each
// evening you pick one for the next morning, and the Cardputer sends POWER
// one hour before it. After it goes, nothing is picked, so a morning without
// a pick has no alarm. In place of a wake time, the timer sends POWER after
// a number of hours and minutes. The Cardputer joins the Wi-Fi saved from
// src/config.h to get the time. POWER toggles the heater, so the heater has
// to be off when the alarm goes.
//
// The alarm list has these keys:
//
//   1, 2, 3              pick School, Late or Weekend and close
//   4                    set the Custom time, then Enter picks it
//   0                    no alarm, and close
//   arrow keys           move the box, and Enter picks the boxed one
//   e                    change the boxed wake time
//   t                    open the timer
//   ` or a               close without a change
//
// The time screen changes a wake time or the timer's length:
//
//   ; (up), . (down)     change the hours or the minutes
//   , (left), / (right)  move between the hours and the minutes
//   0 to 9               type the time
//   Enter                save, or pick Custom, or start the timer
//   `                    go back without saving
//
// A phone on the same Wi-Fi can do all of this at http://dreoremote.local/.
// See "The phone page" below.
//
// The screen dims after 30 seconds without a key and turns off after
// 2 minutes. The next key only turns it back on. The alarm still goes while
// the screen is off.
//
// The codes come from the Flipper Zero IR database
// (Lucaslhm/Flipper-IRDB, Heaters/Dreo). POWER was confirmed on a Dreo
// Atom 316 on 2026-11-30.
//
// The AC screen keeps the AC's settings and sends all of them with every
// change, like the AC's own remote. The frame is built in gree_ac.h. Its keys:
//
//   Enter       POWER
//   ; (up)      temperature up
//   . (down)    temperature down
//   m           MODE: auto, cool, dry, fan, heat
//   f           FAN: auto, low, medium, high
//   s           SWING on or off
//   l           LIGHT on the indoor unit on or off
//   t           TURBO on or off
//
// POWER sends at once. The other keys change the screen at once and send
// 0.4 seconds after the last key, so holding a key sends one frame at the
// end. While the AC is off, changes are kept and go with the next POWER.

#define DISABLE_CODE_FOR_RECEIVER  // we only send, never receive
#define SEND_PWM_BY_TIMER          // the ESP32 makes the 38 kHz carrier in hardware

#include <M5Cardputer.h>
#include <IRremote.hpp>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <time.h>

#include "gree_ac.h"
#include "updater.h"
#include "web_page.h"

// src/config.h has the Wi-Fi name and password. A build made with it copies
// them to flash, so a build made without it, like the ones GitHub makes,
// still joins the Wi-Fi. See loadNetworkSettings().
#if __has_include("config.h")
#include "config.h"
#define HAVE_CONFIG_H 1
#endif

// The GitHub Action sets this to the build's number. A build made on a
// computer is build 0.
#ifndef FIRMWARE_BUILD
#define FIRMWARE_BUILD 0
#endif

const char* const DEFAULT_TIME_ZONE = "CET-1CEST,M3.5.0,M10.5.0/3";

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
    const char* urlName;    // in the phone page's URLs
};

const RemoteButton BUTTONS[BUTTON_COUNT] = {
    {"POWER", KEY_ENTER, POWER_FRAME, false, "power"},
    {"TEMP +", ';', TEMP_UP_FRAME, true, "temp_up"},
    {"TEMP -", '.', TEMP_DOWN_FRAME, true, "temp_down"},
    {"MODE", 'm', MODE_FRAME, false, "mode"},
    {"TIMER", 't', TIMER_FRAME, false, "timer"},
    {"MUTE", 's', MUTE_FRAME, false, "mute"},
    {"LIGHTS", 'l', LIGHTS_FRAME, false, "lights"},
};

// The other keys.
const uint8_t KEY_ALARM = 'a';      // opens the alarm list, and closes it again
const uint8_t KEY_EDIT = 'e';       // on the alarm list, changes the boxed wake time
const uint8_t KEY_TIMER = 't';      // on the alarm list, opens the timer
const uint8_t KEY_ADDRESS = 'w';    // shows the IP address for the phone page
const uint8_t KEY_UPDATE = 'u';     // looks for a new build on GitHub
const uint8_t KEY_DIMMER = '-';     // makes the screen darker
const uint8_t KEY_BRIGHTER = '=';   // makes the screen brighter. The key has + printed on it.
const uint8_t KEY_UP = ';';         // the four keys with arrows printed on them
const uint8_t KEY_DOWN = '.';
const uint8_t KEY_LEFT = ',';
const uint8_t KEY_RIGHT = '/';
const uint8_t KEY_CANCEL = '`';
const uint8_t KEY_SWITCH_DEVICE = KEY_TAB;

// The two remote screens.
enum Device { DEVICE_HEATER, DEVICE_AC, DEVICE_COUNT };
const char* const DEVICE_NAMES[DEVICE_COUNT] = {"Heater", "AC"};
Device currentDevice = DEVICE_HEATER;

// ---------------------------------------------------------------------------
// The air conditioner.
// ---------------------------------------------------------------------------

// The parts of the AC screen. A key changes one of them.
enum AcItem {
    AC_POWER,
    AC_TEMP_UP,
    AC_TEMP_DOWN,
    AC_MODE,
    AC_FAN,
    AC_SWING,
    AC_LIGHT,
    AC_TURBO,
    AC_ITEM_COUNT,
};

const char* const AC_ITEM_NAMES[AC_ITEM_COUNT] = {"POWER", "TEMP", "TEMP", "MODE", "FAN", "SWING", "LIGHT", "TURBO"};
const char* const AC_MODE_NAMES[gree::MODE_COUNT] = {"Auto", "Cool", "Dry", "Fan", "Heat"};
const char* const AC_FAN_NAMES[gree::FAN_COUNT] = {"Auto", "Low", "Med", "High"};

// The AC's settings, as the Cardputer last sent them. Kept in flash under
// "ac". The light starts on, because the AC's own remote leaves it on.
gree::State ac = {false, gree::MODE_COOL, 24, gree::FAN_AUTO, false, true, false};

// Changes other than POWER wait this long for another key before they send.
const unsigned long AC_SEND_DELAY_MS = 400;
bool acSendPending = false;
unsigned long acSendAtMs = 0;
AcItem acPendingItem = AC_POWER;

// ---------------------------------------------------------------------------
// The wake alarm.
// ---------------------------------------------------------------------------

const int HEAT_LEAD_MINUTES = 60;  // POWER goes this long before the wake time
const int MINUTES_PER_DAY = 24 * 60;

// The four wake times. Each evening one of them is picked for the next
// morning. Custom is for a one-off time, so picking it asks for the time
// first. They are kept in flash as "wake0" to "wake3".
enum PresetId { PRESET_SCHOOL, PRESET_LATE, PRESET_WEEKEND, PRESET_CUSTOM, PRESET_COUNT, NO_PRESET = -1 };
const char* const PRESET_NAMES[PRESET_COUNT] = {"School", "Late", "Weekend", "Custom"};
const int DEFAULT_WAKE_MINUTES[PRESET_COUNT] = {6 * 60, 8 * 60, 9 * 60, 7 * 60};
int presetWake[PRESET_COUNT] = {6 * 60, 8 * 60, 9 * 60, 7 * 60};  // minutes after midnight

// In place of a wake time, the timer sends POWER a number of hours and
// minutes from when it starts. It is picked like a wake time, so a timer
// replaces the alarm and the alarm replaces a timer.
const int ARMED_TIMER = PRESET_COUNT;
const int DEFAULT_TIMER_MINUTES = 60;
int timerMinutes = DEFAULT_TIMER_MINUTES;  // the length used last, kept in flash as "timerMin"

// What is picked, a PresetId or ARMED_TIMER, and when it sends POWER. For a
// wake time, the moment is 0 until the clock is set. Both are kept in flash
// as "armed" and "armedAt", so a restart keeps the pick.
int armedPreset = NO_PRESET;
time_t armedAt = 0;

const char* armedName() {
    return armedPreset == ARMED_TIMER ? "Timer" : PRESET_NAMES[armedPreset];
}

// After a restart, the alarm still goes if it is up to 15 minutes late.
// Later than that it is dropped, because the heater would come on long after
// the wake time.
const long LATE_LIMIT_SECONDS = 15L * 60;

// After the alarm goes, the screen says so for this long. That covers the
// morning.
const long ALARM_NOTICE_SECONDS = 12L * 60 * 60;

Preferences settings;       // everything in flash is kept under "dreo"

// The Wi-Fi, the time zone and the phone page's PIN, from flash. They are
// kept as "ssid", "pass", "tz" and "pin". loadNetworkSettings() fills them in.
String wifiSsid;
String wifiPassword;
String timeZone;
String webPin;  // empty for no PIN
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

// The minute of the day of a clock time, like 390 for 06:30.
int localMinutes(time_t moment) {
    struct tm local;
    localtime_r(&moment, &local);
    return local.tm_hour * 60 + local.tm_min;
}

// The next time the clock reads this minute of the day, today or tomorrow.
// mktime() takes care of a day when summer time starts or ends.
time_t nextTimeOfDay(int minutes) {
    time_t now = time(nullptr);
    struct tm when;
    localtime_r(&now, &when);
    when.tm_hour = minutes / 60;
    when.tm_min = minutes % 60;
    when.tm_sec = 0;
    when.tm_isdst = -1;
    time_t at = mktime(&when);
    if (at <= now) {
        when.tm_mday += 1;
        when.tm_hour = minutes / 60;
        when.tm_min = minutes % 60;
        when.tm_sec = 0;
        when.tm_isdst = -1;
        at = mktime(&when);
    }
    return at;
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

// What was sent last. Its cell stays lit for FLASH_MS and the status bar
// names it for SENT_NOTICE_MS.
const unsigned long FLASH_MS = 250;
const unsigned long SENT_NOTICE_MS = 2000;
const int NO_ITEM = -1;
Device sentDevice = DEVICE_HEATER;
int sentItem = NO_ITEM;  // a ButtonId for the heater, an AcItem for the AC
const char* sentName = "";
unsigned long sentAtMs = 0;

void markSent(Device device, int item, const char* name) {
    sentDevice = device;
    sentItem = item;
    sentName = name;
    sentAtMs = millis();
}

bool flashIsOn() {
    return sentItem != NO_ITEM && millis() - sentAtMs < FLASH_MS;
}

bool sentNoticeIsOn() {
    return sentItem != NO_ITEM && millis() - sentAtMs < SENT_NOTICE_MS;
}

// A short message in the status bar, like the IP address after the W key.
const unsigned long ADDRESS_NOTICE_MS = 6000;
char infoText[32] = "";
unsigned long infoUntilMs = 0;

bool infoIsOn() {
    return infoText[0] != '\0' && (long)(infoUntilMs - millis()) > 0;
}

// The alarm screens. The list shows the four wake times. The time screen
// edits a copy of a wake time or of the timer's length, and Enter saves the
// copy.
enum AlarmScreen { ALARM_SCREEN_CLOSED, ALARM_SCREEN_LIST, ALARM_SCREEN_TIME };
enum Field { FIELD_HOURS, FIELD_MINUTES };

// What the time screen edits, and what Enter does with it.
enum EditTarget {
    EDIT_WAKE,           // save the wake time and go back to the list
    EDIT_WAKE_AND_PICK,  // save the wake time, pick it and close. Picking Custom does this.
    EDIT_TIMER,          // start the timer and close
};

AlarmScreen alarmScreen = ALARM_SCREEN_CLOSED;
int selectedPreset = PRESET_SCHOOL;  // the boxed wake time on the list, and the one being edited
EditTarget editTarget = EDIT_WAKE;
int editHours = 0;
int editMinutes = 0;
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
//   [A] School 06:00            heat 05:00       the wake alarm picked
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
const uint16_t COLOR_SETTING_ON = rgb(28, 120, 68); // an AC setting that is on

// The AC's modes each have a color for the temperature: auto, cool, dry,
// fan and heat.
const uint16_t AC_MODE_COLORS[gree::MODE_COUNT] = {
    rgb(72, 220, 120), rgb(90, 180, 255), rgb(90, 220, 220), rgb(214, 222, 232), rgb(255, 140, 40),
};

const lgfx::IFont* const FONT_BOLD = &fonts::FreeSansBold9pt7b;  // capitals 13 pixels tall
const lgfx::IFont* const FONT_PLAIN = &fonts::FreeSans9pt7b;
const lgfx::IFont* const FONT_SMALL = &fonts::DejaVu12;
const lgfx::IFont* const FONT_TINY = &fonts::DejaVu9;
const lgfx::IFont* const FONT_TIME = &fonts::FreeSansBold24pt7b;  // digits 34 pixels tall
const lgfx::IFont* const FONT_MEDIUM = &fonts::FreeSansBold12pt7b;  // digits 17 pixels tall

M5Canvas canvas;
lgfx::LovyanGFX* gfx = &canvas;  // setup() points this at the display if the canvas doesn't fit in memory
bool screenDirty = true;         // the screen needs drawing again

// What the last drawing showed, so the loop can tell when one of them ends.
bool drawnFlash = false;
bool drawnSentNotice = false;
bool drawnAlarmNotice = false;
bool drawnInfo = false;
bool drawnUpdateReady = false;

// True while a newer build than this one waits on the SD card.
bool updateIsReady() {
    return updater::status() == updater::READY && updater::onCard() > FIRMWARE_BUILD;
}

// True while this item's cell is lit for a send.
bool itemIsLit(Device device, int item) {
    return drawnFlash && sentDevice == device && sentItem == item;
}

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

// The device tabs: a small Tab key, then one label per device. The open
// device's label is light, like a key badge. Returns the x after the tabs.
int drawDeviceTabs(int x) {
    gfx->setFont(FONT_TINY);
    int keyWidth = gfx->textWidth("Tab") + 8;
    gfx->fillRoundRect(x, 3, keyWidth, 14, 3, COLOR_QUIET);
    drawText("Tab", x + keyWidth / 2, 14, FONT_TINY, COLOR_DARK, lgfx::textdatum_t::baseline_center);
    x += keyWidth + 6;

    for (int device = 0; device < DEVICE_COUNT; device++) {
        const char* name = DEVICE_NAMES[device];
        int width = textWidth(name, FONT_SMALL) + 10;
        if (device == currentDevice) {
            gfx->fillRoundRect(x, 2, width, 16, 4, COLOR_KEY);
            drawText(name, x + width / 2, 15, FONT_SMALL, COLOR_DARK, lgfx::textdatum_t::baseline_center);
        } else {
            drawText(name, x + width / 2, 15, FONT_SMALL, COLOR_QUIET, lgfx::textdatum_t::baseline_center);
        }
        x += width + 2;
    }
    return x;
}

// A green arrow into a tray, between the tabs and the Wi-Fi bars, while a new
// build waits on the SD card.
void drawUpdateMark(int x) {
    gfx->fillRect(x + 3, 4, 3, 6, COLOR_GOOD);
    gfx->fillTriangle(x, 9, x + 8, 9, x + 4, 13, COLOR_GOOD);
    gfx->fillRect(x, 15, 9, 2, COLOR_GOOD);
}

// The top line has the time, a message, the Wi-Fi signal and the battery.
void drawStatusBar() {
    gfx->fillRect(0, 0, SCREEN_W, STATUS_H, COLOR_BAR);

    if (clockMinutes >= 0) {
        drawText(formatMinutes(clockMinutes).text, 5, 16, FONT_BOLD, COLOR_TEXT);
    } else {
        drawText("--:--", 5, 16, FONT_BOLD, COLOR_QUIET);
    }

    // One message at a time. What was just sent comes first. A send from the
    // other screen, like the heater alarm, names its device.
    if (drawnSentNotice) {
        char message[24];
        if (sentDevice == currentDevice) {
            snprintf(message, sizeof(message), "Sent %s", sentName);
        } else {
            snprintf(message, sizeof(message), "%s %s", DEVICE_NAMES[sentDevice], sentName);
        }
        drawText(message, 62, 16, FONT_PLAIN, COLOR_GOOD);
    } else if (drawnInfo) {
        drawText(infoText, 62, 16, FONT_PLAIN, COLOR_TEXT);
    } else if (alarmScreen == ALARM_SCREEN_LIST) {
        drawText("Pick an alarm", 62, 16, FONT_PLAIN, COLOR_ALARM);
    } else if (alarmScreen == ALARM_SCREEN_TIME && editTarget == EDIT_TIMER) {
        drawText("Heater on in", 62, 16, FONT_PLAIN, COLOR_ALARM);
    } else if (alarmScreen == ALARM_SCREEN_TIME) {
        char message[24];
        snprintf(message, sizeof(message), "%s time", PRESET_NAMES[selectedPreset]);
        drawText(message, 62, 16, FONT_PLAIN, COLOR_ALARM);
    } else if (wifiSsid.isEmpty()) {
        drawText("No Wi-Fi set up", 62, 16, FONT_PLAIN, COLOR_BAD);
    } else if (clockMinutes < 0) {
        drawText(wifiBars > 0 ? "Getting time" : "Joining Wi-Fi", 62, 16, FONT_PLAIN, COLOR_ALARM);
    } else {
        int tabsEnd = drawDeviceTabs(62);
        if (drawnUpdateReady) {
            drawUpdateMark(tabsEnd + 4);
        }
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
    bool lit = itemIsLit(DEVICE_HEATER, id);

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
    bool upLit = itemIsLit(DEVICE_HEATER, BUTTON_TEMP_UP);
    bool downLit = itemIsLit(DEVICE_HEATER, BUTTON_TEMP_DOWN);
    bool lit = upLit || downLit;

    gfx->fillRoundRect(x, y, CELL_W, CELL_H, 5, lit ? COLOR_TEXT : COLOR_CELL);
    int upWidth = drawKey(x + 3, y + 3, "", SYMBOL_UP, upLit);
    int downWidth = drawKey(x + 3 + upWidth + 3, y + 3, "", SYMBOL_DOWN, downLit);
    drawText("TEMP", x + 3 + upWidth + 3 + downWidth + 6, y + 19, FONT_BOLD, lit ? COLOR_DARK : COLOR_TEXT);
}

// The bottom line has the wake time picked for the next morning on the left.
// On the right it shows when the heater turns on. With nothing picked, it
// says so in amber, and for 12 hours after the alarm it shows when the alarm
// sent POWER.
void drawAlarmStrip() {
    const int x = 3;
    const int y = ALARM_Y;
    const int right = SCREEN_W - 9;
    const int baseline = y + 18;

    gfx->fillRoundRect(x, y, SCREEN_W - 6, ALARM_H, 5, COLOR_BAR);
    int textX = x + 3 + drawKey(x + 3, y + 2, "A") + 6;

    char detail[24];
    if (armedPreset < 0) {
        drawText("No alarm set", textX, baseline, FONT_PLAIN, COLOR_ALARM);
        if (drawnAlarmNotice) {
            snprintf(detail, sizeof(detail), "sent %s", formatMinutes(lastAlarmMinutes).text);
            drawText(detail, right, baseline, FONT_SMALL, COLOR_GOOD, lgfx::textdatum_t::baseline_right);
        }
        return;
    }

    const char* name = armedName();
    drawText(name, textX, baseline, FONT_PLAIN, COLOR_QUIET);
    textX += textWidth(name, FONT_PLAIN) + 5;

    // A timer shows when the heater turns on and how long until then, like
    // "Timer 23:45 in 2:30".
    if (armedPreset == ARMED_TIMER) {
        drawText(formatMinutes(localMinutes(armedAt)).text, textX, baseline, FONT_BOLD, COLOR_ALARM);
        long left = (long)(armedAt - time(nullptr) + 59) / 60;  // whole minutes, rounded up
        if (left < 0) {
            left = 0;
        }
        snprintf(detail, sizeof(detail), "in %ld:%02ld", left / 60, left % 60);
        drawText(detail, right, baseline, FONT_SMALL, COLOR_TEXT, lgfx::textdatum_t::baseline_right);
        return;
    }

    drawText(formatMinutes(presetWake[armedPreset]).text, textX, baseline, FONT_BOLD, COLOR_ALARM);

    if (clockMinutes < 0) {
        // Without the time the alarm can't go.
        drawText("no clock", right, baseline, FONT_SMALL, COLOR_BAD, lgfx::textdatum_t::baseline_right);
    } else {
        snprintf(detail, sizeof(detail), "heat %s", formatMinutes(heaterOnMinutes(presetWake[armedPreset])).text);
        drawText(detail, right, baseline, FONT_SMALL, COLOR_TEXT, lgfx::textdatum_t::baseline_right);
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

// ---------------------------------------------------------------------------
// The AC screen.
//
//   20:41  [Tab] Heater [AC]            Wi-Fi  battery
//   [Enter] POWER           [up]    24 °C
//   [M] MODE                        Cool       the temperature, mode and power
//   [F] FAN         Auto    [down]  On
//   [S] SWING               [L] LIGHT          green while on, grey while off
//                           [T] TURBO
// ---------------------------------------------------------------------------

// SWING, LIGHT and TURBO are settings that are on or off. A setting's cell
// is green while it is on. While it is off, the cell is plain and its name
// is grey.
enum CellSetting { NOT_A_SETTING, SETTING_OFF, SETTING_ON };

CellSetting settingOf(bool on) {
    return on ? SETTING_ON : SETTING_OFF;
}

// Draws an AC cell with its key badge and name, and returns true if the cell
// is lit for a send.
bool drawAcCell(int x, int y, int height, AcItem item, const char* keyLabel, KeySymbol symbol = SYMBOL_NONE,
                CellSetting setting = NOT_A_SETTING) {
    bool lit = itemIsLit(DEVICE_AC, item);
    uint16_t fill = COLOR_CELL;
    uint16_t name = COLOR_TEXT;
    if (item == AC_POWER) {
        fill = COLOR_POWER;
    } else if (setting == SETTING_ON) {
        fill = COLOR_SETTING_ON;
    } else if (setting == SETTING_OFF) {
        name = COLOR_QUIET;
    }
    if (lit) {
        fill = COLOR_TEXT;
        name = COLOR_DARK;
    }
    gfx->fillRoundRect(x, y, CELL_W, height, 5, fill);

    int keyY = y + (height - KEY_H) / 2;
    int keyWidth = drawKey(x + 3, keyY, keyLabel, symbol, lit);
    drawText(AC_ITEM_NAMES[item], x + 3 + keyWidth + 6, keyY + 16, FONT_BOLD, name);
    return lit;
}

// The temperature in large digits in the mode's color, with the up and down
// keys at its left. The mode and On or Off sit at its right. The digits are
// grey while the AC is off.
void drawAcTemperature(int x, int y, int height, const gree::State& state) {
    bool upLit = itemIsLit(DEVICE_AC, AC_TEMP_UP);
    bool downLit = itemIsLit(DEVICE_AC, AC_TEMP_DOWN);
    bool lit = upLit || downLit;
    gfx->fillRoundRect(x, y, CELL_W, height, 5, lit ? COLOR_TEXT : COLOR_CELL);
    drawKey(x + 4, y + 5, "", SYMBOL_UP, upLit);
    drawKey(x + 4, y + height - 5 - KEY_H, "", SYMBOL_DOWN, downLit);

    uint16_t modeColor = AC_MODE_COLORS[state.mode];
    uint16_t ink = lit ? COLOR_DARK : COLOR_TEXT;
    char temp[8];
    snprintf(temp, sizeof(temp), "%d", state.temp);
    int digitsX = x + 28;
    drawText(temp, digitsX, y + 45, FONT_TIME, lit ? COLOR_DARK : state.power ? modeColor : COLOR_QUIET);

    // The font has no degree sign, so it is a small ring.
    int right = digitsX + textWidth(temp, FONT_TIME) + 2;
    gfx->drawCircle(right + 3, y + 10, 3, ink);
    gfx->drawCircle(right + 3, y + 10, 2, ink);
    drawText("C", right + 8, y + 20, FONT_PLAIN, ink);

    drawText(AC_MODE_NAMES[state.mode], right, y + 36, FONT_SMALL, lit ? COLOR_DARK : modeColor);
    if (state.power) {
        drawText("On", right, y + 51, FONT_SMALL, lit ? COLOR_DARK : COLOR_GOOD);
    } else {
        drawText("Off", right, y + 51, FONT_SMALL, lit ? COLOR_DARK : COLOR_BAD);
    }
}

void drawAcScreen() {
    // The screen shows what the AC gets: auto mode uses 25 degrees and dry
    // mode the low fan.
    gree::State shown = gree::normalized(ac);
    const int left = COLUMN_X[0];
    const int right = COLUMN_X[1];

    drawAcCell(left, ROW_Y[0], CELL_H, AC_POWER, "", SYMBOL_ENTER);
    drawAcCell(left, ROW_Y[1], CELL_H, AC_MODE, "M");

    bool lit = drawAcCell(left, ROW_Y[2], CELL_H, AC_FAN, "F");
    uint16_t fanColor = shown.mode == gree::MODE_DRY ? COLOR_QUIET : COLOR_TEXT;
    drawText(AC_FAN_NAMES[shown.fan], left + CELL_W - 6, ROW_Y[2] + 19, FONT_PLAIN, lit ? COLOR_DARK : fanColor,
             lgfx::textdatum_t::baseline_right);

    drawAcCell(left, ALARM_Y, ALARM_H, AC_SWING, "S", SYMBOL_NONE, settingOf(shown.swing));

    drawAcTemperature(right, ROW_Y[0], ROW_Y[1] + CELL_H - ROW_Y[0], shown);

    drawAcCell(right, ROW_Y[2], CELL_H, AC_LIGHT, "L", SYMBOL_NONE, settingOf(shown.light));
    drawAcCell(right, ALARM_Y, ALARM_H, AC_TURBO, "T", SYMBOL_NONE, settingOf(shown.turbo));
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

    const uint16_t accent = COLOR_ALARM;
    const uint16_t digits = COLOR_TEXT;

    // The box, with an arrow above and below it for the up and down keys,
    // and an arrow at each side of the time for the left and right keys.
    gfx->fillRoundRect(boxX, baseline - 39, fieldWidth + 10, 44, 6, accent);
    gfx->fillTriangle(boxMiddle, 23, boxMiddle - 6, 29, boxMiddle + 6, 29, accent);
    gfx->fillTriangle(boxMiddle, 87, boxMiddle - 6, 81, boxMiddle + 6, 81, accent);
    gfx->fillTriangle(28, baseline - 17, 35, baseline - 23, 35, baseline - 11, COLOR_CELL);
    gfx->fillTriangle(212, baseline - 17, 205, baseline - 23, 205, baseline - 11, COLOR_CELL);

    drawText(hours, hoursX, baseline, FONT_TIME, editField == FIELD_HOURS ? COLOR_DARK : digits);
    drawText(minutes, minutesX, baseline, FONT_TIME, editField == FIELD_MINUTES ? COLOR_DARK : digits);

    // A wake time is a clock time, like 06:30. The timer is a length, like
    // 2 h 30, and the line under it says when the heater turns on.
    char detail[32];
    uint16_t detailColor = COLOR_ALARM;
    int total = editHours * 60 + editMinutes;
    if (editTarget == EDIT_TIMER) {
        drawText("h", centerX, baseline, FONT_PLAIN, digits, lgfx::textdatum_t::baseline_center);
        if (total == 0) {
            snprintf(detail, sizeof(detail), "Set the hours or minutes");
            detailColor = COLOR_QUIET;
        } else if (!clockIsSet()) {
            snprintf(detail, sizeof(detail), "Needs the clock");
            detailColor = COLOR_BAD;
        } else {
            snprintf(detail, sizeof(detail), "Heater on at %s", formatMinutes(localMinutes(time(nullptr) + total * 60L)).text);
        }
    } else {
        drawText(":", centerX + 1, baseline, FONT_TIME, digits, lgfx::textdatum_t::baseline_center);
        snprintf(detail, sizeof(detail), "Heater on at %s", formatMinutes(heaterOnMinutes(total)).text);
    }
    drawText(detail, centerX, 105, FONT_PLAIN, detailColor, lgfx::textdatum_t::baseline_center);

    const char* enterAction = "Save";
    if (editTarget == EDIT_WAKE_AND_PICK) {
        enterAction = "Pick";
    } else if (editTarget == EDIT_TIMER) {
        enterAction = "Start";
    }
    int x = 6;
    x = drawLegend(x, 113, "", SYMBOL_ENTER, enterAction);
    drawLegend(x, 113, "Esc", SYMBOL_NONE, "Back");
}

// The alarm list has a cell for each wake time in two rows of two, with its
// number key, its name and the time. The box marks the cell Enter picks, and
// "picked" marks the one picked for the next morning.
const int LIST_ROW_Y[] = {23, 66};
const int LIST_CELL_H = 40;

void drawAlarmListScreen() {
    for (int preset = 0; preset < PRESET_COUNT; preset++) {
        int x = COLUMN_X[preset % 2];
        int y = LIST_ROW_Y[preset / 2];
        bool boxed = preset == selectedPreset;
        uint16_t ink = boxed ? COLOR_DARK : COLOR_TEXT;
        gfx->fillRoundRect(x, y, CELL_W, LIST_CELL_H, 5, boxed ? COLOR_ALARM : COLOR_CELL);

        char key[2] = {(char)('1' + preset), '\0'};
        int keyWidth = drawKey(x + 3, y + 3, key);
        drawText(PRESET_NAMES[preset], x + 3 + keyWidth + 6, y + 19, FONT_BOLD, ink);
        drawText(formatMinutes(presetWake[preset]).text, x + 6, y + 37, FONT_MEDIUM, ink);
        if (preset == armedPreset) {
            drawText("picked", x + CELL_W - 6, y + 35, FONT_SMALL, boxed ? COLOR_DARK : COLOR_GOOD,
                     lgfx::textdatum_t::baseline_right);
        }
    }

    int legendX = 6;
    legendX = drawLegend(legendX, 113, "0", SYMBOL_NONE, "None");
    legendX = drawLegend(legendX, 113, "E", SYMBOL_NONE, "Edit");
    drawLegend(legendX, 113, "T", SYMBOL_NONE, "Timer");
}

// ---------------------------------------------------------------------------
// The screen's light. It dims after 30 seconds without a key and turns off
// after 2 minutes, so the Cardputer can sit by the bed all night. The - and
// + keys pick one of 8 brightness levels, and the dim light follows it.
// ---------------------------------------------------------------------------

enum ScreenLight { LIGHT_FULL, LIGHT_DIM, LIGHT_OFF };

const uint8_t BRIGHTNESS_LEVELS[] = {16, 32, 48, 64, 96, 128, 176, 255};  // out of 255
const int BRIGHTNESS_LEVEL_COUNT = sizeof(BRIGHTNESS_LEVELS) / sizeof(BRIGHTNESS_LEVELS[0]);
const int DEFAULT_BRIGHTNESS_LEVEL = 5;  // 128
const uint8_t LOWEST_DIM = 8;            // still readable, because keys act on a dim screen
const unsigned long BRIGHTNESS_NOTICE_MS = 1500;
const unsigned long DIM_AFTER_MS = 30UL * 1000;
const unsigned long OFF_AFTER_MS = 120UL * 1000;

ScreenLight screenLight = LIGHT_FULL;
int brightnessLevel = DEFAULT_BRIGHTNESS_LEVEL;  // kept in flash as "bright"
unsigned long lastKeyMs = 0;

// The dim light is 3/8 of the chosen brightness: 48 at the default 128.
void applyBrightness() {
    int brightness = BRIGHTNESS_LEVELS[brightnessLevel];
    if (screenLight == LIGHT_DIM) {
        brightness = max((int)LOWEST_DIM, brightness * 3 / 8);
    } else if (screenLight == LIGHT_OFF) {
        brightness = 0;
    }
    M5Cardputer.Display.setBrightness(brightness);
}

void setScreenLight(ScreenLight light) {
    if (light == screenLight) {
        return;
    }
    screenLight = light;
    applyBrightness();
    screenDirty = true;
}

// Shows a short message in the status bar.
void showInfo(const char* text, unsigned long ms) {
    snprintf(infoText, sizeof(infoText), "%s", text);
    infoUntilMs = millis() + ms;
    screenDirty = true;
}

// The - key makes the screen darker and the + key brighter, one level at a
// time. The status bar shows the level, like "Brightness 6 of 8".
void changeBrightness(int step) {
    int level = constrain(brightnessLevel + step, 0, BRIGHTNESS_LEVEL_COUNT - 1);
    if (level != brightnessLevel) {
        brightnessLevel = level;
        settings.putUChar("bright", brightnessLevel);
        applyBrightness();
    }
    char text[24];
    snprintf(text, sizeof(text), "Brightness %d of %d", brightnessLevel + 1, BRIGHTNESS_LEVEL_COUNT);
    showInfo(text, BRIGHTNESS_NOTICE_MS);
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
    drawnInfo = infoIsOn();
    drawnUpdateReady = updateIsReady();

    gfx->startWrite();
    gfx->fillScreen(COLOR_BACKGROUND);
    drawStatusBar();
    if (alarmScreen == ALARM_SCREEN_LIST) {
        drawAlarmListScreen();
    } else if (alarmScreen == ALARM_SCREEN_TIME) {
        drawWakeTimeScreen();
    } else if (currentDevice == DEVICE_AC) {
        drawAcScreen();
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
    markSent(DEVICE_HEATER, id, BUTTONS[id].name);
    render();  // show the lit button first, because the frames take 110 ms
    sendFrame(BUTTONS[id].frame);
    Serial.printf("[Dreo] Sent %s\n", BUTTONS[id].name);
    sentAtMs = millis();
}

// Sends the AC's whole state in one frame and lights the item that changed.
// The AC's own remote sends the frame once.
void sendAc(AcItem item) {
    acSendPending = false;
    markSent(DEVICE_AC, item, AC_ITEM_NAMES[item]);
    render();

    uint16_t frame[gree::FRAME_LENGTH];
    gree::encodeFrame(ac, frame);
    IrSender.sendRaw(frame, gree::FRAME_LENGTH, CARRIER_KHZ);

    gree::State sent = gree::normalized(ac);
    Serial.printf("[AC] Sent %s: %s %s %d C, fan %s, swing %d, light %d, turbo %d\n", AC_ITEM_NAMES[item],
                  sent.power ? "on" : "off", AC_MODE_NAMES[sent.mode], sent.temp, AC_FAN_NAMES[sent.fan], sent.swing,
                  sent.light, sent.turbo);
    sentAtMs = millis();
}

// ---------------------------------------------------------------------------
// The AC's settings.
// ---------------------------------------------------------------------------

// The settings go to flash as 7 bytes in this order: power, mode,
// temperature, fan, swing, light, turbo.
const int AC_SAVED_LENGTH = 7;

void saveAc() {
    uint8_t saved[AC_SAVED_LENGTH] = {
        ac.power, ac.mode, (uint8_t)ac.temp, ac.fan, ac.swing, ac.light, ac.turbo,
    };
    settings.putBytes("ac", saved, sizeof(saved));
}

// Reads the settings saved last. Anything out of range keeps the default.
void loadAc() {
    uint8_t saved[AC_SAVED_LENGTH];
    if (settings.getBytes("ac", saved, sizeof(saved)) != sizeof(saved)) {
        return;
    }
    if (saved[1] >= gree::MODE_COUNT || saved[2] < gree::MIN_TEMP || saved[2] > gree::MAX_TEMP ||
        saved[3] >= gree::FAN_COUNT) {
        return;
    }
    ac.power = saved[0];
    ac.mode = saved[1];
    ac.temp = saved[2];
    ac.fan = saved[3];
    ac.swing = saved[4];
    ac.light = saved[5];
    ac.turbo = saved[6];
}

// Turns the AC on or off, and sends at once.
void setAcPower(bool on) {
    ac.power = on;
    saveAc();
    screenDirty = true;
    sendAc(AC_POWER);
}

// Saves a change other than POWER and sends it after a short wait, so a run
// of changes sends one frame. While the AC is off, nothing is sent.
void acChanged(AcItem item) {
    saveAc();
    screenDirty = true;
    if (ac.power) {
        acSendPending = true;
        acSendAtMs = millis() + AC_SEND_DELAY_MS;
        acPendingItem = item;
    }
}

// Handles a key on the AC screen. Returns true if holding the key down
// repeats it.
bool handleAcKey(uint8_t key) {
    AcItem item = AC_POWER;
    bool repeats = false;

    if (key == KEY_ENTER) {
        setAcPower(!ac.power);
        return false;
    } else if (key == KEY_UP || key == KEY_DOWN) {
        // Auto mode always uses 25 degrees, so the arrows do nothing there.
        int temp = ac.temp + (key == KEY_UP ? 1 : -1);
        if (ac.mode == gree::MODE_AUTO || temp < gree::MIN_TEMP || temp > gree::MAX_TEMP) {
            return false;
        }
        ac.temp = temp;
        item = key == KEY_UP ? AC_TEMP_UP : AC_TEMP_DOWN;
        repeats = true;
    } else if (key == 'm') {
        ac.mode = (ac.mode + 1) % gree::MODE_COUNT;
        item = AC_MODE;
    } else if (key == 'f') {
        if (ac.mode == gree::MODE_DRY) {
            return false;  // dry mode always uses the low fan
        }
        ac.fan = (ac.fan + 1) % gree::FAN_COUNT;
        item = AC_FAN;
    } else if (key == 's') {
        ac.swing = !ac.swing;
        item = AC_SWING;
    } else if (key == 'l') {
        ac.light = !ac.light;
        item = AC_LIGHT;
    } else if (key == 't') {
        ac.turbo = !ac.turbo;
        item = AC_TURBO;
    } else {
        return false;
    }

    acChanged(item);
    return repeats;
}

// Tab opens the other device's screen. It opens on the same one after a
// restart.
void switchDevice() {
    currentDevice = (Device)((currentDevice + 1) % DEVICE_COUNT);
    settings.putUChar("device", currentDevice);
    screenDirty = true;
}

// ---------------------------------------------------------------------------
// The wake alarm.
// ---------------------------------------------------------------------------

void saveArmed() {
    settings.putChar("armed", armedPreset);
    settings.putLong64("armedAt", armedAt);
    screenDirty = true;
}

// Picks a wake time for the next morning, or NO_PRESET for no alarm. The
// alarm goes the next time the clock reaches the heater time, today or
// tomorrow. Without the clock, checkAlarm() works that out once it is set.
void armAlarm(int preset) {
    armedPreset = preset;
    armedAt = 0;
    if (preset >= 0 && clockIsSet()) {
        armedAt = nextTimeOfDay(heaterOnMinutes(presetWake[preset]));
    }
    saveArmed();

    if (preset < 0) {
        Serial.println("[Dreo] No alarm");
    } else {
        Serial.printf("[Dreo] Alarm %s, wake %s\n", PRESET_NAMES[preset], formatMinutes(presetWake[preset]).text);
    }
}

// Starts the timer: POWER goes this many minutes from now. It needs the
// clock, because the clock jumps from 1970 to today when it is set, and a
// timer started before that would go off at once.
bool startTimer(int minutes) {
    if (minutes <= 0 || minutes >= MINUTES_PER_DAY || !clockIsSet()) {
        return false;
    }
    timerMinutes = minutes;
    settings.putInt("timerMin", timerMinutes);
    armedPreset = ARMED_TIMER;
    armedAt = time(nullptr) + minutes * 60L;
    saveArmed();
    Serial.printf("[Dreo] Timer, heater on in %d:%02d\n", minutes / 60, minutes % 60);
    return true;
}

// Changes a wake time. If that one is picked, the alarm moves with it.
void savePresetWake(int preset, int minutes) {
    presetWake[preset] = minutes;
    char key[8];
    snprintf(key, sizeof(key), "wake%d", preset);
    settings.putInt(key, minutes);
    if (preset == armedPreset) {
        armAlarm(preset);
    }
    screenDirty = true;
}

void loadAlarm() {
    for (int preset = 0; preset < PRESET_COUNT; preset++) {
        char key[8];
        snprintf(key, sizeof(key), "wake%d", preset);
        int minutes = settings.getInt(key, DEFAULT_WAKE_MINUTES[preset]);
        presetWake[preset] = minutes >= 0 && minutes < MINUTES_PER_DAY ? minutes : DEFAULT_WAKE_MINUTES[preset];
    }
    int minutes = settings.getInt("timerMin", DEFAULT_TIMER_MINUTES);
    timerMinutes = minutes > 0 && minutes < MINUTES_PER_DAY ? minutes : DEFAULT_TIMER_MINUTES;

    int preset = settings.getChar("armed", NO_PRESET);
    armedPreset = preset >= 0 && preset <= ARMED_TIMER ? preset : NO_PRESET;
    armedAt = armedPreset >= 0 ? settings.getLong64("armedAt", 0) : 0;
}

// The wake time the list boxes first when nothing is picked: Weekend if the
// next morning is a Saturday or Sunday, School if not. The next morning is
// today until noon.
int likelyPreset() {
    if (!clockIsSet()) {
        return PRESET_SCHOOL;
    }
    time_t now = time(nullptr);
    struct tm local;
    localtime_r(&now, &local);
    int weekday = local.tm_hour < 12 ? local.tm_wday : (local.tm_wday + 1) % 7;
    return weekday == 0 || weekday == 6 ? PRESET_WEEKEND : PRESET_SCHOOL;
}

void openAlarmList() {
    selectedPreset = armedPreset >= 0 && armedPreset < PRESET_COUNT ? armedPreset : likelyPreset();
    alarmScreen = ALARM_SCREEN_LIST;
    screenDirty = true;
}

void closeAlarmScreen() {
    alarmScreen = ALARM_SCREEN_CLOSED;
    screenDirty = true;
}

// Opens the time screen on a length in minutes.
void openTimeScreen(EditTarget target, int minutes) {
    editTarget = target;
    editHours = minutes / 60;
    editMinutes = minutes % 60;
    editField = FIELD_HOURS;
    digitsTyped = 0;
    alarmScreen = ALARM_SCREEN_TIME;
    screenDirty = true;
}

// Picks a wake time from the list. Custom asks for the time first.
void pickPreset(int preset) {
    selectedPreset = preset;
    if (preset == PRESET_CUSTOM) {
        openTimeScreen(EDIT_WAKE_AND_PICK, presetWake[preset]);
        return;
    }
    armAlarm(preset);
    closeAlarmScreen();
}

// Handles a key on the alarm list. No key there repeats. The cells are in
// two rows of two, so up and down change the row and left and right the
// column.
bool handleAlarmListKey(uint8_t key) {
    screenDirty = true;
    if (key == KEY_UP || key == KEY_DOWN) {
        selectedPreset ^= 2;
    } else if (key == KEY_LEFT || key == KEY_RIGHT) {
        selectedPreset ^= 1;
    } else if (key >= '1' && key < '1' + PRESET_COUNT) {
        pickPreset(key - '1');
    } else if (key == '0') {
        armAlarm(NO_PRESET);
        closeAlarmScreen();
    } else if (key == KEY_ENTER) {
        pickPreset(selectedPreset);
    } else if (key == KEY_EDIT) {
        openTimeScreen(EDIT_WAKE, presetWake[selectedPreset]);
    } else if (key == KEY_TIMER) {
        openTimeScreen(EDIT_TIMER, timerMinutes);
    } else if (key == KEY_CANCEL || key == KEY_ALARM) {
        closeAlarmScreen();
    }
    return false;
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
        int minutes = editHours * 60 + editMinutes;
        if (editTarget == EDIT_TIMER) {
            if (startTimer(minutes)) {
                closeAlarmScreen();
            }
        } else {
            savePresetWake(selectedPreset, minutes);
            if (editTarget == EDIT_WAKE_AND_PICK) {
                armAlarm(selectedPreset);
                closeAlarmScreen();
            } else {
                alarmScreen = ALARM_SCREEN_LIST;
            }
        }
    } else if (key == KEY_CANCEL) {
        alarmScreen = ALARM_SCREEN_LIST;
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

// Handles a key on the heater screen. Returns true if holding the key down
// repeats it.
bool handleRemoteKey(uint8_t key) {
    if (key == KEY_ALARM) {
        openAlarmList();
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

// Sends POWER when the picked alarm is due, then clears the pick. The pick is
// cleared in flash before POWER goes, so a restart can't send it twice.
void checkAlarm() {
    if (armedPreset < 0 || !clockIsSet()) {
        return;
    }
    if (armedAt == 0) {
        // A wake time picked before the clock was set. A timer always has its
        // moment, so this would be a broken one from flash.
        armAlarm(armedPreset == ARMED_TIMER ? NO_PRESET : armedPreset);
        return;
    }
    time_t now = time(nullptr);
    if (now < armedAt) {
        return;
    }
    const char* name = armedName();
    time_t dueAt = armedAt;
    armAlarm(NO_PRESET);

    if (now - dueAt > LATE_LIMIT_SECONDS) {
        Serial.printf("[Dreo] Alarm %s dropped, %ld minutes late\n", name, (long)(now - dueAt) / 60);
        return;
    }
    struct tm local;
    localtime_r(&now, &local);
    lastAlarmMinutes = local.tm_hour * 60 + local.tm_min;
    lastAlarmAt = now;
    Serial.printf("[Dreo] Alarm %s at %s\n", name, formatMinutes(lastAlarmMinutes).text);

    sendButton(BUTTON_POWER);
}

// Shows the IP address in the status bar, for a phone that can't open
// dreoremote.local.
void showAddress() {
    if (WiFi.status() == WL_CONNECTED) {
        showInfo(WiFi.localIP().toString().c_str(), ADDRESS_NOTICE_MS);
    } else {
        showInfo("No Wi-Fi", ADDRESS_NOTICE_MS);
    }
}

// ---------------------------------------------------------------------------
// Updates. updater.h looks for a new build on GitHub and saves it to the SD
// card. It looks a minute after the clock is set and then every 6 hours. The
// U key looks at once and shows the result in the status bar.
// ---------------------------------------------------------------------------

const unsigned long UPDATE_FIRST_CHECK_MS = 60UL * 1000;
const unsigned long UPDATE_EVERY_MS = 6UL * 60 * 60 * 1000;
const unsigned long UPDATE_RETRY_MS = 5UL * 60 * 1000;  // when the Wi-Fi was down at check time
const unsigned long UPDATE_NOTICE_MS = 6000;

bool updateAsked = false;  // the U key started this check, so the status bar shows how it goes

// The update's state as a short line for the status bar.
void showUpdateStatus() {
    char text[32];
    switch (updater::status()) {
        case updater::IDLE:
            snprintf(text, sizeof(text), "Not checked yet");
            break;
        case updater::CHECKING:
            snprintf(text, sizeof(text), "Checking GitHub");
            break;
        case updater::DOWNLOADING:
            snprintf(text, sizeof(text), "Saving build %d to SD", updater::newest());
            break;
        case updater::UP_TO_DATE:
            snprintf(text, sizeof(text), "Up to date, build %d", FIRMWARE_BUILD);
            break;
        case updater::READY:
            snprintf(text, sizeof(text), "Build %d is on SD card", updater::onCard());
            break;
        case updater::NO_CARD:
            snprintf(text, sizeof(text), "Build %d: no SD card", updater::newest());
            break;
        case updater::FAILED:
            snprintf(text, sizeof(text), "Update check failed");
            break;
    }
    showInfo(text, UPDATE_NOTICE_MS);
}

void checkForUpdateNow() {
    if (WiFi.status() != WL_CONNECTED) {
        showInfo("No Wi-Fi", UPDATE_NOTICE_MS);
    } else if (!clockIsSet()) {
        showInfo("Getting time", UPDATE_NOTICE_MS);  // the certificate check needs the date
    } else {
        updateAsked = updater::startCheck() || updateAsked;
        showUpdateStatus();
    }
}

// Starts the checks on time, and redraws when a check ends.
void pollUpdater() {
    static updater::Status lastStatus = updater::IDLE;
    static bool scheduled = false;
    static unsigned long nextCheckMs = 0;

    updater::Status status = updater::status();
    if (status != lastStatus) {
        lastStatus = status;
        screenDirty = true;
        if (status == updater::READY && updater::onCard() != settings.getInt("sdBuild", 0)) {
            settings.putInt("sdBuild", updater::onCard());
        }
        if (updateAsked) {
            showUpdateStatus();
        }
    }
    if (updateAsked && !updater::busy()) {
        updateAsked = false;
    }

    if (!clockIsSet()) {
        return;
    }
    if (!scheduled) {
        scheduled = true;
        nextCheckMs = millis() + UPDATE_FIRST_CHECK_MS;
    }
    if ((long)(millis() - nextCheckMs) >= 0) {
        bool started = updater::startCheck() || updater::busy();
        nextCheckMs = millis() + (started ? UPDATE_EVERY_MS : UPDATE_RETRY_MS);
    }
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
const unsigned long REPEAT_EVERY_EDIT_MS = 120;    // and the wake time or AC temperature moves this often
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
    // The brightness keys work on every screen, and repeat while held.
    if (key == KEY_DIMMER || key == KEY_BRIGHTER) {
        changeBrightness(key == KEY_BRIGHTER ? 1 : -1);
        return true;
    }
    if (alarmScreen == ALARM_SCREEN_LIST) {
        return handleAlarmListKey(key);
    }
    if (alarmScreen == ALARM_SCREEN_TIME) {
        return handleWakeTimeKey(key);
    }
    if (key == KEY_SWITCH_DEVICE) {
        switchDevice();
        return false;
    }
    if (key == KEY_ADDRESS) {
        showAddress();
        return false;
    }
    if (key == KEY_UPDATE) {
        checkForUpdateNow();
        return false;
    }
    if (currentDevice == DEVICE_AC) {
        return handleAcKey(key);
    }
    return handleRemoteKey(key);
}

// The wake time and the AC temperature move faster than a held remote
// button repeats.
bool fastRepeat() {
    return alarmScreen == ALARM_SCREEN_TIME || currentDevice == DEVICE_AC;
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
        repeatAtMs = millis() + (fastRepeat() ? REPEAT_EVERY_EDIT_MS : REPEAT_EVERY_MS);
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
        if (screenLight != LIGHT_OFF && alarmScreen != ALARM_SCREEN_CLOSED) {
            closeAlarmScreen();  // an unsaved wake time is dropped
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

// ---------------------------------------------------------------------------
// The phone page.
//
// The Cardputer serves a page at http://dreoremote.local/, or at its IP
// address, which the W key shows. A phone on the same Wi-Fi opens it. The
// page calls the URLs below, and Apple Shortcuts can call them too. Each one
// answers with the state as JSON, and takes GET or POST.
//
//   /api/state
//   /api/heater?button=power        power, temp_up, temp_down, mode, timer, mute or lights
//   /api/ac?power=1&temp=22         any of power, mode, temp, fan, swing, light and turbo
//   /api/alarm?preset=0             0 School, 1 Late, 2 Weekend, 3 Custom, -1 no alarm
//   /api/wake?preset=0&time=06:15   changes a wake time
//   /api/timer?minutes=150          heater POWER in 2 hours 30 minutes, in place of the alarm
//
// With a PIN, every URL but /api/state also needs pin=. config.h sets it.
// Modes are 0 auto, 1 cool, 2 dry, 3 fan, 4 heat. Fans are 0 auto, 1 low,
// 2 medium, 3 high.
// ---------------------------------------------------------------------------

const char* const HOST_NAME = "dreoremote";
WebServer server(80);
bool mdnsStarted = false;

// Announces dreoremote.local once the Wi-Fi is up.
void startMdnsOnce() {
    if (mdnsStarted || WiFi.status() != WL_CONNECTED) {
        return;
    }
    mdnsStarted = MDNS.begin(HOST_NAME);
    if (mdnsStarted) {
        MDNS.addService("http", "tcp", 80);
    }
    Serial.printf("[Web] http://%s.local/ or http://%s/\n", HOST_NAME, WiFi.localIP().toString().c_str());
}

String stateJson() {
    gree::State shown = gree::normalized(ac);
    char buffer[200];
    String json = "{";

    char sent[24] = "";
    if (sentNoticeIsOn()) {
        snprintf(sent, sizeof(sent), "%s %s", DEVICE_NAMES[sentDevice], sentName);
    }
    snprintf(buffer, sizeof(buffer), "\"clock\":\"%s\",\"sent\":\"%s\",",
             clockMinutes >= 0 ? formatMinutes(clockMinutes).text : "", sent);
    json += buffer;

    snprintf(buffer, sizeof(buffer),
             "\"ac\":{\"power\":%s,\"mode\":%d,\"temp\":%d,\"fan\":%d,\"swing\":%s,\"light\":%s,\"turbo\":%s},",
             shown.power ? "true" : "false", shown.mode, shown.temp, shown.fan, shown.swing ? "true" : "false",
             shown.light ? "true" : "false", shown.turbo ? "true" : "false");
    json += buffer;

    json += "\"presets\":[";
    for (int preset = 0; preset < PRESET_COUNT; preset++) {
        snprintf(buffer, sizeof(buffer), "%s{\"name\":\"%s\",\"wake\":\"%s\",\"heat\":\"%s\"}", preset ? "," : "",
                 PRESET_NAMES[preset], formatMinutes(presetWake[preset]).text,
                 formatMinutes(heaterOnMinutes(presetWake[preset])).text);
        json += buffer;
    }
    json += "],";

    // When the picked alarm goes, like "Tue 05:00".
    char armedText[16] = "";
    if (armedPreset >= 0 && armedAt != 0) {
        struct tm local;
        localtime_r(&armedAt, &local);
        strftime(armedText, sizeof(armedText), "%a %H:%M", &local);
    }
    snprintf(buffer, sizeof(buffer), "\"armed\":%d,\"armedAt\":\"%s\",\"lastAlarm\":\"%s\",\"timerMinutes\":%d,",
             armedPreset, armedText, alarmNoticeIsOn() ? formatMinutes(lastAlarmMinutes).text : "", timerMinutes);
    json += buffer;

    // The update, for the line at the bottom of the page.
    const char* const UPDATE_NAMES[] = {"idle", "checking", "downloading", "current", "ready", "nocard", "failed"};
    snprintf(buffer, sizeof(buffer), "\"build\":%d,\"update\":\"%s\",\"newest\":%d,\"onCard\":%d}", FIRMWARE_BUILD,
             UPDATE_NAMES[updater::status()], updater::newest(), updater::onCard());
    json += buffer;
    return json;
}

void sendState() {
    server.send(200, "application/json", stateJson());
}

void sendError(int code, const char* message) {
    server.send(code, "application/json", String("{\"error\":\"") + message + "\"}");
}

// False, after answering 403, if there is a PIN and the request doesn't
// carry it.
bool pinIsRight() {
    if (!webPin.isEmpty() && server.arg("pin") != webPin) {
        sendError(403, "pin");
        return false;
    }
    return true;
}

bool argIsOn(const char* name) {
    String value = server.arg(name);
    return value == "1" || value == "true" || value == "on";
}

void handleApiHeater() {
    if (!pinIsRight()) {
        return;
    }
    String name = server.arg("button");
    for (int id = 0; id < BUTTON_COUNT; id++) {
        if (name == BUTTONS[id].urlName) {
            sendButton((ButtonId)id);
            sendState();
            return;
        }
    }
    sendError(400, "button");
}

// Applies the AC settings in the request the way the keys do: auto mode
// keeps 25 degrees, dry mode keeps the low fan, and out-of-range values
// change nothing. A change of power sends at once. Other changes send after
// AC_SEND_DELAY_MS.
void handleApiAc() {
    if (!pinIsRight()) {
        return;
    }
    AcItem changed = AC_ITEM_COUNT;  // none yet

    if (server.hasArg("mode")) {
        long mode = server.arg("mode").toInt();
        if (mode >= 0 && mode < gree::MODE_COUNT && mode != ac.mode) {
            ac.mode = mode;
            changed = AC_MODE;
        }
    }
    if (server.hasArg("temp")) {
        long temp = server.arg("temp").toInt();
        if (ac.mode != gree::MODE_AUTO && temp >= gree::MIN_TEMP && temp <= gree::MAX_TEMP && temp != ac.temp) {
            changed = temp > ac.temp ? AC_TEMP_UP : AC_TEMP_DOWN;
            ac.temp = temp;
        }
    }
    if (server.hasArg("fan")) {
        long fan = server.arg("fan").toInt();
        if (ac.mode != gree::MODE_DRY && fan >= 0 && fan < gree::FAN_COUNT && fan != ac.fan) {
            ac.fan = fan;
            changed = AC_FAN;
        }
    }
    if (server.hasArg("swing") && argIsOn("swing") != ac.swing) {
        ac.swing = !ac.swing;
        changed = AC_SWING;
    }
    if (server.hasArg("light") && argIsOn("light") != ac.light) {
        ac.light = !ac.light;
        changed = AC_LIGHT;
    }
    if (server.hasArg("turbo") && argIsOn("turbo") != ac.turbo) {
        ac.turbo = !ac.turbo;
        changed = AC_TURBO;
    }

    if (server.hasArg("power") && argIsOn("power") != ac.power) {
        setAcPower(!ac.power);  // the frame carries the other changes too
    } else if (changed != AC_ITEM_COUNT) {
        acChanged(changed);
    }
    sendState();
}

void handleApiAlarm() {
    if (!pinIsRight()) {
        return;
    }
    long preset = server.hasArg("preset") ? server.arg("preset").toInt() : -2;
    if (preset < NO_PRESET || preset >= PRESET_COUNT) {
        sendError(400, "preset");
        return;
    }
    armAlarm(preset);
    sendState();
}

void handleApiWake() {
    if (!pinIsRight()) {
        return;
    }
    long preset = server.hasArg("preset") ? server.arg("preset").toInt() : -1;
    int hours = -1;
    int minutes = -1;
    sscanf(server.arg("time").c_str(), "%d:%d", &hours, &minutes);
    if (preset < 0 || preset >= PRESET_COUNT || hours < 0 || hours > 23 || minutes < 0 || minutes > 59) {
        sendError(400, "preset or time");
        return;
    }
    savePresetWake(preset, hours * 60 + minutes);
    sendState();
}

void handleApiTimer() {
    if (!pinIsRight()) {
        return;
    }
    long minutes = server.hasArg("minutes") ? server.arg("minutes").toInt() : 0;
    if (minutes <= 0 || minutes >= MINUTES_PER_DAY) {
        sendError(400, "minutes");
        return;
    }
    if (!startTimer(minutes)) {
        sendError(409, "no clock");
        return;
    }
    sendState();
}

void startWebServer() {
    server.on("/", HTTP_GET, [] { server.send(200, "text/html", WEB_PAGE); });
    server.on("/api/state", sendState);
    server.on("/api/heater", handleApiHeater);
    server.on("/api/ac", handleApiAc);
    server.on("/api/alarm", handleApiAlarm);
    server.on("/api/wake", handleApiWake);
    server.on("/api/timer", handleApiTimer);
    server.onNotFound([] { sendError(404, "not found"); });
    server.begin();
}

// Writes a setting to flash only if it changed, to spare the flash.
void saveSetting(const char* key, const char* value) {
    if (settings.getString(key, "") != value) {
        settings.putString(key, value);
    }
}

// Reads the Wi-Fi, the time zone and the PIN from flash. A build made with
// src/config.h first copies its values there, so the builds from GitHub,
// which have no config.h, use the values of the last build installed from a
// computer.
void loadNetworkSettings() {
#ifdef HAVE_CONFIG_H
    saveSetting("ssid", WIFI_SSID);
    saveSetting("pass", WIFI_PASSWORD);
    saveSetting("tz", TIME_ZONE);
#ifdef WEB_PIN
    saveSetting("pin", WEB_PIN);
#else
    saveSetting("pin", "");
#endif
#endif
    wifiSsid = settings.getString("ssid", "");
    wifiPassword = settings.getString("pass", "");
    timeZone = settings.getString("tz", DEFAULT_TIME_ZONE);
    webPin = settings.getString("pin", "");
}

void setup() {
    Serial.begin(115200);

    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);  // true = start the keyboard too
    // M5GFX 0.3.0 gives the Cardputer ADV panel a rotation offset of 1, so
    // rotation 0 is the 240 x 135 landscape screen with the keyboard below it.
    // Older M5Stack examples call setRotation(1), which is portrait here.
    M5Cardputer.Display.setRotation(0);

    settings.begin("dreo", false);
    int level = settings.getUChar("bright", DEFAULT_BRIGHTNESS_LEVEL);
    brightnessLevel = level < BRIGHTNESS_LEVEL_COUNT ? level : DEFAULT_BRIGHTNESS_LEVEL;
    applyBrightness();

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

    loadAlarm();
    loadAc();
    uint8_t device = settings.getUChar("device", DEVICE_HEATER);
    currentDevice = device < DEVICE_COUNT ? (Device)device : DEVICE_HEATER;

    // The Cardputer keeps reconnecting on its own if the Wi-Fi drops, and the
    // time server is asked again every hour.
    loadNetworkSettings();
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(HOST_NAME);
    if (!wifiSsid.isEmpty()) {
        WiFi.begin(wifiSsid.c_str(), wifiPassword.c_str());
    }
    configTzTime(timeZone.c_str(), "pool.ntp.org", "time.google.com");
    startWebServer();
    updater::begin(FIRMWARE_BUILD, settings.getInt("sdBuild", 0));

    lastKeyMs = millis();
    pollStatus();
    render();
    Serial.printf("[Dreo] Ready. Build %d. Alarm %s\n", FIRMWARE_BUILD, armedPreset < 0 ? "none" : armedName());
}

void loop() {
    M5Cardputer.update();

    readKeyboard();
    server.handleClient();
    checkAlarm();
    updateScreenLight();
    pollStatus();
    startMdnsOnce();
    pollUpdater();

    // A held arrow key keeps the frame waiting until the key comes up.
    if (acSendPending && !repeating && (long)(millis() - acSendAtMs) >= 0) {
        sendAc(acPendingItem);
    }

    // Draw again when a lit button, a "Sent" message or the alarm's "sent"
    // note has run out.
    if (sentItem != NO_ITEM && millis() - sentAtMs >= SENT_NOTICE_MS) {
        sentItem = NO_ITEM;
    }
    if (drawnFlash != flashIsOn() || drawnSentNotice != sentNoticeIsOn() || drawnAlarmNotice != alarmNoticeIsOn() ||
        drawnInfo != infoIsOn() || drawnUpdateReady != updateIsReady()) {
        screenDirty = true;
    }
    if (screenDirty) {
        render();
    }

    delay(10);
}
