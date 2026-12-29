/*
 * tr_keys.c — hints that speak of the pen, said for a device worked with keys (docs/phone.md).
 * tr() looks here first on such a device; the new text is then translated like any other. A
 * new "Tap ..." text in a built-in app gets a row here. Sorted (strcmp).
 */
#include "os/tr.h"

#include <string.h>

static const char *const k_rows[][2] = {
    {"\"%s\" wants to pair. Tap Pair if the computer shows the same number:",
     "\"%s\" wants to pair. Choose Pair if the computer shows the same number:"},
    {"A tick for each tap",
     "A tick for each key"},
    {"Add a source first: tap Sources.",
     "Add a source first: choose Sources."},
    {"Addresses, events, to-dos, memos, expenses and settings, kept on the card. The last seven stay. Tap one to put it back.",
     "Addresses, events, to-dos, memos, expenses and settings, kept on the card. The last seven stay. Choose one to put it back."},
    {"Bluetooth is off. Tap Bluetooth",
     "Bluetooth is off. Choose Bluetooth"},
    {"Calendars from the web, shown beside yours. Tap Add... and give the address.",
     "Calendars from the web, shown beside yours. Choose Add... and give the address."},
    {"Emissivity %s. Tap to move the spot.",
     "Emissivity %s. Arrows move the spot."},
    {"Estimated from how long each part was on. Tap one for details.",
     "Estimates from how long each part was on. Choose one for more."},
    {"Forecasts over Wi-Fi from MET Norway (CC BY 4.0), the US National Weather Service, OpenWeatherMap or Pirate Weather. Tap a day for its hours. The last forecast is kept on the card.",
     "Forecasts over Wi-Fi from MET Norway (CC BY 4.0), the US National Weather Service, OpenWeatherMap or Pirate Weather. Choose a day for its hours. The last forecast is kept on the card."},
    {"Held. Tap Live to go on.",
     "Held. Choose Live to go on."},
    {"Name it and tap Save, or press",
     "Name it and choose Save, or press"},
    {"No accounts yet. Tap New to add one.",
     "No accounts yet. Choose New to add one."},
    {"No categories yet: tap New.",
     "No categories yet: choose New."},
    {"No hosts yet. Tap New to add one.",
     "No hosts yet. Choose New to add one."},
    {"No remotes yet. Tap New Remote, give it a name (like TV), then teach it the buttons of your remote with Learn.",
     "No remotes yet. Choose New Remote, give it a name (like TV), then teach it the buttons of your remote with Learn."},
    {"No saved tags yet. Tap Read and hold a tag or card to the back of the device. Tags you save are listed here.",
     "No saved tags yet. Choose Read and hold a tag or card to the back of the device. Tags you save are listed here."},
    {"No sources: tap Add...",
     "No sources: choose Add..."},
    {"No timers yet: tap New.",
     "No timers yet: choose New."},
    {"No alarms yet: tap New.",
     "No alarms yet: choose New."},
    {"Off: mail comes only when you tap Get Mail.",
     "Off: mail comes only when you choose Get Mail."},
    {"Only alarms are heard then. A tap or a button silences an alarm.",
     "Only alarms are heard then. Any key silences an alarm."},
    {"Pick one and tap Send.",
     "Pick one, then Send."},
    {"Reads books from PDA/books on the card: EPUB (without DRM), .txt, .md and .html. Tap low on the page to go on, high to go back.",
     "Reads books from PDA/books on the card: EPUB (without DRM), .txt, .md and .html. The down and up keys turn the pages."},
    {"Tap Add to save a finger. The password always works too.",
     "Choose Add to save a finger. The password always works too."},
    {"Tap Check Now to look for a new version.",
     "Choose Check Now to look for a new version."},
    {"Tap Get Mail to add one.",
     "Choose Get Mail to add one."},
    {"Tap Look to see what is nearby.",
     "Choose Look to see what is nearby."},
    {"Tap New to add an item.",
     "Choose New to add an item."},
    {"Tap New to add one.",
     "Choose New to add one."},
    {"Tap New to write one.",
     "Choose New to write one."},
    {"Tap OK to save the event first.",
     "Choose OK to save the event first."},
    {"Tap Refresh to look.",
     "Choose Refresh to look."},
    {"Tap Sources to add one.",
     "Choose Sources to add one."},
    {"Tap Unlock and enter the password.",
     "Choose Unlock and enter the password."},
    {"Tap a city to change it.",
     "Choose a city to change it."},
    {"Tap a recording first.",
     "Choose a recording first."},
    {"Tap a source first.",
     "Choose a source first."},
    {"Tap an account to change it.",
     "Choose an account to change it."},
    {"Tap one for more.",
     "Choose one for more."},
    {"Tap to change or remove it.",
     "Choose it to change or remove it."},
    {"Tap to set",
     "Choose to set"},
    {"The two touches were not the same finger. Tap Add to try again.",
     "The two touches were not the same finger. Choose Add to try again."},
    {"This remote has no buttons yet. Tap Learn, then point your remote at the top of the device and press a button.",
     "This remote has no buttons yet. Choose Learn, then point your remote at the top of the device and press a button."},
    {"Touch the fingerprint reader, or tap Unlock and enter the password.",
     "Touch the fingerprint reader, or choose Unlock and enter the password."},
    {"Your position from the GPS module. Record saves a track (GPX) in PDA/tracks on the card; it goes on in other apps and with the screen off, until you tap Stop.",
     "Your position from the GPS module. Record saves a track (GPX) in PDA/tracks on the card; it goes on in other apps and with the screen off, until you choose Stop."},
};

const char *tr_for_keys(const char *s)
{
    int lo = 0, hi = (int)(sizeof(k_rows) / sizeof(k_rows[0]));
    while (lo < hi) {
        int mid = (lo + hi) / 2, c = strcmp(s, k_rows[mid][0]);
        if (c == 0) {
            return k_rows[mid][1];
        }
        if (c < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return s;
}
