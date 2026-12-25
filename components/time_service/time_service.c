#include "time_service.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const int k_days_in_month[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static const char *k_wday_en[7] = { "MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN" };

bool kuro_is_leap_year(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int kuro_days_in_month(int year, int month) {
    if (month < 1 || month > 12) return 30;
    if (month == 2 && kuro_is_leap_year(year)) return 29;
    return k_days_in_month[month - 1];
}

int kuro_day_of_year_0based(int year, int month, int day) {
    int total = 0;
    for (int m = 1; m < month && m <= 12; m++) {
        total += kuro_days_in_month(year, m);
    }
    if (day < 1) day = 1;
    int maxd = kuro_days_in_month(year, month);
    if (day > maxd) day = maxd;
    return total + (day - 1);
}

int kuro_weekday_monday0(int year, int month, int day) {
    /* Sakamoto's algorithm: returns 0=Sun..6=Sat -> convert to 0=Mon..6=Sun */
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int y = year;
    if (month < 3) y -= 1;
    int sun0 = (y + y / 4 - y / 100 + y / 400 + t[month - 1] + day) % 7;
    return (sun0 + 6) % 7;
}

const char *kuro_weekday_short_en(int mon0) {
    if (mon0 < 0 || mon0 > 6) return "---";
    return k_wday_en[mon0];
}

int kuro_seconds_until_midnight(const kuro_datetime_t *local_dt) {
    if (!local_dt) return 3600;
    int elapsed = local_dt->hour * 3600 + local_dt->minute * 60 + local_dt->second;
    int rem = 86400 - elapsed;
    return rem > 0 ? rem : 86400;
}

kuro_year_progress_t kuro_calc_year_progress(int year, int month, int day) {
    kuro_year_progress_t r;
    r.total_days = kuro_is_leap_year(year) ? 366 : 365;
    r.elapsed_days = kuro_day_of_year_0based(year, month, day);
    r.percent_x10 = (r.elapsed_days * 1000 + r.total_days / 2) / r.total_days;
    return r;
}

kuro_season_state_t kuro_calc_season_state(int year, int month, int day) {
    kuro_season_state_t s;
    int idx = 0;
    int total = 90;

    if (month >= 3 && month <= 5) {
        s.season = KURO_SEASON_SPRING;
        total = 31 + 30 + 31; /* 92 */
        if (month == 3) idx = day - 1;
        else if (month == 4) idx = 31 + (day - 1);
        else idx = 31 + 30 + (day - 1);
    } else if (month >= 6 && month <= 8) {
        s.season = KURO_SEASON_SUMMER;
        total = 30 + 31 + 31; /* 92 */
        if (month == 6) idx = day - 1;
        else if (month == 7) idx = 30 + (day - 1);
        else idx = 30 + 31 + (day - 1);
    } else if (month >= 9 && month <= 11) {
        s.season = KURO_SEASON_AUTUMN;
        total = 30 + 31 + 30; /* 91 */
        if (month == 9) idx = day - 1;
        else if (month == 10) idx = 30 + (day - 1);
        else idx = 30 + 31 + (day - 1);
    } else {
        s.season = KURO_SEASON_WINTER;
        int feb = kuro_is_leap_year(year) ? 29 : 28;
        total = 31 + 31 + feb; /* 90 or 91 */
        if (month == 12) idx = day - 1;
        else if (month == 1) idx = 31 + (day - 1);
        else idx = 31 + 31 + (day - 1);
    }

    s.season_day_idx = idx;
    s.season_total_days = total;
    int t1 = total / 3;
    int t2 = (2 * total) / 3;
    if (idx < t1) s.stage = KURO_STAGE_1;
    else if (idx < t2) s.stage = KURO_STAGE_2;
    else s.stage = KURO_STAGE_3;
    return s;
}

kuro_solar_t kuro_calc_solar(int year, int month, int day, double lat_deg, double lon_deg, int tz_offset_min) {
    /* NOAA simplified solar equations (accurate to ~1-2 minutes offline) */
    kuro_solar_t out;
    int doy = kuro_day_of_year_0based(year, month, day) + 1; /* 1..366 */
    int days_yr = kuro_is_leap_year(year) ? 366 : 365;
    double gamma = 2.0 * M_PI / (double)days_yr * ((double)doy - 1.0);

    double eqtime = 229.18 * (0.000075
                              + 0.001868 * cos(gamma)
                              - 0.032077 * sin(gamma)
                              - 0.014615 * cos(2.0 * gamma)
                              - 0.040849 * sin(2.0 * gamma));

    double decl = 0.006918
                  - 0.399912 * cos(gamma)
                  + 0.070257 * sin(gamma)
                  - 0.006758 * cos(2.0 * gamma)
                  + 0.000907 * sin(2.0 * gamma)
                  - 0.002697 * cos(3.0 * gamma)
                  + 0.001480 * sin(3.0 * gamma);

    double lat_rad = lat_deg * M_PI / 180.0;
    double zenith_rad = 90.833 * M_PI / 180.0;
    double cos_ha = (cos(zenith_rad) / (cos(lat_rad) * cos(decl))) - tan(lat_rad) * tan(decl);

    if (cos_ha < -1.0) {
        out.status = KURO_SOLAR_POLAR_DAY;
        out.sunrise_min = 0;
        out.sunset_min = 1440;
        out.daylight_min = 1440;
        return out;
    }
    if (cos_ha > 1.0) {
        out.status = KURO_SOLAR_POLAR_NIGHT;
        out.sunrise_min = 0;
        out.sunset_min = 0;
        out.daylight_min = 0;
        return out;
    }

    double ha_deg = acos(cos_ha) * 180.0 / M_PI;
    double sunrise_utc = 720.0 - 4.0 * (lon_deg + ha_deg) - eqtime;
    double sunset_utc  = 720.0 - 4.0 * (lon_deg - ha_deg) - eqtime;

    int sr = (int)llround(sunrise_utc + (double)tz_offset_min);
    int ss = (int)llround(sunset_utc + (double)tz_offset_min);
    while (sr < 0) sr += 1440;
    while (sr >= 1440) sr -= 1440;
    while (ss < 0) ss += 1440;
    while (ss >= 1440) ss -= 1440;

    out.status = KURO_SOLAR_NORMAL;
    out.sunrise_min = sr;
    out.sunset_min = ss;
    out.daylight_min = (ss >= sr) ? (ss - sr) : (1440 - sr + ss);
    return out;
}

bool kuro_is_night_time(const kuro_datetime_t *local_dt, const kuro_solar_t *solar) {
    if (!local_dt || !solar) return false;
    if (solar->status == KURO_SOLAR_POLAR_DAY) return false;
    if (solar->status == KURO_SOLAR_POLAR_NIGHT) return true;
    int now_min = local_dt->hour * 60 + local_dt->minute;
    if (solar->sunrise_min <= solar->sunset_min) {
        /* Daytime: [sunrise, sunset); Nighttime: < sunrise or >= sunset */
        return (now_min < solar->sunrise_min) || (now_min >= solar->sunset_min);
    } else {
        /* Wrapped solar day across UTC/local midnight */
        return (now_min >= solar->sunset_min) && (now_min < solar->sunrise_min);
    }
}

uint32_t kuro_seconds_until_next_solar_transition(const kuro_datetime_t *local_dt, const kuro_solar_t *solar) {
    if (!local_dt || !solar) return 0;
    if (solar->status != KURO_SOLAR_NORMAL) {
        /* Polar day or polar night: zero solar transitions today */
        return 0;
    }
    int now_sec = local_dt->hour * 3600 + local_dt->minute * 60 + local_dt->second;
    int sr_sec = solar->sunrise_min * 60;
    int ss_sec = solar->sunset_min * 60;
    int best = 0;

    if (sr_sec > now_sec) {
        best = sr_sec - now_sec;
    }
    if (ss_sec > now_sec) {
        int d = ss_sec - now_sec;
        if (best == 0 || d < best) best = d;
    }
    return (uint32_t)best;
}

const kuro_scene_desc_t *kuro_pick_scene_for_time(const kuro_datetime_t *local_dt,
                                                  double lat_deg, double lon_deg,
                                                  int tz_offset_min) {
    kuro_season_state_t st = kuro_calc_season_state(local_dt->year, local_dt->month, local_dt->day);
    kuro_solar_t sol = kuro_calc_solar(local_dt->year, local_dt->month, local_dt->day,
                                       lat_deg, lon_deg, tz_offset_min);
    bool night = kuro_is_night_time(local_dt, &sol);
    return kuro_get_scene(st.season, (uint8_t)st.stage, night);
}

/* Howard Hinnant civil-date <-> Unix days algorithm (exact for all Gregorian leap years) */
static int64_t days_from_civil(int y, int m, int d) {
    y -= (m <= 2) ? 1 : 0;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = (int64_t)(y - era * 400);
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int *y_out, int *m_out, int *d_out) {
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t d = doy - (153 * mp + 2) / 5 + 1;
    int64_t m = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2) ? 1 : 0;
    *y_out = (int)y;
    *m_out = (int)m;
    *d_out = (int)d;
}

int64_t kuro_datetime_to_epoch(const kuro_datetime_t *dt) {
    if (!dt || !dt->valid) return 0;
    int64_t days = days_from_civil(dt->year, dt->month, dt->day);
    return days * 86400LL + (int64_t)dt->hour * 3600LL + (int64_t)dt->minute * 60LL + (int64_t)dt->second;
}

void kuro_epoch_to_datetime(int64_t epoch, kuro_datetime_t *out) {
    if (!out) return;
    int64_t days = epoch >= 0 ? (epoch / 86400LL) : ((epoch - 86399LL) / 86400LL);
    int64_t rem = epoch - days * 86400LL;
    civil_from_days(days, &out->year, &out->month, &out->day);
    out->hour = (int)(rem / 3600LL);
    out->minute = (int)((rem % 3600LL) / 60LL);
    out->second = (int)(rem % 60LL);
    out->valid = (out->year >= 2025);
}

void kuro_utc_to_local(const kuro_datetime_t *utc, int tz_offset_min, kuro_datetime_t *local_out) {
    if (!local_out) return;
    if (!utc || !utc->valid) {
        *local_out = (kuro_datetime_t){2026, 1, 1, 0, 0, 0, false};
        return;
    }
    int64_t ep = kuro_datetime_to_epoch(utc) + (int64_t)tz_offset_min * 60LL;
    kuro_epoch_to_datetime(ep, local_out);
    local_out->valid = true;
}
