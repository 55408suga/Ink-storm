#include "daily_date.h"

#include "meta.h"

#include <stddef.h>

enum { DAILY_DATE_FALLBACK = 20260101 };

int32_t daily_date_from_tm(const struct tm *local)
{
    if (local == NULL || local->tm_year < 0 || local->tm_year > 8099) {
        return DAILY_DATE_FALLBACK;
    }
    const int32_t date = (int32_t)(local->tm_year + 1900) * 10000 +
                         (int32_t)(local->tm_mon + 1) * 100 + (int32_t)local->tm_mday;
    return meta_daily_date_is_valid(date) ? date : DAILY_DATE_FALLBACK;
}

int32_t daily_date_today(void)
{
    const time_t now = time(NULL);
    return daily_date_from_tm(now == (time_t)-1 ? NULL : localtime(&now));
}
