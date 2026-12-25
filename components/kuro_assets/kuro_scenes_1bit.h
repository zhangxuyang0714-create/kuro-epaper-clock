#ifndef KURO_SCENES_1BIT_H
#define KURO_SCENES_1BIT_H

#include <stdint.h>
#include <stdbool.h>

/* KURO V2 Full-Screen 200x200 1-bit Seasonal Scenes
 * Polarity: bit=0 BLACK, bit=1 WHITE (MSB-first, row-major)
 * Size: 200x200 px, stride=25 bytes/row, 5000 bytes/scene, 24 scenes = 120,000 bytes (117.19 KB)
 * Safe Dynamic Text Overlay Zone (guaranteed 100% solid bg for flicker-free partial refresh):
 *   x in [8, 128) (120px = 15 bytes), y in [52, 112) (60px)
 */
#define KURO_SCENE_WIDTH      200
#define KURO_SCENE_HEIGHT     200
#define KURO_SCENE_STRIDE     25
#define KURO_SCENE_BYTES      5000
#define KURO_SCENE_COUNT      24

#define KURO_TEXT_SAFE_X0     8
#define KURO_TEXT_SAFE_Y0     52
#define KURO_TEXT_SAFE_W      112
#define KURO_TEXT_SAFE_H      56

typedef enum {
    KURO_SEASON_SPRING = 0,
    KURO_SEASON_SUMMER = 1,
    KURO_SEASON_AUTUMN = 2,
    KURO_SEASON_WINTER = 3
} kuro_season_t;

typedef struct {
    const char *id;
    uint8_t season;
    uint8_t stage;     /* 0, 1, 2 */
    bool is_night;
    const uint8_t *bitmap; /* 5000 bytes */
} kuro_scene_desc_t;

extern const kuro_scene_desc_t kuro_scenes[KURO_SCENE_COUNT];

/* Index = season*6 + stage*2 + (is_night ? 1 : 0) */
static inline int kuro_scene_index(kuro_season_t season, uint8_t stage, bool is_night) {
    if (season > KURO_SEASON_WINTER) season = KURO_SEASON_WINTER;
    if (stage > 2) stage = 2;
    return (int)season * 6 + (int)stage * 2 + (is_night ? 1 : 0);
}

const kuro_scene_desc_t *kuro_get_scene(kuro_season_t season, uint8_t stage, bool is_night);

#endif /* KURO_SCENES_1BIT_H */
