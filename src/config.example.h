// Copy this file to src/config.h and fill it in. Git ignores src/config.h,
// so the Wi-Fi password stays off GitHub.
//
// A build made with this file saves these settings to the Cardputer's flash.
// The builds from GitHub have no config.h and use the saved settings, so
// install a build made with it from a computer once.

#pragma once

// The Cardputer joins this network for the time, the phone page and updates.
const char* WIFI_SSID = "your-network";
const char* WIFI_PASSWORD = "your-password";

// A POSIX time zone string. This one is Central European Time with summer
// time (Madrid, Paris, Berlin). Other zones are listed at
// https://github.com/nayarsystems/posix_tz_db/blob/master/zones.csv
const char* TIME_ZONE = "CET-1CEST,M3.5.0,M10.5.0/3";

// The phone page at http://dreoremote.local/ works for anyone on this Wi-Fi.
// To ask for a PIN, take out the two slashes. The page asks for the PIN once
// and remembers it.
// #define WEB_PIN "1234"
