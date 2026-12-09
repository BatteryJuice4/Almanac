/*
 * wxwatch.h — weather alerts in the background (docs/weather.md "Alerts in the
 * background"). When the user turns it on (Weather > Preferences, wx.watch; off by
 * default), the alerts for the default place (wx.city or the home city) are asked for
 * every WXWATCH_EVERY_S (os/bgwake.c: by the RTC, also waking the device from off when Wi-Fi
 * is on), and new ones go into the notification list. It never turns Wi-Fi on itself, does not ask
 * while the Weather app is open (that asks for itself), and does nothing at all while turned off.
 * Services: the NWS (its alerts for the point), MET Norway (MetAlerts, in Norway only),
 * Pirate Weather (its forecast, which carries the alerts); OpenWeatherMap has none here.
 */
#ifndef PDA_OS_WXWATCH_H
#define PDA_OS_WXWATCH_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

#define WXWATCH_EVERY_S (30 * 60)

bool wxwatch_enabled(void);
void wxwatch_set_enabled(bool on); /* on: the first check soon; off: stops any under way */
bool wxwatch_available(void);      /* the chosen service has alerts to watch */
bool wxwatch_check_now(void);      /* asks now (os/bgwake.c); false if it can't */
bool wxwatch_busy(void);
void wxwatch_tick(void);             /* from the OS's event handling */
bool wxwatch_handle(const evt_t *e); /* EVT_NET: true if it was this check's */
int32_t wxwatch_wait_ms(void);       /* until wxwatch_tick() has work: -1 for none */

#endif
