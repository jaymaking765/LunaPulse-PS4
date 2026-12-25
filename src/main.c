#include <SDL.h>
#include <SDL_image.h>
#include "anilist.h"
#include "anilist_json.h"
#include "image_cache.h"
#include "font_renderer.h"
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SCREEN_W 1920
#define SCREEN_H 1080
#define NAV_COUNT 5

static const char *nav_labels[NAV_COUNT] = {
    "Home", "Browse", "Schedule", "Community", "Profile"
};
static int selected_nav = 0;
static int content_focus = 0;
static int selected_item = 0;
static int detail_open = 0;
#define WATCHLIST_ITEMS_PER_SECTION 12
static int watchlist[3][WATCHLIST_ITEMS_PER_SECTION] = {{0}};
static int running = 1;

#define ANILIST_RESULT_CAP 12
#define ANILIST_SCHEDULE_CAP 24
#define ANILIST_HERO_SLOT (ANILIST_RESULT_CAP * 2)
#define ANILIST_RESPONSE_CAP 65536
static SDL_mutex *anilist_mutex = NULL;
static SDL_Thread *anilist_thread = NULL;
static AnilistMedia anilist_items[ANILIST_RESULT_CAP];
static AnilistMedia seasonal_items[ANILIST_RESULT_CAP];
typedef struct {
    int airing_at;
    int episode;
    AnilistMedia media;
} AiringItem;
static AiringItem airing_items[ANILIST_SCHEDULE_CAP];
static size_t anilist_count = 0;
static size_t seasonal_count = 0;
static size_t airing_count = 0;
static int anilist_loading = 0;
static int anilist_error = 0;
static uint32_t anilist_revision = 0;

#define LP_COVER_MAX_BYTES (2u * 1024u * 1024u)
typedef struct {
    uint8_t *bytes;
    size_t length;
    SDL_Texture *texture;
} CoverSlot;
static CoverSlot cover_slots[ANILIST_RESULT_CAP * 2 + 1];
static int pad_handle = -1;
static int32_t pad_user_id = ORBIS_USER_SERVICE_USER_ID_INVALID;
static Uint32 pad_retry_at = 0;
static unsigned int pad_reconnect_attempts = 0;
static uint32_t previous_pad_buttons = 0;
static int repeated_direction = 0;
static Uint32 direction_repeat_at = 0;
static int previous_l2_pressed = 0;
static int previous_r2_pressed = 0;
static int pad_state_initialized = 0;

static FILE *lp_log_file = NULL;
static char lp_log_path[1024];

#define LP_PANEL_CACHE_CAPACITY 64
typedef struct {
    SDL_Texture *texture;
    int width, height;
    Uint8 red, green, blue;
    uint32_t last_used;
} LpPanelTexture;
static LpPanelTexture panel_cache[LP_PANEL_CACHE_CAPACITY];
static uint32_t panel_cache_clock;

static void clear_panel_cache(void);

static const char *lp_log_priority_name(SDL_LogPriority priority) {
    switch (priority) {
        case SDL_LOG_PRIORITY_VERBOSE: return "VERBOSE";
        case SDL_LOG_PRIORITY_DEBUG: return "DEBUG";
        case SDL_LOG_PRIORITY_INFO: return "INFO";
        case SDL_LOG_PRIORITY_WARN: return "WARN";
        case SDL_LOG_PRIORITY_ERROR: return "ERROR";
        case SDL_LOG_PRIORITY_CRITICAL: return "CRITICAL";
        default: return "UNKNOWN";
    }
}

static void lp_log_output(void *userdata, int category,
                          SDL_LogPriority priority, const char *message) {
    FILE *file = (FILE *)userdata;
    if (!file || !message) return;
    fprintf(file, "[%10u ms] [%s] [cat:%d] %s\n",
            (unsigned int)SDL_GetTicks(),
            lp_log_priority_name(priority), category, message);
    fflush(file);
}

/* Logs are stored in this app's SDL per-title writable data directory.
   Flush every line so the last successful stage survives a hard crash. */
static void lp_log_init(void) {
    char *directory = NULL;
    int written;

    /* Try the easy-to-find PS4 data location first. If this title sandbox
       cannot write there, fall back to SDL's per-title writable directory. */
    snprintf(lp_log_path, sizeof(lp_log_path), "/data/LunaPulse.log");
    lp_log_file = fopen(lp_log_path, "ab");
    if (!lp_log_file) {
        directory = SDL_GetPrefPath("LunaPulse", "LunaPulse");
        if (directory) {
            written = snprintf(lp_log_path, sizeof(lp_log_path),
                               "%sLunaPulse.log", directory);
            SDL_free(directory);
            if (written <= 0 || (size_t)written >= sizeof(lp_log_path)) {
                lp_log_path[0] = '\\0';
            } else {
                lp_log_file = fopen(lp_log_path, "ab");
            }
        }
    }
    if (!lp_log_file) {
        snprintf(lp_log_path, sizeof(lp_log_path), "LOG FILE OPEN FAILED");
        SDL_Log("LunaPulse: could not open /data/LunaPulse.log or SDL preference path: %s",
                SDL_GetError());
        return;
    }
    SDL_LogSetOutputFunction(lp_log_output, lp_log_file);
    SDL_Log("============================================================");
    SDL_Log("LunaPulse diagnostic session started");
    SDL_Log("Log file: %s", lp_log_path);
    SDL_Log("Build: %s %s", __DATE__, __TIME__);
}

static void lp_log_shutdown(void) {
    if (!lp_log_file) return;
    SDL_Log("LunaPulse diagnostic session ended normally");
    SDL_LogSetOutputFunction(NULL, NULL);
    fclose(lp_log_file);
    lp_log_file = NULL;
}

static void fill(SDL_Renderer *renderer, int x, int y, int w, int h,
                 Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Rect rect = { x, y, w, h };
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderFillRect(renderer, &rect);
}

static int text_pixel_size(int scale) {
    if (scale >= 4) return 48;
    if (scale >= 2) return 26;
    return 18;
}

static void draw_text(SDL_Renderer *renderer, int x, int y,
                      const char *text, int scale,
                      Uint8 red, Uint8 green, Uint8 blue) {
    (void)lp_font_draw(renderer, x, y, text, text_pixel_size(scale),
                       red, green, blue);
}

static void draw_outline(SDL_Renderer *renderer, int x, int y, int w, int h,
                         Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Rect rect = { x, y, w, h };
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderDrawRect(renderer, &rect);
    rect.x++; rect.y++; rect.w -= 2; rect.h -= 2;
    SDL_RenderDrawRect(renderer, &rect);
}

static void draw_search_icon(SDL_Renderer *renderer, int cx, int cy) {
    SDL_SetRenderDrawColor(renderer, 220, 228, 239, 255);
    for (int angle = 0; angle < 360; angle += 12) {
        float radians = (float)angle * 3.14159265f / 180.0f;
        SDL_RenderDrawPoint(renderer, cx + (int)(8.0f * cosf(radians)),
                            cy + (int)(8.0f * sinf(radians)));
    }
    SDL_RenderDrawLine(renderer, cx + 6, cy + 6, cx + 15, cy + 15);
}

static void draw_bell_icon(SDL_Renderer *renderer, int cx, int cy) {
    SDL_SetRenderDrawColor(renderer, 220, 228, 239, 255);
    SDL_RenderDrawLine(renderer, cx - 9, cy + 7, cx - 7, cy - 3);
    SDL_RenderDrawLine(renderer, cx - 7, cy - 3, cx - 3, cy - 8);
    SDL_RenderDrawLine(renderer, cx - 3, cy - 8, cx + 3, cy - 8);
    SDL_RenderDrawLine(renderer, cx + 3, cy - 8, cx + 7, cy - 3);
    SDL_RenderDrawLine(renderer, cx + 7, cy - 3, cx + 9, cy + 7);
    SDL_RenderDrawLine(renderer, cx - 12, cy + 8, cx + 12, cy + 8);
    SDL_RenderDrawLine(renderer, cx - 4, cy + 11, cx + 4, cy + 11);
    SDL_RenderDrawPoint(renderer, cx, cy - 12);
}

static void draw_avatar_icon(SDL_Renderer *renderer, int cx, int cy) {
    SDL_SetRenderDrawColor(renderer, 0, 168, 255, 255);
    for (int angle = 0; angle < 360; angle += 8) {
        float radians = (float)angle * 3.14159265f / 180.0f;
        SDL_RenderDrawPoint(renderer, cx + (int)(22.0f * cosf(radians)),
                            cy + (int)(22.0f * sinf(radians)));
    }
    SDL_SetRenderDrawColor(renderer, 168, 213, 245, 255);
    for (int y = -4; y <= 4; ++y)
        for (int x = -4; x <= 4; ++x)
            if (x * x + y * y <= 16) SDL_RenderDrawPoint(renderer, cx + x, cy + y - 6);
    for (int y = 5; y <= 14; ++y)
        for (int x = -10; x <= 10; ++x)
            if (x * x + (y - 5) * (y - 5) <= 100)
                SDL_RenderDrawPoint(renderer, cx + x, cy + y - 1);
}

static void draw_filled_circle(SDL_Renderer *renderer, int cx, int cy,
                               int radius, Uint8 red, Uint8 green, Uint8 blue,
                               Uint8 alpha) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, red, green, blue, alpha);
    for (int dy = -radius; dy <= radius; ++dy) {
        int dx = (int)sqrtf((float)(radius * radius - dy * dy));
        SDL_RenderDrawLine(renderer, cx - dx, cy + dy, cx + dx, cy + dy);
    }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

static void draw_brand_mark(SDL_Renderer *renderer, int x, int y) {
    /* A layered crescent and play glyph, drawn as native SDL primitives. */
    draw_filled_circle(renderer, x + 20, y + 20, 22, 0, 168, 255, 32);
    draw_filled_circle(renderer, x + 20, y + 20, 19, 0, 168, 255, 255);
    draw_filled_circle(renderer, x + 29, y + 14, 17, 11, 13, 18, 255);
    SDL_SetRenderDrawColor(renderer, 0, 168, 255, 255);
    SDL_RenderDrawLine(renderer, x + 17, y + 13, x + 31, y + 20);
    SDL_RenderDrawLine(renderer, x + 31, y + 20, x + 17, y + 27);
    SDL_RenderDrawLine(renderer, x + 17, y + 27, x + 17, y + 13);
}

static int content_item_count(void) {
    switch (selected_nav) {
        case 0: return 12;
        case 1: return 12;
        case 2: return 12;
        case 3: return 2;
        default: return 1;
    }
}

static const char *selected_item_title(void) {
    static char title[ANILIST_TITLE_CAP];
    if ((selected_nav == 0 || selected_nav == 1) && anilist_mutex) {
        SDL_LockMutex(anilist_mutex);
        if (selected_nav == 0 && selected_item >= 6 &&
            (size_t)(selected_item - 6) < seasonal_count) {
            const AnilistMedia *media = &seasonal_items[selected_item - 6];
            const char *live = media->english[0] ? media->english : media->romaji;
            snprintf(title, sizeof(title), "%.127s", live);
            SDL_UnlockMutex(anilist_mutex);
            return title;
        }
        if (selected_item >= 0 && (size_t)selected_item < anilist_count) {
            const char *live = anilist_items[selected_item].english[0]
                ? anilist_items[selected_item].english
                : anilist_items[selected_item].romaji;
            snprintf(title, sizeof(title), "%.127s", live);
            SDL_UnlockMutex(anilist_mutex);
            return title;
        }
        SDL_UnlockMutex(anilist_mutex);
    }
    if (selected_nav == 2) return "Airing schedule data unavailable";
    if (selected_nav == 3) return "Community feed unavailable";
    if (selected_nav == 4) return "My Watchlist";
    return "Select a live AniList title";
}

static int watchlist_count(void) {
    int count = 0;
    for (int section = 0; section < 3; ++section)
        for (int item = 0; item < WATCHLIST_ITEMS_PER_SECTION; ++item)
            count += watchlist[section][item] != 0;
    return count;
}

static int selected_item_saved(void) {
    return selected_nav < 3 && selected_item >= 0 &&
           selected_item < WATCHLIST_ITEMS_PER_SECTION &&
           watchlist[selected_nav][selected_item] != 0;
}

/* Store only the small native watchlist in SDL's per-app preference folder.
   SDL resolves the platform-specific writable location; no hard-coded PS4
   mount path is assumed. The versioned header rejects stale/corrupt files. */
typedef struct {
    char magic[8];
    uint32_t version;
    uint8_t items[3][WATCHLIST_ITEMS_PER_SECTION];
} WatchlistFile;

typedef struct {
    char magic[8];
    uint32_t version;
    uint8_t items[3][6];
} WatchlistFileV1;

static int watchlist_file_path(char *path, size_t capacity, int temporary) {
    char *directory = SDL_GetPrefPath("LunaPulse", "LunaPulse");
    int written;
    if (!directory) {
        SDL_Log("LunaPulse: save directory unavailable: %s", SDL_GetError());
        return 0;
    }
    written = snprintf(path, capacity, "%s%s", directory,
                       temporary ? "watchlist.tmp" : "watchlist.dat");
    SDL_free(directory);
    return written > 0 && (size_t)written < capacity;
}

static void load_watchlist(void) {
    char path[1024];
    WatchlistFile file;
    WatchlistFileV1 old_file;
    char magic[8];
    uint32_t version;
    FILE *input;
    if (!watchlist_file_path(path, sizeof(path), 0)) return;
    input = fopen(path, "rb");
    if (!input) return; /* First launch: an empty watchlist is expected. */
    if (fread(magic, sizeof(magic), 1, input) != 1 ||
        fread(&version, sizeof(version), 1, input) != 1 ||
        memcmp(magic, "LUNAPLS1", 8) != 0) {
        SDL_Log("LunaPulse: ignoring invalid watchlist header");
    } else if (version == 1 &&
               fread(old_file.items, sizeof(old_file.items), 1, input) == 1) {
        /* Migrate the original six-item-per-section format without losing
           existing saves. The additional six slots start empty. */
        for (int section = 0; section < 3; ++section)
            for (int item = 0; item < 6; ++item)
                watchlist[section][item] = old_file.items[section][item] ? 1 : 0;
        SDL_Log("LunaPulse: migrated legacy watchlist to 12 slots per section");
    } else if (version == 2 &&
               fread(file.items, sizeof(file.items), 1, input) == 1) {
        for (int section = 0; section < 3; ++section)
            for (int item = 0; item < WATCHLIST_ITEMS_PER_SECTION; ++item)
                watchlist[section][item] = file.items[section][item] ? 1 : 0;
    } else {
        SDL_Log("LunaPulse: ignoring truncated or unsupported watchlist file");
    }
    fclose(input);
}

static void save_watchlist(void) {
    char path[1024], temporary[1024];
    WatchlistFile file = {{0}, 2, {{0}}};
    FILE *output;
    if (!watchlist_file_path(path, sizeof(path), 0) ||
        !watchlist_file_path(temporary, sizeof(temporary), 1)) return;
    memcpy(file.magic, "LUNAPLS1", 8);
    for (int section = 0; section < 3; ++section)
        for (int item = 0; item < WATCHLIST_ITEMS_PER_SECTION; ++item)
            file.items[section][item] = watchlist[section][item] ? 1 : 0;
    output = fopen(temporary, "wb");
    if (!output) {
        SDL_Log("LunaPulse: cannot open watchlist save file");
        return;
    }
    if (fwrite(&file, sizeof(file), 1, output) != 1 ||
        fflush(output) != 0) {
        SDL_Log("LunaPulse: watchlist write failed");
        fclose(output);
        remove(temporary);
        return;
    }
    if (fclose(output) != 0 || rename(temporary, path) != 0) {
        SDL_Log("LunaPulse: watchlist save could not be finalized");
        remove(temporary);
    }
}

static void toggle_selected_watchlist(void) {
    if (selected_nav < 3 && selected_item >= 0 &&
        selected_item < WATCHLIST_ITEMS_PER_SECTION) {
        watchlist[selected_nav][selected_item] =
            !watchlist[selected_nav][selected_item];
        save_watchlist();
    }
}

static int anilist_worker(void *unused) {
    char response[ANILIST_RESPONSE_CAP];
    size_t response_size = 0, parsed_count = 0, season_count = 0;
    size_t schedule_count = 0;
    AnilistMedia parsed[ANILIST_RESULT_CAP];
    AnilistMedia parsed_season[ANILIST_RESULT_CAP];
    AnilistSchedule parsed_schedule[ANILIST_SCHEDULE_CAP];
    int result;
    (void)unused;
    memset(parsed, 0, sizeof(parsed));
    memset(parsed_season, 0, sizeof(parsed_season));
    memset(parsed_schedule, 0, sizeof(parsed_schedule));
    SDL_Log("AniList worker: started");
    result = anilist_fetch_catalog(response, sizeof(response), &response_size);
    if (result == 0)
        result = anilist_parse_catalog(
            response, response_size, parsed, ANILIST_RESULT_CAP, &parsed_count,
            parsed_season, ANILIST_RESULT_CAP, &season_count,
            parsed_schedule, ANILIST_SCHEDULE_CAP, &schedule_count);
    SDL_LockMutex(anilist_mutex);
    if (result == 0) {
        memcpy(anilist_items, parsed, sizeof(parsed));
        memcpy(seasonal_items, parsed_season, sizeof(parsed_season));
        memcpy(airing_items, parsed_schedule, sizeof(parsed_schedule));
        anilist_count = parsed_count;
        seasonal_count = season_count;
        airing_count = schedule_count;
    }
    anilist_error = result;
    ++anilist_revision;
    SDL_UnlockMutex(anilist_mutex);
    SDL_Log("AniList catalog request/parse finished: result=%d trending=%u seasonal=%u schedule=%u",
            result, (unsigned int)parsed_count, (unsigned int)season_count,
            (unsigned int)schedule_count);

    /* Fetch artwork in the worker; decode it lazily on the render thread. */
    if (result == 0) {
        for (size_t i = 0; i < parsed_count && i < ANILIST_RESULT_CAP; ++i) {
            uint8_t *buffer;
            size_t image_size = 0;
            if (!parsed[i].cover_url[0]) continue;
            buffer = (uint8_t *)malloc(LP_COVER_MAX_BYTES);
            if (!buffer) continue;
            if (anilist_fetch_cover(parsed[i].cover_url, buffer,
                                    LP_COVER_MAX_BYTES, &image_size) == 0 &&
                image_size > 0) {
                uint8_t *smaller = (uint8_t *)realloc(buffer, image_size);
                if (smaller) buffer = smaller;
                SDL_LockMutex(anilist_mutex);
                cover_slots[i].bytes = buffer;
                cover_slots[i].length = image_size;
                ++anilist_revision;
                SDL_UnlockMutex(anilist_mutex);
            } else {
                free(buffer);
            }
        }
        for (size_t i = 0; i < season_count && i < ANILIST_RESULT_CAP; ++i) {
            uint8_t *buffer;
            size_t image_size = 0;
            if (!parsed_season[i].cover_url[0]) continue;
            buffer = (uint8_t *)malloc(LP_COVER_MAX_BYTES);
            if (!buffer) continue;
            if (anilist_fetch_cover(parsed_season[i].cover_url, buffer,
                                    LP_COVER_MAX_BYTES, &image_size) == 0 &&
                image_size > 0) {
                uint8_t *smaller = (uint8_t *)realloc(buffer, image_size);
                if (smaller) buffer = smaller;
                SDL_LockMutex(anilist_mutex);
                cover_slots[ANILIST_RESULT_CAP + i].bytes = buffer;
                cover_slots[ANILIST_RESULT_CAP + i].length = image_size;
                ++anilist_revision;
                SDL_UnlockMutex(anilist_mutex);
            } else {
                free(buffer);
            }
        }
        if (parsed_count > 0) {
            const char *hero_url = parsed[0].banner_url[0]
                ? parsed[0].banner_url : parsed[0].cover_url;
            uint8_t *banner = hero_url[0]
                ? (uint8_t *)malloc(LP_COVER_MAX_BYTES) : NULL;
            size_t banner_size = 0;
            if (banner && anilist_fetch_cover(hero_url, banner,
                                               LP_COVER_MAX_BYTES,
                                               &banner_size) == 0 &&
                banner_size > 0) {
                uint8_t *smaller = (uint8_t *)realloc(banner, banner_size);
                if (smaller) banner = smaller;
                SDL_LockMutex(anilist_mutex);
                cover_slots[ANILIST_HERO_SLOT].bytes = banner;
                cover_slots[ANILIST_HERO_SLOT].length = banner_size;
                SDL_UnlockMutex(anilist_mutex);
            } else {
                free(banner);
            }
        }
    }
    SDL_LockMutex(anilist_mutex);
    anilist_loading = 0;
    SDL_UnlockMutex(anilist_mutex);
    SDL_Log("AniList worker: finished");
    return 0;
}

static void clear_cover_cache(void) {
    for (size_t i = 0; i < ANILIST_HERO_SLOT + 1; ++i) {
        if (cover_slots[i].texture) {
            SDL_DestroyTexture(cover_slots[i].texture);
            cover_slots[i].texture = NULL;
        }
        free(cover_slots[i].bytes);
        cover_slots[i].bytes = NULL;
        cover_slots[i].length = 0;
    }
}

/* Called while draw_ui owns anilist_mutex, so the worker cannot replace
   this slot during decode or texture presentation. */
static void draw_cached_cover(SDL_Renderer *renderer, size_t index,
                              int x, int y, int width, int height) {
    SDL_Rect destination = {x, y, width, height};
    if (!cover_slots[index].texture && cover_slots[index].bytes) {
        cover_slots[index].texture = lp_image_texture_from_memory(
            renderer, cover_slots[index].bytes, cover_slots[index].length,
            index == ANILIST_HERO_SLOT ? 1920 : 512,
            512);
        free(cover_slots[index].bytes);
        cover_slots[index].bytes = NULL;
        cover_slots[index].length = 0;
    }
    if (cover_slots[index].texture) {
        int texture_w = 0, texture_h = 0;
        SDL_Rect source;
        if (SDL_QueryTexture(cover_slots[index].texture, NULL, NULL,
                             &texture_w, &texture_h) == 0 &&
            texture_w > 0 && texture_h > 0) {
            float source_aspect = (float)texture_w / (float)texture_h;
            float dest_aspect = (float)width / (float)height;
            source = (SDL_Rect){0, 0, texture_w, texture_h};
            if (source_aspect > dest_aspect) {
                source.w = (int)((float)texture_h * dest_aspect);
                source.x = (texture_w - source.w) / 2;
            } else {
                source.h = (int)((float)texture_w / dest_aspect);
                source.y = (texture_h - source.h) / 2;
            }
            SDL_RenderCopy(renderer, cover_slots[index].texture,
                           &source, &destination);
        }
    }
}

static void request_anilist_refresh(void) {
    int already_loading;
    if ((selected_nav != 0 && selected_nav != 1) || !anilist_mutex) return;

    SDL_LockMutex(anilist_mutex);
    already_loading = anilist_loading;
    if (!already_loading) {
        anilist_loading = 1;
        anilist_error = 0;
    }
    SDL_UnlockMutex(anilist_mutex);
    if (already_loading) return;

    /* Reap a completed worker before replacing its handle. Keeping ownership
       lets shutdown join the worker before SDL synchronization is destroyed. */
    if (anilist_thread) {
        SDL_WaitThread(anilist_thread, NULL);
        anilist_thread = NULL;
    }
    clear_cover_cache();

    anilist_thread = SDL_CreateThread(anilist_worker, "LunaPulseAniList", NULL);
    if (!anilist_thread) {
        SDL_LockMutex(anilist_mutex);
        anilist_loading = 0;
        anilist_error = -200;
        SDL_UnlockMutex(anilist_mutex);
        SDL_Log("LunaPulse: could not start AniList worker: %s", SDL_GetError());
    }
}

static void move_content_grid(int dx, int dy) {
    int count = content_item_count();
    int columns = selected_nav == 0 ? 6 : (selected_nav == 1 ? 5 : 1);
    int rows = (count + columns - 1) / columns;
    int column, row, next_column, next_row, next_item;

    if (count <= 0 || (dx == 0 && dy == 0)) return;
    if (selected_item < 0 || selected_item >= count) selected_item = 0;
    column = selected_item % columns;
    row = selected_item / columns;
    next_column = column + dx;
    next_row = row + dy;

    if (next_column < 0) next_column = columns - 1;
    if (next_column >= columns) next_column = 0;
    if (next_row < 0) next_row = rows - 1;
    if (next_row >= rows) next_row = 0;
    next_item = next_row * columns + next_column;
    if (next_item >= count) next_item = count - 1;
    selected_item = next_item;
}

static void move_content(int direction) {
    if (selected_nav == 0 || selected_nav == 1)
        move_content_grid(direction, 0);
    else
        move_content_grid(0, direction);
}

/* Repeat held D-pad/stick directions at a controlled rate. The first move is
   immediate, then repeats after a short delay; neutral input resets the gate. */
static int direction_repeat(int direction) {
    Uint32 now = SDL_GetTicks();
    if (direction == 0) {
        repeated_direction = 0;
        direction_repeat_at = 0;
        return 0;
    }
    if (direction != repeated_direction) {
        repeated_direction = direction;
        direction_repeat_at = now + 260;
        return direction;
    }
    if ((int32_t)(now - direction_repeat_at) >= 0) {
        direction_repeat_at = now + 135;
        return direction;
    }
    return 0;
}

static void rounded_fill(SDL_Renderer *r, int x, int y, int w, int h,
                          Uint8 red, Uint8 green, Uint8 blue, int radius) {
    if (w <= 0 || h <= 0) return;
    if (radius < 1) radius = 1;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;
    SDL_SetRenderDrawColor(r, red, green, blue, 255);
    for (int row = 0; row < h; ++row) {
        int inset = 0;
        int dy = row < radius ? radius - row :
                 (row >= h - radius ? row - (h - radius - 1) : 0);
        if (dy > 0) {
            float inside = (float)(radius * radius - dy * dy);
            if (inside < 0.0f) inside = 0.0f;
            inset = radius - (int)sqrtf(inside);
        }
        SDL_RenderDrawLine(r, x + inset, y + row,
                           x + w - inset - 1, y + row);
    }
}

static void panel(SDL_Renderer *r, int x, int y, int w, int h,
                  Uint8 red, Uint8 green, Uint8 blue) {
    LpPanelTexture *entry = NULL;
    LpPanelTexture *oldest = &panel_cache[0];
    SDL_Rect destination = {x, y, w, h};

    for (size_t i = 0; i < LP_PANEL_CACHE_CAPACITY; ++i) {
        if (panel_cache[i].texture &&
            panel_cache[i].width == w && panel_cache[i].height == h &&
            panel_cache[i].red == red && panel_cache[i].green == green &&
            panel_cache[i].blue == blue) {
            entry = &panel_cache[i];
            break;
        }
        if (!panel_cache[i].texture) oldest = &panel_cache[i];
        else if (oldest->texture &&
                 (int32_t)(panel_cache[i].last_used - oldest->last_used) < 0)
            oldest = &panel_cache[i];
    }

    if (!entry) {
        SDL_Surface *surface;
        SDL_Renderer *surface_renderer;
        entry = oldest;
        if (entry->texture) SDL_DestroyTexture(entry->texture);
        memset(entry, 0, sizeof(*entry));
        surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32,
                                                  SDL_PIXELFORMAT_RGBA32);
        if (!surface) {
            rounded_fill(r, x, y, w, h, red, green, blue, 14);
            return;
        }
        surface_renderer = SDL_CreateSoftwareRenderer(surface);
        if (!surface_renderer) {
            SDL_FreeSurface(surface);
            rounded_fill(r, x, y, w, h, red, green, blue, 14);
            return;
        }
        SDL_FillRect(surface, NULL, SDL_MapRGBA(surface->format, 0, 0, 0, 0));
        rounded_fill(surface_renderer, 0, 0, w, h, red, green, blue, 14);
        SDL_SetRenderDrawColor(surface_renderer, 35, 42, 54, 255);
        SDL_RenderDrawLine(surface_renderer, 14, 0, w - 15, 0);
        SDL_SetRenderDrawColor(surface_renderer, 27, 33, 43, 255);
        SDL_RenderDrawLine(surface_renderer, 14, h - 1, w - 15, h - 1);
        SDL_RenderPresent(surface_renderer);
        entry->texture = SDL_CreateTextureFromSurface(r, surface);
        SDL_DestroyRenderer(surface_renderer);
        SDL_FreeSurface(surface);
        if (!entry->texture) {
            rounded_fill(r, x, y, w, h, red, green, blue, 14);
            return;
        }
        SDL_SetTextureBlendMode(entry->texture, SDL_BLENDMODE_BLEND);
        entry->width = w;
        entry->height = h;
        entry->red = red;
        entry->green = green;
        entry->blue = blue;
    }
    entry->last_used = ++panel_cache_clock;
    SDL_RenderCopy(r, entry->texture, NULL, &destination);
}

static void clear_panel_cache(void) {
    for (size_t i = 0; i < LP_PANEL_CACHE_CAPACITY; ++i) {
        if (panel_cache[i].texture) {
            SDL_DestroyTexture(panel_cache[i].texture);
            panel_cache[i].texture = NULL;
        }
    }
    panel_cache_clock = 0;
}

static void draw_cached_cover(SDL_Renderer *renderer, size_t index,
                              int x, int y, int width, int height);

static void draw_poster_fallback(SDL_Renderer *r, int x, int y, int w, int h,
                                 int index) {
    SDL_Rect poster = {x, y, w, h};
    (void)index;
    SDL_SetRenderDrawColor(r, 20, 24, 33, 255);
    SDL_RenderFillRect(r, &poster);
    draw_outline(r, x + 1, y + 1, w - 2, h - 2, 35, 42, 54);
}

static void poster_card(SDL_Renderer *r, int x, int y, int w, int h,
                        int index, size_t cover_index, int selected,
                        const char *title) {
    char live_title[ANILIST_TITLE_CAP];
    const char *display_title = title;
    draw_poster_fallback(r, x, y, w, h, index);
    if (cover_index < ANILIST_HERO_SLOT && anilist_mutex) {
        SDL_LockMutex(anilist_mutex);
        if (cover_index < ANILIST_RESULT_CAP &&
            cover_index < anilist_count) {
            const char *source = anilist_items[cover_index].english[0]
                ? anilist_items[cover_index].english
                : anilist_items[cover_index].romaji;
            snprintf(live_title, sizeof(live_title), "%.24s", source);
            display_title = live_title;
        } else if (cover_index >= ANILIST_RESULT_CAP &&
                   cover_index < ANILIST_HERO_SLOT &&
                   cover_index - ANILIST_RESULT_CAP < seasonal_count) {
            AnilistMedia *media =
                &seasonal_items[cover_index - ANILIST_RESULT_CAP];
            const char *source = media->english[0]
                ? media->english : media->romaji;
            snprintf(live_title, sizeof(live_title), "%.24s", source);
            display_title = live_title;
        }
        draw_cached_cover(r, cover_index, x, y, w, h);
        SDL_UnlockMutex(anilist_mutex);
    }
    if (selected) {
        draw_outline(r, x - 4, y - 4, w + 8, h + 8, 0, 168, 255);
        draw_outline(r, x - 2, y - 2, w + 4, h + 4, 0, 168, 255);
    } else {
        draw_outline(r, x, y, w, h, 48, 65, 88);
    }
    draw_text(r, x + 3, y + h + 7, display_title, 1, 222, 226, 235);
    if (selected_nav < 3 && index >= 0 &&
        index < WATCHLIST_ITEMS_PER_SECTION &&
        watchlist[selected_nav][index]) {
        panel(r, x + w - 72, y + 7, 65, 23, 0, 64, 92);
        draw_text(r, x + w - 66, y + 11, "SAVED", 1, 225, 244, 255);
    }
}

static size_t cover_slot_for_media(int media_id) {
    for (size_t i = 0; i < anilist_count; ++i)
        if (anilist_items[i].id == media_id) return i;
    for (size_t i = 0; i < seasonal_count; ++i)
        if (seasonal_items[i].id == media_id) return ANILIST_RESULT_CAP + i;
    return ANILIST_HERO_SLOT;
}

static void draw_ui(SDL_Renderer *renderer) {
    int home_catalog_ready = 0;
    int home_season_ready = 0;
    int home_schedule_ready = 0;
    int home_catalog_loading = 0;
    int home_catalog_error = 0;
    if (anilist_mutex) {
        SDL_LockMutex(anilist_mutex);
        home_catalog_ready = anilist_count > 0;
        home_season_ready = seasonal_count > 0;
        home_schedule_ready = airing_count > 0;
        home_catalog_loading = anilist_loading;
        home_catalog_error = anilist_error;
        SDL_UnlockMutex(anilist_mutex);
    }
    fill(renderer, 0, 0, SCREEN_W, SCREEN_H, 11, 13, 18);

    /* Header: moon wordmark, centered primary tabs, utility actions. */
    fill(renderer, 0, 0, SCREEN_W, 86, 11, 13, 18);
    fill(renderer, 0, 84, SCREEN_W, 2, 42, 50, 68);
    draw_brand_mark(renderer, 64, 21);
    draw_text(renderer, 116, 31, "LunaPulse", 2, 241, 245, 252);
    static const int nav_x[NAV_COUNT] = {575, 730, 895, 1080, 1310};
    static const int nav_w[NAV_COUNT] = {112, 120, 152, 184, 112};
    for (int i = 0; i < NAV_COUNT; ++i) {
        int x = nav_x[i], w = nav_w[i];
        if (i == selected_nav) {
            fill(renderer, x, 19, w, 48, 5, 23, 43);
            draw_outline(renderer, x, 19, w, 48, 0, 168, 255);
            fill(renderer, x + 14, 64, w - 28, 2, 0, 168, 255);
        }
        draw_text(renderer, x + 12, 38, nav_labels[i], 1,
                  i == selected_nav ? 240 : 178,
                  i == selected_nav ? 246 : 187,
                  i == selected_nav ? 255 : 202);
    }
    draw_search_icon(renderer, 1530, 42);
    draw_bell_icon(renderer, 1630, 42);
    fill(renderer, 1767, 20, 50, 50, 20, 48, 77);
    draw_avatar_icon(renderer, 1792, 45);

    if (selected_nav == 0) {
        /* Full-bleed banner with a left-to-right and bottom-to-top alpha fade. */
        fill(renderer, 0, 86, SCREEN_W, 330, 11, 13, 18);
        if (anilist_mutex) {
            SDL_LockMutex(anilist_mutex);
            draw_cached_cover(renderer, ANILIST_HERO_SLOT, 0, 86,
                              SCREEN_W, 330);
            SDL_UnlockMutex(anilist_mutex);
        }
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 11, 13, 18, 185);
        {
            SDL_Rect hero_copy = {0, 86, 1020, 330};
            SDL_RenderFillRect(renderer, &hero_copy);
        }
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        if (home_catalog_loading)
            draw_text(renderer, 82, 119, "UPDATING YOUR ANIME DISCOVERY", 2, 0, 168, 255);
        else if (home_catalog_error != 0)
            draw_text(renderer, 82, 119, "ANILIST OFFLINE  -  TRIANGLE TO RETRY", 2, 232, 166, 151);
        else if (home_catalog_ready)
            draw_text(renderer, 82, 119, "#1 IN ACTION", 1, 255, 255, 255);
        else
            draw_text(renderer, 82, 119, "YOUR ANIME DISCOVERY", 2, 0, 168, 255);
        char hero_title[ANILIST_TITLE_CAP] = "DISCOVER ANIME";
        char hero_meta[96] = "LIVE TRENDING  |  REFRESH WITH TRIANGLE";
        if (anilist_mutex) {
            SDL_LockMutex(anilist_mutex);
            if (anilist_count > 0) {
                const AnilistMedia *hero = &anilist_items[0];
                const char *live = hero->english[0] ? hero->english : hero->romaji;
                snprintf(hero_title, sizeof(hero_title), "%.127s", live);
                snprintf(hero_meta, sizeof(hero_meta), "ANILIST TRENDING  |  ID %d", hero->id);
                if (hero->episodes > 0) {
                    size_t used = strlen(hero_meta);
                    snprintf(hero_meta + used, sizeof(hero_meta) - used,
                             "  |  %d EPISODES", hero->episodes);
                }
            }
            SDL_UnlockMutex(anilist_mutex);
        }
        draw_text(renderer, 82, 158, hero_title, 4, 245, 247, 252);
        draw_text(renderer, 82, 219, hero_meta, 1, 0, 168, 255);
        draw_text(renderer, 82, 255, "Discover currently trending anime from the live AniList catalog.", 1, 148, 163, 184);
        draw_text(renderer, 82, 279, "Trending, seasonal titles and weekly airings update in the background.", 1, 148, 163, 184);
        panel(renderer, 82, 350, 196, 50, 0, 168, 255);
        draw_text(renderer, 111, 366, "Watch Now", 1, 11, 13, 18);
        panel(renderer, 296, 350, 170, 50, 20, 24, 33);
        draw_outline(renderer, 296, 350, 170, 50, 42, 50, 68);
        draw_text(renderer, 331, 366, "More Info", 1, 241, 245, 252);

        /* Three evenly spaced quick-access cards spanning the full width. */
        panel(renderer, 64, 430, 568, 104, 20, 24, 33);
        panel(renderer, 676, 430, 568, 104, 20, 24, 33);
        panel(renderer, 1288, 430, 568, 104, 20, 24, 33);
        draw_outline(renderer, 64, 430, 568, 104, 42, 50, 68);
        draw_outline(renderer, 676, 430, 568, 104, 42, 50, 68);
        draw_outline(renderer, 1288, 430, 568, 104, 42, 50, 68);
        fill(renderer, 80, 442, 92, 80, 11, 13, 18);
        fill(renderer, 692, 442, 92, 80, 11, 13, 18);
        fill(renderer, 1304, 442, 92, 80, 11, 13, 18);
        if (anilist_mutex) {
            SDL_LockMutex(anilist_mutex);
            draw_cached_cover(renderer, 0, 80, 442, 92, 80);
            draw_cached_cover(renderer, ANILIST_RESULT_CAP, 692, 442, 92, 80);
            draw_cached_cover(renderer, 2, 1304, 442, 92, 80);
            SDL_UnlockMutex(anilist_mutex);
        }
        char saved_count_label[64];
        snprintf(saved_count_label, sizeof(saved_count_label), "%d SAVED TITLES",
                 watchlist_count());
        draw_text(renderer, 192, 449, "My Watchlist", 1, 240, 243, 249);
        draw_text(renderer, 192, 476, saved_count_label, 1, 148, 163, 184);
        draw_text(renderer, 192, 503, "OPEN PROFILE", 1, 0, 168, 255);
        draw_text(renderer, 808, 449, "Airing Now", 1, 240, 243, 249);
        draw_text(renderer, 808, 476, home_catalog_loading ? "UPDATING ANILIST..." :
                  (home_schedule_ready ? "UPCOMING THIS WEEK" : "SCHEDULE UNAVAILABLE"),
                  1, 215, 222, 233);
        draw_text(renderer, 808, 503, home_schedule_ready
                      ? "Weekly releases are ready to view"
                      : "Weekly release data is not available",
                  1, 148, 163, 184);
        draw_text(renderer, 1420, 449, "This Season", 1, 240, 243, 249);
        draw_text(renderer, 1420, 476, home_season_ready
                      ? "POPULAR SEASONAL TITLES" : "LOADING SEASON CATALOG",
                  1, 148, 163, 184);
        draw_text(renderer, 1420, 503, home_catalog_ready
                      ? "Browse this season's anime" : "Waiting for AniList",
                  1, 148, 163, 184);

        draw_text(renderer, 64, 567, "AniList Trending", 1, 239, 243, 249);
        draw_text(renderer, 360, 570, "LIVE CATALOG TITLES", 1, 119, 137, 158);
        for (int i = 0; i < 6; ++i)
            poster_card(renderer, 64 + i * 300, 596, 176, 180, i, (size_t)i,
                        content_focus && selected_item == i,
                        home_catalog_ready ? "TITLE UNAVAILABLE" : "LOADING TRENDING");
        draw_text(renderer, 64, 800, "Popular This Season", 1, 239, 243, 249);
        draw_text(renderer, 360, 809, "SEASONAL ANILIST CATALOG", 1, 119, 137, 158);
        for (int i = 0; i < 6; ++i)
            poster_card(renderer, 64 + i * 300, 825, 176, 145, i + 6,
                        (size_t)(ANILIST_RESULT_CAP + i),
                        content_focus && selected_item == i + 6,
                        home_season_ready ? "TITLE UNAVAILABLE" : "LOADING SEASON");

    } else {
        /* Secondary destinations occupy the full screen. They are not
           miniature dashboard widgets and are switched with L1/R1. */
        fill(renderer, 0, 82, SCREEN_W, 998, 11, 13, 18);
        draw_text(renderer, 48, 122, nav_labels[selected_nav], 4, 241, 245, 252);

        if (selected_nav == 1) {
            draw_text(renderer, 48, 190, "DISCOVER ANIME", 2, 0, 168, 255);
            draw_text(renderer, 48, 238,
                      "ALL   TV   MOVIE   OVA   ONA   SPECIAL",
                      2, 190, 201, 216);
            draw_text(renderer, 48, 286, "TRENDING FROM ANILIST", 2, 239, 243, 249);
            if (!anilist_mutex) {
                draw_text(renderer, 48, 340, "CATALOG WORKER UNAVAILABLE",
                          2, 210, 170, 170);
            } else {
            SDL_LockMutex(anilist_mutex);
            if (anilist_loading && anilist_count == 0) {
                draw_text(renderer, 48, 340, "LOADING ANIME CATALOG...", 2, 170, 183, 199);
            } else if (anilist_error != 0) {
                draw_text(renderer, 48, 340, "CATALOG UNAVAILABLE - PRESS TRIANGLE TO RETRY",
                          2, 210, 170, 170);
            } else if (anilist_count == 0) {
                draw_text(renderer, 48, 340, "WAITING FOR LIVE TRENDING TITLES",
                          2, 170, 183, 199);
            } else {
                for (size_t i = 0; i < anilist_count && i < ANILIST_RESULT_CAP; ++i) {
                    const char *name = anilist_items[i].english[0]
                        ? anilist_items[i].english : anilist_items[i].romaji;
                    int x = 64 + (int)(i % 5) * 358;
                    int y = 340 + (int)(i / 5) * 205;
                    panel(renderer, x, y, 342, 180, 20, 24, 33);
                    fill(renderer, x + 12, y + 12, 90, 156, 11, 13, 18);
                    draw_cached_cover(renderer, i, x + 12, y + 12, 90, 156);
                    draw_text(renderer, x + 114, y + 20, name, 1, 240, 244, 251);
                    draw_text(renderer, x + 114, y + 56, "ANILIST TRENDING", 1, 0, 168, 255);
                    if (i < WATCHLIST_ITEMS_PER_SECTION &&
                        watchlist[selected_nav][i]) {
                        draw_text(renderer, x + 114, y + 146, "SAVED TO WATCHLIST",
                                  1, 0, 168, 255);
                    }
                    if (anilist_items[i].episodes > 0) {
                        char meta[64];
                        snprintf(meta, sizeof(meta), "EPISODES: %d", anilist_items[i].episodes);
                        draw_text(renderer, x + 114, y + 92, meta, 1, 180, 191, 207);
                    }
                    if (anilist_items[i].average_score > 0) {
                        char score[64];
                        snprintf(score, sizeof(score), "SCORE: %d/100",
                                 anilist_items[i].average_score);
                        draw_text(renderer, x + 114, y + 118, score, 1, 180, 191, 207);
                    }
                    if (content_focus && selected_item == (int)i)
                        draw_outline(renderer, x - 3, y - 3, 348, 186, 0, 168, 255);
                }
            }
            SDL_UnlockMutex(anilist_mutex);
            }
            draw_text(renderer, 48, 964,
                      home_catalog_loading ? "LOADING COVER ART..." : "TRIANGLE / R  REFRESH TRENDING",
                      1, 150, 163, 180);
        } else if (selected_nav == 2) {
            draw_text(renderer, 48, 190, "UPCOMING THIS WEEK", 2, 0, 168, 255);
            if (!anilist_mutex) {
                draw_text(renderer, 48, 270, "SCHEDULE WORKER UNAVAILABLE",
                          2, 210, 170, 170);
            } else {
                static const char *weekdays[] = {
                    "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"
                };
                SDL_LockMutex(anilist_mutex);
                if (airing_count == 0) {
                    draw_text(renderer, 48, 270,
                              anilist_loading ? "LOADING THIS WEEK'S AIRINGS..."
                                              : "NO AIRING DATA AVAILABLE",
                              2, 190, 201, 216);
                }
                for (size_t i = 0; i < airing_count && i < 12; ++i) {
                    int x = 48 + (int)(i % 4) * 462;
                    int y = 270 + (int)(i / 4) * 220;
                    struct tm *airing_time;
                    time_t airing_epoch = (time_t)airing_items[i].airing_at;
                    char clock_text[24];
                    char episode_text[32];
                    size_t cover_slot;
                    panel(renderer, x, y, 440, 190, 20, 24, 33);
                    cover_slot = cover_slot_for_media(airing_items[i].media.id);
                    if (cover_slot < ANILIST_HERO_SLOT)
                        draw_cached_cover(renderer, cover_slot,
                                          x + 12, y + 12, 96, 166);
                    airing_time = gmtime(&airing_epoch);
                    if (airing_time) {
                        snprintf(clock_text, sizeof(clock_text), "%s %02d:%02d UTC",
                                 weekdays[airing_time->tm_wday],
                                 airing_time->tm_hour, airing_time->tm_min);
                    } else {
                        snprintf(clock_text, sizeof(clock_text), "UPCOMING");
                    }
                    snprintf(episode_text, sizeof(episode_text), "EPISODE %d",
                             airing_items[i].episode);
                    draw_text(renderer, x + 122, y + 22, clock_text, 1,
                              0, 168, 255);
                    draw_text(renderer, x + 122, y + 58,
                              airing_items[i].media.english[0]
                                  ? airing_items[i].media.english
                                  : airing_items[i].media.romaji,
                              1, 240, 244, 251);
                    draw_text(renderer, x + 122, y + 96, episode_text, 1,
                              180, 191, 207);
                }
                SDL_UnlockMutex(anilist_mutex);
            }
        } else if (selected_nav == 3) {
            draw_text(renderer, 48, 190, "COMMUNITY FEED", 2, 0, 168, 255);
            draw_text(renderer, 48, 270,
                      "COMMUNITY POSTS AND FOLLOWING REQUIRE A SERVICE CONNECTION.",
                      2, 190, 201, 216);
            draw_text(renderer, 48, 320,
                      "NO FAKE POSTS ARE DISPLAYED.",
                      1, 150, 163, 180);
        } else if (selected_nav == 4) {
            draw_text(renderer, 48, 190, "MY PROFILE", 2, 0, 168, 255);
            draw_text(renderer, 48, 270, "LOCAL WATCHLIST", 2, 239, 243, 249);
            char saved[64];
            snprintf(saved, sizeof(saved), "SAVED ITEMS: %d", watchlist_count());
            draw_text(renderer, 48, 320, saved, 2, 190, 201, 216);
            draw_text(renderer, 48, 380,
                      "WATCHLIST DATA IS STORED LOCALLY ON THIS CONSOLE.",
                      1, 150, 163, 180);
        }
    }

    if (detail_open) {
        fill(renderer, 270, 110, 1380, 820, 8, 11, 17);
        draw_outline(renderer, 270, 110, 1380, 820, 0, 168, 255);
        draw_text(renderer, 320, 165, "TITLE DETAILS", 3, 0, 168, 255);
        draw_text(renderer, 320, 245, selected_item_title(), 3, 244, 247, 252);
        draw_text(renderer, 320, 315, "LIVE ANILIST METADATA", 2, 174, 187, 204);
        if ((selected_nav == 0 || selected_nav == 1) && anilist_mutex) {
            char metadata[160] = "Metadata has not been loaded yet.";
            SDL_LockMutex(anilist_mutex);
            const AnilistMedia *media = NULL;
            if (selected_nav == 0 && selected_item >= 6 &&
                (size_t)(selected_item - 6) < seasonal_count)
                media = &seasonal_items[selected_item - 6];
            else if (selected_item >= 0 &&
                     (size_t)selected_item < anilist_count)
                media = &anilist_items[selected_item];
            if (media) {
                snprintf(metadata, sizeof(metadata),
                         "ID: %d   EPISODES: %d   SCORE: %d/100",
                         media->id, media->episodes, media->average_score);
            }
            SDL_UnlockMutex(anilist_mutex);
            draw_text(renderer, 320, 365, metadata, 1, 190, 201, 216);
        }
        draw_text(renderer, 320, 430, "SYNOPSIS", 2, 0, 153, 255);
        draw_text(renderer, 320, 475,
                  "A synopsis is not included in the current lightweight AniList query.",
                  1, 174, 187, 204);
        draw_text(renderer, 320, 545,
                  selected_item_saved() ? "CROSS  REMOVE FROM WATCHLIST"
                                        : "CROSS  ADD TO WATCHLIST",
                  1, 240, 245, 251);
        draw_text(renderer, 320, 875, "CIRCLE  BACK", 1, 166, 180, 198);
    }

    /* Keep the crash-log location visible without overlapping the footer. */
    if (lp_log_path[0]) {
        draw_text(renderer, 64, 978, "DIAGNOSTIC LOG:", 1, 116, 143, 172);
        draw_text(renderer, 190, 978, lp_log_path, 1, 190, 210, 230);
    }

    /* Controller legend at the bottom edge, as in the supplied concept. */
    fill(renderer, 0, 1000, SCREEN_W, 2, 42, 50, 68);
    draw_text(renderer, 64, 1014,
              "X Select    O Back    TRIANGLE Refresh AniList    L1/R1 Switch Tab",
              1, 174, 185, 199);
}

static uint64_t ui_signature(void) {
    uint64_t signature = 1469598103934665603ULL;
    const unsigned char *watchlist_bytes = (const unsigned char *)watchlist;
    size_t i;
#define LP_HASH_VALUE(value) do { \
    signature = (signature ^ (uint64_t)(value)) * 1099511628211ULL; \
} while (0)
    LP_HASH_VALUE(selected_nav);
    LP_HASH_VALUE(content_focus);
    LP_HASH_VALUE(selected_item);
    LP_HASH_VALUE(detail_open);
    for (i = 0; i < sizeof(watchlist); ++i) LP_HASH_VALUE(watchlist_bytes[i]);
    if (anilist_mutex) {
        SDL_LockMutex(anilist_mutex);
        LP_HASH_VALUE(anilist_revision);
        LP_HASH_VALUE(anilist_count);
        LP_HASH_VALUE(seasonal_count);
        LP_HASH_VALUE(airing_count);
        LP_HASH_VALUE(anilist_loading);
        LP_HASH_VALUE(anilist_error);
        SDL_UnlockMutex(anilist_mutex);
    }
#undef LP_HASH_VALUE
    return signature;
}

static void move_nav(int direction) {
    if (direction == 0) return;
    selected_nav = (selected_nav + direction + NAV_COUNT) % NAV_COUNT;
    content_focus = 0;
    detail_open = 0;
    selected_item = 0;
    repeated_direction = 0;
    direction_repeat_at = 0;
}

static int stick_axis(uint8_t value) {
    if (value < 104) return -1;
    if (value > 152) return 1;
    return 0;
}

static void initialize_dualshock4(void) {
    int32_t userId = ORBIS_USER_SERVICE_USER_ID_INVALID;

    /* Controller support is optional: keep keyboard navigation available if
       the user service or controller cannot be opened. */
    if (sceUserServiceInitialize(NULL) < 0) {
        SDL_Log("LunaPulse: user service unavailable; using keyboard input");
        return;
    }
    if (scePadInit() < 0) {
        SDL_Log("LunaPulse: DualShock 4 service unavailable; using keyboard input");
        return;
    }
    if (sceUserServiceGetInitialUser(&userId) < 0 || userId < 0) {
        SDL_Log("LunaPulse: no active PS4 user; using keyboard input");
        return;
    }

    pad_user_id = userId;
    pad_handle = scePadOpen(userId, 0, 0, NULL);
    pad_retry_at = SDL_GetTicks() + 2000;
    if (pad_handle < 0) {
        SDL_Log("LunaPulse: no DualShock 4 found; using keyboard input");
        pad_handle = -1;
        return;
    }
    SDL_Log("LunaPulse: DualShock 4 connected");
}

static void handle_dualshock4(void) {
    OrbisPadData state;
    uint32_t pressed;
    int direction = 0;
    int horizontal_axis = 0;
    int vertical_axis = 0;
    int right_horizontal_axis = 0;
    int l2_pressed;
    int r2_pressed;

    /* Read one complete controller sample per frame. scePadReadState returns
       the button, stick, and analog-trigger fields together; avoid polling
       twice and combining snapshots from different moments. */
    memset(&state, 0, sizeof(state));
    if (pad_handle < 0) {
        Uint32 now = SDL_GetTicks();
        if (pad_user_id >= 0 && (Sint32)(now - pad_retry_at) >= 0) {
            pad_handle = scePadOpen(pad_user_id, 0, 0, NULL);
            pad_retry_at = now + 2000;
            if (pad_handle >= 0) {
                pad_state_initialized = 0;
                previous_pad_buttons = 0;
                previous_l2_pressed = previous_r2_pressed = 0;
                repeated_direction = 0;
                SDL_Log("Controller reconnected after %u failed retry attempt(s)",
                        pad_reconnect_attempts);
                pad_reconnect_attempts = 0;
            } else {
                ++pad_reconnect_attempts;
                if ((pad_reconnect_attempts % 5u) == 0u)
                    SDL_Log("Controller reconnect still unavailable after %u attempts",
                            pad_reconnect_attempts);
            }
        }
        return;
    }
    {
        int read_result = scePadReadState(pad_handle, &state);
        if (read_result != 0 || !state.connected) {
            static Uint32 last_read_error_log = 0;
            Uint32 now = SDL_GetTicks();
            if (now - last_read_error_log >= 5000) {
                SDL_Log("Controller unavailable: read_result=%d connected=%u; scheduling reconnect",
                        read_result, (unsigned int)state.connected);
                last_read_error_log = now;
            }
            scePadClose(pad_handle);
            pad_handle = -1;
            pad_retry_at = now + 2000;
            pad_state_initialized = 0;
            previous_pad_buttons = 0;
            previous_l2_pressed = previous_r2_pressed = 0;
            repeated_direction = 0;
            direction_repeat_at = 0;
            return;
        }
    }

    if (!pad_state_initialized) {
        previous_pad_buttons = state.buttons;
        previous_l2_pressed = state.analogButtons.l2 >= 150 ||
                              (state.buttons & ORBIS_PAD_BUTTON_L2) != 0;
        previous_r2_pressed = state.analogButtons.r2 >= 150 ||
                              (state.buttons & ORBIS_PAD_BUTTON_R2) != 0;
        pad_state_initialized = 1;
        SDL_Log("Controller input initialized: connected=%u buttons=0x%08x",
                (unsigned int)state.connected, (unsigned int)state.buttons);
        return;
    }
    pressed = state.buttons & ~previous_pad_buttons;
    previous_pad_buttons = state.buttons;

    /* Emit one compact record per button edge, never once per held frame.
       This gives crash reports enough raw input data to diagnose mappings. */
    if (pressed) {
        SDL_Log("Controller edge: pressed=0x%08x held=0x%08x "
                "left=(%u,%u) right=(%u,%u) triggers=(%u,%u) nav=%d focus=%d item=%d",
                (unsigned int)pressed, (unsigned int)state.buttons,
                (unsigned int)state.leftStick.x, (unsigned int)state.leftStick.y,
                (unsigned int)state.rightStick.x, (unsigned int)state.rightStick.y,
                (unsigned int)state.analogButtons.l2,
                (unsigned int)state.analogButtons.r2,
                selected_nav, content_focus, selected_item);
    }

    /* L2/R2 are analog triggers on a DS4; detect a deliberate pull once
       per press, independently of the digital shoulder button bits. */
    l2_pressed = state.analogButtons.l2 >= 150 ||
                 (state.buttons & ORBIS_PAD_BUTTON_L2) != 0;
    r2_pressed = state.analogButtons.r2 >= 150 ||
                 (state.buttons & ORBIS_PAD_BUTTON_R2) != 0;
    if (!detail_open && l2_pressed && !previous_l2_pressed) {
        move_nav(-1);
        repeated_direction = 0;
    } else if (!detail_open && r2_pressed && !previous_r2_pressed) {
        move_nav(1);
        repeated_direction = 0;
    }
    previous_l2_pressed = l2_pressed;
    previous_r2_pressed = r2_pressed;

    /* L1/R1 remain the primary shoulder tab controls. */
    if (!detail_open && (pressed & ORBIS_PAD_BUTTON_L1)) {
        move_nav(-1);
        repeated_direction = 0;
    } else if (!detail_open && (pressed & ORBIS_PAD_BUTTON_R1)) {
        move_nav(1);
        repeated_direction = 0;
    }

    /* D-pad and left-stick navigation share the same repeat behavior.
       Home/Browse use horizontal poster movement while focused; the other
       views use vertical list movement. In the header, left/right changes tabs. */
    if (content_focus && !detail_open &&
        (selected_nav == 0 || selected_nav == 1)) {
        horizontal_axis = stick_axis(state.leftStick.x);
        if (horizontal_axis == 0) {
            right_horizontal_axis = stick_axis(state.rightStick.x);
            horizontal_axis = right_horizontal_axis;
        }
        vertical_axis = stick_axis(state.leftStick.y);
        if (vertical_axis == 0) {
            vertical_axis = stick_axis(state.rightStick.y);
        }
        if (state.buttons & ORBIS_PAD_BUTTON_LEFT) direction = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_RIGHT) direction = 1;
        else if (state.buttons & ORBIS_PAD_BUTTON_UP) direction = -2;
        else if (state.buttons & ORBIS_PAD_BUTTON_DOWN) direction = 2;
        else if (horizontal_axis != 0) direction = horizontal_axis;
        else if (vertical_axis != 0) direction = vertical_axis < 0 ? -2 : 2;
        direction = direction_repeat(direction);
        if (direction == -1) move_content_grid(-1, 0);
        else if (direction == 1) move_content_grid(1, 0);
        else if (direction == -2) move_content_grid(0, -1);
        else if (direction == 2) move_content_grid(0, 1);
    } else if (content_focus && !detail_open) {
        vertical_axis = stick_axis(state.leftStick.y);
        if (vertical_axis == 0) {
            vertical_axis = stick_axis(state.rightStick.y);
        }
        if (state.buttons & ORBIS_PAD_BUTTON_UP) direction = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_DOWN) direction = 1;
        else direction = vertical_axis;
        direction = direction_repeat(direction);
        if (direction) move_content(direction);
    } else if (!detail_open) {
        horizontal_axis = stick_axis(state.leftStick.x);
        if (horizontal_axis == 0) {
            horizontal_axis = stick_axis(state.rightStick.x);
        }
        vertical_axis = stick_axis(state.leftStick.y);
        if (vertical_axis == 0) {
            vertical_axis = stick_axis(state.rightStick.y);
        }
        if (state.buttons & ORBIS_PAD_BUTTON_LEFT) direction = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_RIGHT) direction = 1;
        else direction = horizontal_axis;
        direction = direction_repeat(direction);
        if (direction) move_nav(direction);
        else if ((state.buttons & ORBIS_PAD_BUTTON_DOWN) || vertical_axis > 0) {
            content_focus = 1;
            selected_item = 0;
            direction_repeat(0);
        }
    } else {
        direction_repeat(0);
    }

    /* Triangle or touchpad refreshes AniList. Square saves the focused item.
       Cross selects/opens; Circle backs out. Options opens Profile rather than
       unexpectedly terminating the application. Share is not exposed in the
       OpenOrbis OrbisPadButton enum, so no guessed bit mask is used. */
    if (pressed & (ORBIS_PAD_BUTTON_TRIANGLE | ORBIS_PAD_BUTTON_TOUCH_PAD))
        request_anilist_refresh();

    if (pressed & ORBIS_PAD_BUTTON_CROSS) {
        if (detail_open) {
            toggle_selected_watchlist();
        } else if (!content_focus) {
            content_focus = 1;
            selected_item = 0;
        } else {
            detail_open = 1;
        }
    }
    if (pressed & ORBIS_PAD_BUTTON_SQUARE) {
        if (content_focus && !detail_open)
            toggle_selected_watchlist();
    }
    if (pressed & ORBIS_PAD_BUTTON_CIRCLE) {
        if (detail_open) detail_open = 0;
        else if (content_focus) content_focus = 0;
        else { selected_nav = 0; selected_item = 0; }
    }
    if (pressed & ORBIS_PAD_BUTTON_OPTIONS) {
        detail_open = 0;
        content_focus = 0;
        selected_nav = 4;
        selected_item = 0;
    }
    if (pressed & ORBIS_PAD_BUTTON_L3) {
        detail_open = 0;
        content_focus = 0;
        selected_nav = 0;
        selected_item = 0;
    }
    if (pressed & ORBIS_PAD_BUTTON_R3) {
        detail_open = 0;
        content_focus = 0;
        selected_nav = 4;
        selected_item = 0;
    }
}
static void handle_events(void) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) running = 0;
        if (event.type == SDL_KEYDOWN && !event.key.repeat) {
            switch (event.key.keysym.sym) {
                case SDLK_ESCAPE: running = 0; break;
                case SDLK_LEFT:
                case SDLK_RIGHT:
                    if (detail_open) break;
                    if (content_focus && (selected_nav == 0 || selected_nav == 1))
                        move_content(event.key.keysym.sym == SDLK_LEFT ? -1 : 1);
                    else if (!content_focus)
                        move_nav(event.key.keysym.sym == SDLK_LEFT ? -1 : 1);
                    break;
                case SDLK_UP:
                case SDLK_DOWN:
                    if (detail_open) break;
                    if (content_focus)
                        move_content_grid(0, event.key.keysym.sym == SDLK_UP ? -1 : 1);
                    else
                        move_nav(event.key.keysym.sym == SDLK_UP ? -1 : 1);
                    break;
                case SDLK_r:
                    request_anilist_refresh();
                    break;
                case SDLK_RETURN:
                case SDLK_SPACE:
                    if (detail_open) toggle_selected_watchlist();
                    else if (!content_focus) { content_focus = 1; selected_item = 0; }
                    else detail_open = 1;
                    break;
                case SDLK_BACKSPACE:
                    if (detail_open) detail_open = 0;
                    else content_focus = 0;
                    break;
                default: break;
            }
        }
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    /* Keep startup deliberately minimal while diagnosing PS4 launch freezes.
       Do not initialize SDL game-controller or audio subsystems here. */
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    SDL_Log("LunaPulse: entering SDL_Init");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("LunaPulse: SDL video initialization failed: %s", SDL_GetError());
        return 1;
    }

    lp_log_init();
    SDL_Log("Startup stage: SDL video initialized");

    /* Match the OpenOrbis SDL2 sample: use a window surface rather than
       relying on fullscreen renderer presentation behavior. */
    SDL_Log("Startup stage: creating window");
    SDL_Window *window = SDL_CreateWindow(
        "LunaPulse", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        SCREEN_W, SCREEN_H, 0
    );
    if (!window) {
        SDL_Log("LunaPulse: window creation failed: %s", SDL_GetError());
        SDL_Quit();
        return 2;
    }

    SDL_Log("Startup stage: window created");
    /* This is the surface-renderer sequence used by OpenOrbis' own SDL2
       sample: SDL_GetWindowSurface + SDL_CreateSoftwareRenderer. */
    SDL_Surface *window_surface = SDL_GetWindowSurface(window);
    if (!window_surface) {
        SDL_Log("LunaPulse: window surface unavailable: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 3;
    }

    SDL_Renderer *renderer = SDL_CreateSoftwareRenderer(window_surface);
    if (!renderer) {
        SDL_Log("LunaPulse: software surface renderer creation failed: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 4;
    }

    SDL_Log("Startup stage: software renderer created");
    /* A missing font or artwork decoder must not prevent the native UI from
       starting; catalog networking is launched on the owned worker below. */
    if (lp_font_init(renderer) != 0)
        SDL_Log("LunaPulse: Inter font unavailable; text rendering disabled");
    else
        SDL_Log("Startup stage: Inter font initialized");
    load_watchlist();
    SDL_Log("Startup stage: watchlist loaded");
    anilist_mutex = SDL_CreateMutex();
    if (!anilist_mutex)
        SDL_Log("LunaPulse: AniList mutex unavailable: %s", SDL_GetError());

    initialize_dualshock4();
    request_anilist_refresh();
    SDL_Log("Startup stage: entering main loop");
    {
        Uint32 last_heartbeat = SDL_GetTicks();
        unsigned int frame_count = 0;
        Uint64 next_frame = SDL_GetPerformanceCounter();
        Uint64 frame_ticks = SDL_GetPerformanceFrequency() / 60;
        uint64_t last_ui_signature = UINT64_MAX;
        while (running) {
            uint64_t current_ui_signature;
            Uint64 now;
            ++frame_count;
            if (SDL_GetTicks() - last_heartbeat >= 10000) {
                SDL_Log("Heartbeat: frames=%u nav=%d selected=%d focus=%d",
                        frame_count, selected_nav, selected_item, content_focus);
                frame_count = 0;
                last_heartbeat = SDL_GetTicks();
            }
            handle_events();
            handle_dualshock4();
            current_ui_signature = ui_signature();
            if (current_ui_signature != last_ui_signature) {
                draw_ui(renderer);
                /* OpenOrbis SDL2 sample presents surface-renderer output this way. */
                if (SDL_UpdateWindowSurface(window) != 0) {
                    SDL_Log("LunaPulse: window surface update failed: %s", SDL_GetError());
                    running = 0;
                }
                last_ui_signature = current_ui_signature;
            }
            next_frame += frame_ticks;
            now = SDL_GetPerformanceCounter();
            if (next_frame > now && frame_ticks > 0) {
                Uint64 delay_ms = (next_frame - now) * 1000 /
                                  SDL_GetPerformanceFrequency();
                if (delay_ms > 0) SDL_Delay((Uint32)delay_ms);
            } else {
                next_frame = now;
            }
        }
    }
    SDL_Log("Main loop exited; beginning shutdown");

    if (pad_handle >= 0)
        scePadClose(pad_handle);

    /* Join the owned worker before releasing its mutex or shutting SDL down.
       This prevents a detached network thread from touching destroyed SDL
       synchronization state during application exit. */
    if (anilist_thread) {
        SDL_WaitThread(anilist_thread, NULL);
        anilist_thread = NULL;
    }
    if (anilist_mutex) {
        SDL_DestroyMutex(anilist_mutex);
        anilist_mutex = NULL;
    }

    clear_cover_cache();
    clear_panel_cache();
    lp_image_cache_shutdown();
    lp_font_shutdown();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    lp_log_shutdown();
    SDL_Quit();
    return 0;
}
