/*
 * wx_city.c — the built-in cities' coordinates (wx_city.h), in tz_zones order.
 */
#include "os/wx_city.h"

#include <string.h>

const wx_city_t wx_cities[] = {
    {"Pacific/Pago_Pago", "Pago Pago", -142756, -1707020},
    {"Pacific/Honolulu", "Honolulu", 213069, -1578583},
    {"America/Anchorage", "Anchorage", 612181, -1499003},
    {"America/Los_Angeles", "Los Angeles", 340522, -1182437},
    {"America/Vancouver", "Vancouver", 492827, -1231207},
    {"America/Phoenix", "Phoenix", 334484, -1120740},
    {"America/Denver", "Denver", 397392, -1049903},
    {"America/Chicago", "Chicago", 418781, -876298},
    {"America/Mexico_City", "Mexico City", 194326, -991332},
    {"America/New_York", "New York", 407128, -740060},
    {"America/Toronto", "Toronto", 436532, -793832},
    {"America/Bogota", "Bogota", 47110, -740721},
    {"America/Lima", "Lima", -120464, -770428},
    {"America/Halifax", "Halifax", 446488, -635752},
    {"America/Caracas", "Caracas", 104806, -669036},
    {"America/Santiago", "Santiago", -334489, -706693},
    {"America/St_Johns", "St. John's", 475615, -527126},
    {"America/Sao_Paulo", "Sao Paulo", -235505, -466333},
    {"America/Argentina/Buenos_Aires", "Buenos Aires", -346037, -583816},
    {"Atlantic/Azores", "Ponta Delgada", 377412, -256756},
    {"Europe/London", "London", 515074, -1278},
    {"Europe/Dublin", "Dublin", 533498, -62603},
    {"Europe/Lisbon", "Lisbon", 387223, -91393},
    {"Africa/Lagos", "Lagos", 65244, 33792},
    {"Europe/Paris", "Paris", 488566, 23522},
    {"Europe/Berlin", "Berlin", 525200, 134050},
    {"Europe/Madrid", "Madrid", 404168, -37038},
    {"Europe/Rome", "Rome", 419028, 124964},
    {"Europe/Amsterdam", "Amsterdam", 523676, 49041},
    {"Europe/Stockholm", "Stockholm", 593293, 180686},
    {"Europe/Warsaw", "Warsaw", 522297, 210122},
    {"Africa/Johannesburg", "Johannesburg", -262041, 280473},
    {"Africa/Cairo", "Cairo", 300444, 312357},
    {"Europe/Athens", "Athens", 379838, 237275},
    {"Europe/Helsinki", "Helsinki", 601699, 249384},
    {"Europe/Kyiv", "Kyiv", 504501, 305234},
    {"Asia/Jerusalem", "Jerusalem", 317683, 352137},
    {"Europe/Istanbul", "Istanbul", 410082, 289784},
    {"Europe/Moscow", "Moscow", 557558, 376173},
    {"Africa/Nairobi", "Nairobi", -12921, 368219},
    {"Asia/Riyadh", "Riyadh", 247136, 466753},
    {"Asia/Tehran", "Tehran", 356892, 513890},
    {"Asia/Dubai", "Dubai", 252048, 552708},
    {"Asia/Karachi", "Karachi", 248607, 670011},
    {"Asia/Kolkata", "New Delhi", 286139, 772090},
    {"Asia/Kathmandu", "Kathmandu", 277172, 853240},
    {"Asia/Dhaka", "Dhaka", 238103, 904125},
    {"Asia/Bangkok", "Bangkok", 137563, 1005018},
    {"Asia/Jakarta", "Jakarta", -62088, 1068456},
    {"Asia/Shanghai", "Beijing", 399042, 1164074},
    {"Asia/Hong_Kong", "Hong Kong", 223193, 1141694},
    {"Asia/Singapore", "Singapore", 13521, 1038198},
    {"Asia/Manila", "Manila", 145995, 1209842},
    {"Australia/Perth", "Perth", -319505, 1158605},
    {"Asia/Tokyo", "Tokyo", 356762, 1396503},
    {"Asia/Seoul", "Seoul", 375665, 1269780},
    {"Australia/Darwin", "Darwin", -124634, 1308456},
    {"Australia/Adelaide", "Adelaide", -349285, 1386007},
    {"Australia/Brisbane", "Brisbane", -274698, 1530251},
    {"Australia/Sydney", "Sydney", -338688, 1512093},
    {"Australia/Melbourne", "Melbourne", -378136, 1449631},
    {"Pacific/Noumea", "Noumea", -222758, 1664580},
    {"Pacific/Auckland", "Auckland", -368485, 1747633},
    {"Pacific/Fiji", "Suva", -181248, 1784501},
    {"Pacific/Tongatapu", "Nuku'alofa", -211394, -1752049},
    {"Pacific/Kiritimati", "Kiritimati", 18721, -1574278},
};

const int wx_city_count = (int)(sizeof(wx_cities) / sizeof(wx_cities[0]));

int wx_city_find(const char *tz_id)
{
    for (int i = 0; tz_id && i < wx_city_count; i++) {
        if (!strcmp(wx_cities[i].tz_id, tz_id)) {
            return i;
        }
    }
    return -1;
}
