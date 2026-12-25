#ifndef KURO_TIME_SERVICE_H
#define KURO_TIME_SERVICE_H

#include <stdbool.h>
#include <stdint.h>
#include "kuro_scenes_1bit.h"

typedef enum {
    KURO_STAGE_1 = 0,
    KURO_STAGE_2 = 1,
    KURO_STAGE_3 = 2
} kuro_stage_t;

typedef struct {
    int year;
    int month;  /* 1..12 */
    int day;    /* 1..31 */
    int hour;   /* 0..23 */
    int minute; /* 0..59 */
    int second; /* 0..59 */
    bool valid; /* false if RTC OS flag set or year < 2025 */
} kuro_datetime_t;

typedef struct {
    int elapsed_days; /* 0..364 (or 365 on leap year) */
    int total_days;   /* 365 or 366 */
    int percent_x10;  /* 0..1000 (e.g. 937 = 93.7%) */
} kuro_year_progress_t;

typedef struct {
    kuro_season_t season;
    kuro_stage_t stage;
    int season_day_idx;
    int season_total_days;
} kuro_season_state_t;

typedef enum {
    KURO_SOLAR_NORMAL = 0,
    KURO_SOLAR_POLAR_DAY = 1,
    KURO_SOLAR_POLAR_NIGHT = 2
} kuro_solar_status_t;

typedef struct {
    kuro_solar_status_t status;
    int sunrise_min;  /* local minutes from 00:00 (0..1439) */
    int sunset_min;   /* local minutes from 00:00 (0..1439) */
    int daylight_min; /* total daylight minutes */
} kuro_solar_t;

bool kuro_is_leap_year(int year);
int  kuro_days_in_month(int year, int month);
int  kuro_day_of_year_0based(int year, int month, int day);
int  kuro_weekday_monday0(int year, int month, int day); /* 0=Mon..6=Sun */
const char *kuro_weekday_short_en(int mon0);
int  kuro_seconds_until_midnight(const kuro_datetime_t *local_dt);

/* Pure C99 UTC <-> Epoch <-> Local Time conversion (zero platform tzset dependency) */
int64_t kuro_datetime_to_epoch(const kuro_datetime_t *dt);
void    kuro_epoch_to_datetime(int64_t epoch, kuro_datetime_t *out);
void    kuro_utc_to_local(const kuro_datetime_t *utc, int tz_offset_min, kuro_datetime_t *local_out);

kuro_year_progress_t kuro_calc_year_progress(int year, int month, int day);
kuro_season_state_t  kuro_calc_season_state(int year, int month, int day);
kuro_solar_t         kuro_calc_solar(int year, int month, int day, double lat_deg, double lon_deg, int tz_offset_min);

bool     kuro_is_night_time(const kuro_datetime_t *local_dt, const kuro_solar_t *solar);
uint32_t kuro_seconds_until_next_solar_transition(const kuro_datetime_t *local_dt, const kuro_solar_t *solar);

const kuro_scene_desc_t *kuro_pick_scene_for_time(const kuro_datetime_t *local_dt,
                                                  double lat_deg, double lon_deg,
                                                  int tz_offset_min);

#endif /* KURO_TIME_SERVICE_H */
