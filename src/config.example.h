// Copy this file to src/config.h and fill it in. Git ignores src/config.h,
// so the Wi-Fi password stays off GitHub.

#pragma once

// The Cardputer joins this network only to get the time.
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
