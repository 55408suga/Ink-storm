#ifndef INK_APP_DAILY_DATE_H
#define INK_APP_DAILY_DATE_H

#include <stdint.h>
#include <time.h>

/* YYYYMMDD, or a fixed valid day when the calendar cannot be read. */
int32_t daily_date_from_tm(const struct tm *local);
/* Today on this machine's local calendar. Only the app may ask: the simulation gets a seed. */
int32_t daily_date_today(void);

#endif
