/*
 * tr_keys.c — hints that speak of the pen, said for a device worked with keys (docs/phone.md).
 * tr() looks here first on such a device; the new text is then translated like any other. A
 * new "Tap ..." text in a built-in app gets a row here. Sorted (strcmp).
 */
#include "os/tr.h"

#include <string.h>

static const char *const k_rows[][2] = {
    {"\"%s\" wants to pair. Tap Pair if the computer shows this number:",
     "\"%s\" wants to pair. Choose Pair if the computer shows this number:"},
    {"Add a source first. Tap Sources.",
     "Add a source first: choose Sources."},
    {"Bluetooth is off. Tap Bluetooth",
     "Bluetooth is off. Choose Bluetooth"},
    {"Contacts, events, to-dos, memos, expenses and settings, backed up to the SD card. The last 7 are kept. Tap one to restore it.",
     "Contacts, events, to-dos, memos, expenses and settings, backed up to the SD card. The last 7 are kept. Choose one to restore it."},
    {"Emissivity %s. Tap to move the spot.",
     "Emissivity %s. Arrows move the spot."},
    {"Estimated from how long each part was on. Tap one for details.",
     "Estimated from how long each part was on. Choose one for details."},
    {"Forecasts over Wi-Fi from MET Norway (CC BY 4.0), the US National Weather Service, OpenWeatherMap or Pirate Weather. Tap a day to see it by hour. The last forecast is saved on the SD card.",
     "Forecasts over Wi-Fi from MET Norway (CC BY 4.0), the US National Weather Service, OpenWeatherMap or Pirate Weather. Choose a day to see it by hour. The last forecast is saved on the SD card."},
    {"Name it and tap Save, or press",
     "Name it and choose Save, or press"},
    {"No accounts yet. Tap New to add one.",
     "No accounts yet. Choose New to add one."},
    {"No alarms yet. Tap New.",
     "No alarms yet. Choose New."},
    {"No buttons yet. Tap Learn, point your remote at the top of the device, then press a button.",
     "This remote has no buttons yet. Choose Learn, then point your remote at the top of the device and press a button."},
    {"No categories yet. Tap New.",
     "No categories yet. Choose New."},
    {"No hosts yet. Tap New.",
     "No hosts yet. Choose New to add one."},
    {"No remotes yet. Tap New Remote, name it (like TV), then use Learn to add your remote's buttons.",
     "No remotes yet. Choose New Remote, give it a name (like TV), then teach it the buttons of your remote with Learn."},
    {"No saved tags yet. Tap Read and hold a tag or card to the back of the device. Saved tags appear here.",
     "No saved tags yet. Choose Read and hold a tag or card to the back of the device. Tags you save are listed here."},
    {"No sources. Tap Add...",
     "No sources: choose Add..."},
    {"No timers yet. Tap New.",
     "No timers yet. Choose New."},
    {"Only alarms make sound. Tap or press any button to silence one.",
     "Only alarms make sound. Press any key to silence one."},
    {"Paused. Tap Live to resume.",
     "Held. Choose Live to go on."},
    {"Pick one and tap Send.",
     "Pick one, then Send."},
    {"Reads books from PDA/books on the SD card: EPUB (without DRM), .txt, .md and .html. Tap the bottom of the page to go forward, the top to go back.",
     "Reads books from PDA/books on the SD card: EPUB (without DRM), .txt, .md and .html. Use the Down and Up keys to turn pages."},
    {"Tap Add to add a fingerprint. Your password always works too.",
     "Choose Add to save a finger. The password always works too."},
    {"Tap Check Now to check for updates.",
     "Choose Check Now to check for updates."},
    {"Tap Get Mail to check for new mail.",
     "Choose Get Mail to add one."},
    {"Tap New to add an item.",
     "Choose New to add an item."},
    {"Tap New to add one.",
     "Choose New to add one."},
    {"Tap New to write one.",
     "Choose New to write one."},
    {"Tap OK to save the event first.",
     "Choose OK to save the event first."},
    {"Tap Refresh to check.",
     "Choose Refresh to look."},
    {"Tap Scan to find nearby devices.",
     "Choose Look to see what is nearby."},
    {"Tap Sources to add one.",
     "Choose Sources to add one."},
    {"Tap Unlock and enter your password.",
     "Choose Unlock and enter your password."},
    {"Tap a city to change it.",
     "Choose a city to change it."},
    {"Tap a recording first.",
     "Choose a recording first."},
    {"Tap a source first.",
     "Choose a source first."},
    {"Tap an account to edit it.",
     "Choose an account to change it."},
    {"Tap one for details.",
     "Choose one for more."},
    {"Tap to change or remove it.",
     "Choose it to change or remove it."},
    {"Tap to set",
     "Choose to set"},
    {"The two scans didn't match. Tap Add to try again.",
     "The two touches were not the same finger. Choose Add to try again."},
    {"Touch sounds",
     "Key sounds"},
    {"Touch the fingerprint reader, or tap Unlock and enter your password.",
     "Touch the fingerprint reader, or choose Unlock and enter the password."},
    {"Web calendars, shown alongside yours. Tap Add... and enter the address.",
     "Web calendars, shown alongside yours. Choose Add... and enter the address."},
    {"When off, mail arrives only when you tap Get Mail.",
     "When off, mail arrives only when you choose Get Mail."},
    {"Your location from the GPS module. Record saves a track (GPX) in PDA/tracks on the SD card. Recording continues in other apps and with the screen off until you tap Stop.",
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
