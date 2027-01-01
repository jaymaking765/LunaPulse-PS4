#include <SDL.h>
#include "anilist.h"
#include "anilist_json.h"
#include "image_cache.h"
#include "font_renderer.h"
#include "updater.h"
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <stdint.h>
#include <math.h>
#include <dirent.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <orbis/_types/errors.h>

#define SCREEN_W 1920
#define SCREEN_H 1080
#define NAV_COUNT 5

static const char *nav_labels[NAV_COUNT] = {
    "Home", "Browse", "Schedule", "Community", "Profile"
};
static int selected_nav = 0;
static int content_focus = 0;
static int profile_library_focus = 0;
static int profile_watchlist_offset = 0;
static int home_focus_zone = 0;
static int home_scroll_y = 0;
static int browse_scroll_y = 0;
static int search_open = 0;
static char search_query[96];
static int browse_media_type_filter = 0; /* 0=ALL, 1=TV, 2=MOVIE, 3=OVA, 4=ONA, 5=SPECIAL */
static int browse_genre_filter = -1; /* -1=ALL; otherwise index into browse_genres */
static int browse_year_filter = -1;
static int browse_year_mode = 0;
static int browse_sort_mode = 0; /* 0=Trending, 1=Top Rated, 2=Newest, 3=A-Z */
static const char *browse_genres[] = {
    "Action", "Adventure", "Comedy", "Drama", "Fantasy", "Horror",
    "Mystery", "Psychological", "Romance", "Sci-Fi", "Slice of Life",
    "Sports", "Supernatural", "Thriller", "Mecha", "Music"
};
#define BROWSE_GENRE_COUNT ((int)(sizeof(browse_genres) / sizeof(browse_genres[0])))
static int selected_item = 0;
static int detail_open = 0;
static int settings_open = 0;
static int settings_focus = 0;
static int settings_category = 0;
static int header_action_focus = -1;
static int accent_color_index = 0, background_theme_index = 0;
static int show_fps_counter = 0, debug_fps = 0, needs_redraw = 1;
static Uint8 accent_r = 0, accent_g = 168, accent_b = 255;
static Uint8 background_r = 11, background_g = 13, background_b = 18;
static int notifications_open = 0;
static int update_check_started = 0;
static int update_prompt_shown = 0;
static int community_tab = 0;
static int community_votes[3] = {0, 0, 0};
static int scene = 0;
static int detail_episode_index = 0;
static int detail_episode_page = 0;
static int selected_episode_number = 1;
static int player_paused = 1;
static int player_position = 0;
static int active_profile = 0;
static int autoplay_enabled = 1;
static int autoplay_threshold = 90;
static int skip_intro_enabled = 1;
static int hdr_enabled = 0;
static int layout_mode = 0;
static int stream_link_enabled = 0;
static int player_overlay_enabled = 1;
static int chapter_markers_enabled = 1;
static int subtitles_enabled = 1;
static int audio_language_index = 0;
static int subtitle_language_index = 0;
static int notifications_enabled = 1;
static int anilist_enabled = 1;
static int manifest_editing = 0;
static int manifest_key_index = 46;
static int manifest_validation_error = 0;
static char manifest_url[256] = "https://raw.githubusercontent.com/LunaPulse/manifest/main.json";
static char manifest_original[256];
static const char *profile_names[] = {"Alex", "Guest", "New Profile"};
static char local_videos[16][256];
static size_t local_video_count = 0;
static int selected_video = 0;
#define WATCHLIST_ID_CAPACITY 256
static int32_t watchlist_ids[WATCHLIST_ID_CAPACITY];
static uint32_t watchlist_ids_count = 0;
static int running = 1;
static const char *accent_color_names[] = {"Electric Blue", "Neon Violet", "Emerald Green", "Crimson Red", "Amber Gold", "Cyber Pink"};
static const Uint8 accent_palette[6][3] = {{0,168,255},{168,85,247},{16,185,129},{239,68,68},{245,158,11},{236,72,153}};
static const char *background_theme_names[] = {"Obsidian Black", "OLED Pure Black", "Midnight Navy", "Slate Dark"};
static const Uint8 background_palette[4][3] = {{11,13,18},{0,0,0},{13,21,38},{18,22,31}};

#define ANILIST_INITIAL_RESULT_CAP 24
#define ANILIST_RESULT_CAP 48
#define ANILIST_SEASONAL_CAP 24
#define ANILIST_BROWSE_CAP (ANILIST_RESULT_CAP + ANILIST_SEASONAL_CAP)
#define ANILIST_SCHEDULE_CAP 24
#define ANILIST_HERO_SLOT ANILIST_BROWSE_CAP
#define ANILIST_RESPONSE_CAP 262144
static SDL_mutex *anilist_mutex = NULL;
static SDL_Thread *anilist_thread = NULL;
static SDL_Thread *trending_page_thread = NULL;
static SDL_Thread *banner_thread = NULL;
static SDL_Thread *cover_reload_thread = NULL;
static int cover_reload_loading = 0;
static SDL_atomic_t cover_reload_done;
static size_t cover_reload_active_slot = 0;
static int trending_page_loading = 0;
static int trending_page_exhausted = 0;
static int trending_page_next = 2;
static int trending_page_error = 0;
static Uint32 trending_page_retry_after = 0;
static int banner_loading = 0;
static int banner_requested_id = -1;
static int banner_display_id = -1;
static Uint32 banner_retry_after = 0;
static AnilistMedia anilist_items[ANILIST_RESULT_CAP];
static AnilistMedia seasonal_items[ANILIST_SEASONAL_CAP];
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
/* Bound undecoded RAM artwork across all slots, including the hero banner. */
#define LP_COVER_RAM_BYTES_CAP (16u * 1024u * 1024u)
/* Keep decoded cover textures bounded; the least-recently-used texture is
   released on the render thread when the cache reaches this limit. */
#define LP_COVER_TEXTURE_CAPACITY 24
typedef struct {
    uint8_t *bytes;
    size_t length;
    SDL_Texture *texture;
    uint32_t last_used;
    Uint32 retry_after;
    int reload_pending;
} CoverSlot;
static CoverSlot cover_slots[ANILIST_BROWSE_CAP + 1];
static uint32_t cover_texture_clock = 0;
static unsigned int cover_decode_budget = 1;
static int pad_handle = -1;
static int32_t pad_user_id = ORBIS_USER_SERVICE_USER_ID_INVALID;
static Uint32 pad_retry_at = 0;
static unsigned int pad_reconnect_attempts = 0;
static uint32_t previous_pad_buttons = 0;
static int repeated_direction = 0;
static Uint32 direction_repeat_at = 0;
static int previous_l2_pressed = 0;
static int previous_r2_pressed = 0;
static int browse_trigger_pending = 0; /* -1=L2, +1=R2 */
static Uint32 browse_trigger_pending_at = 0;
static int pad_state_initialized = 0;

static FILE *lp_log_file = NULL;
static char lp_log_path[1024];
static SDL_mutex *boot_log_mutex = NULL;
static SDL_atomic_t boot_log_lock_timeouts;
#define LP_BOOT_LOG_LOCK_RETRIES 50

#define LP_PANEL_CACHE_CAPACITY 64
typedef struct {
    SDL_Texture *texture;
    int width, height;
    Uint8 red, green, blue;
    uint32_t last_used;
} LpPanelTexture;
static LpPanelTexture panel_cache[LP_PANEL_CACHE_CAPACITY];
static uint32_t panel_cache_clock;

static int lp_contains_case(const char *text, const char *query);
static int browse_media_matches_search(const AnilistMedia *media, const char *query);
static int browse_search_query_is_empty(const char *query);
static int browse_media_matches_filters(const AnilistMedia *media, const char *query);
static const AnilistMedia *browse_media_at(int index);
static void browse_sort_indices(int *indices, int count);
static void browse_cycle_year_filter(int step);
static void apply_theme_colors(void);
static void clear_panel_cache(void);
static void clear_cover_cache(void);
static void reap_cover_reload_worker(void);
static void request_anilist_refresh(void);
static int copy_selected_media(AnilistMedia *out, size_t *cover_slot);
static int watchlist_loaded_count(void);
static int copy_watchlist_media_at(int visible_index, AnilistMedia *out, size_t *cover_slot);
static void reset_browse_search_selection(void);
void lp_boot_log(const char *step);
static void lp_boot_log_close(void);
static int render_copy_clipped(SDL_Renderer *renderer, SDL_Texture *texture,
                               const SDL_Rect *source,
                               const SDL_Rect *destination);

enum {
    LP_SCENE_MAIN = 0,
    LP_SCENE_PROFILE_PICKER,
    LP_SCENE_PLAYER
};

static void apply_theme_colors(void) {
    if (accent_color_index < 0 || accent_color_index >= 6) accent_color_index = 0;
    if (background_theme_index < 0 || background_theme_index >= 4) background_theme_index = 0;
    accent_r = accent_palette[accent_color_index][0]; accent_g = accent_palette[accent_color_index][1]; accent_b = accent_palette[accent_color_index][2];
    background_r = background_palette[background_theme_index][0]; background_g = background_palette[background_theme_index][1]; background_b = background_palette[background_theme_index][2];
}

static int config_file_path(char *path, size_t capacity, int temporary) {
    const char *filename = temporary ? "config.tmp" : "config.json";
    int written;
    if (mkdir("/data/LunaPulse", 0777) != 0 && errno != EEXIST) {
        SDL_Log("LunaPulse: cannot create /data/LunaPulse: errno=%d", errno);
        return 0;
    }
    written = snprintf(path, capacity, "/data/LunaPulse/%s", filename);
    return written > 0 && (size_t)written < capacity;
}

static int config_fallback_path(char *path, size_t capacity, int temporary) {
    char *directory = SDL_GetPrefPath("LunaPulse", "LunaPulse");
    int written;
    if (!directory) return 0;
    written = snprintf(path, capacity, "%s%s", directory,
                       temporary ? "config.tmp" : "config.json");
    SDL_free(directory);
    return written > 0 && (size_t)written < capacity;
}

static int json_integer(const char *json, const char *key, int fallback) {
    char token[64];
    const char *value;
    char *end;
    long parsed;
    snprintf(token, sizeof(token), "\"%s\"", key);
    value = strstr(json, token);
    if (!value || !(value = strchr(value + strlen(token), ':'))) return fallback;
    ++value;
    while (*value == ' ' || *value == '\t') ++value;
    parsed = strtol(value, &end, 10);
    return end == value ? fallback : (int)parsed;
}

static void json_string(const char *json, const char *key,
                        char *output, size_t capacity) {
    char token[64];
    const char *value;
    size_t used = 0;
    snprintf(token, sizeof(token), "\"%s\"", key);
    value = strstr(json, token);
    if (!value || !(value = strchr(value + strlen(token), ':'))) return;
    value = strchr(value, '"');
    if (!value) return;
    ++value;
    while (*value && *value != '"' && used + 1 < capacity) {
        if (*value == '\\' && value[1]) ++value;
        output[used++] = *value++;
    }
    output[used] = '\0';
}

static void load_config(void) {
    char path[1024];
    char json[2048];
    FILE *input = NULL;
    size_t length;
    if (config_file_path(path, sizeof(path), 0))
        input = fopen(path, "rb");
    if (!input && config_fallback_path(path, sizeof(path), 0))
        input = fopen(path, "rb");
    if (!input) return;
    length = fread(json, 1, sizeof(json) - 1, input);
    if (ferror(input)) {
        fclose(input);
        SDL_Log("LunaPulse: settings read failed");
        return;
    }
    fclose(input);
    json[length] = '\0';
    if (length == 0 || json[0] != '{') {
        SDL_Log("LunaPulse: ignoring malformed settings file");
        return;
    }
    active_profile = json_integer(json, "active_profile", 0);
    if (active_profile < 0 || active_profile >= 3) active_profile = 0;
    autoplay_enabled = !!json_integer(json, "autoplay", 1);
    autoplay_threshold = json_integer(json, "autoplay_threshold", 90);
    if (autoplay_threshold < 85) autoplay_threshold = 85;
    if (autoplay_threshold > 99) autoplay_threshold = 99;
    skip_intro_enabled = !!json_integer(json, "skip_intro", 1);
    hdr_enabled = !!json_integer(json, "hdr", 0);
    layout_mode = json_integer(json, "layout_mode", 0);
    if (layout_mode < 0 || layout_mode > 2) layout_mode = 0;
    stream_link_enabled = !!json_integer(json, "stream_link", 0);
    player_overlay_enabled = !!json_integer(json, "player_overlay", 1);
    chapter_markers_enabled = !!json_integer(json, "chapter_markers", 1);
    subtitles_enabled = !!json_integer(json, "subtitles_enabled", 1);
    audio_language_index = json_integer(json, "audio_language", 0);
    if (audio_language_index < 0 || audio_language_index > 3) audio_language_index = 0;
    subtitle_language_index = json_integer(json, "subtitle_language", 0);
    if (subtitle_language_index < 0 || subtitle_language_index > 3) subtitle_language_index = 0;
    notifications_enabled = !!json_integer(json, "notifications", 1);
    anilist_enabled = !!json_integer(json, "anilist", 1);
    accent_color_index = json_integer(json, "accent_color", 0);
    background_theme_index = json_integer(json, "background_theme", 0);
    show_fps_counter = !!json_integer(json, "show_fps", 0);
    apply_theme_colors();
    community_votes[0] = !!json_integer(json, "vote_0", 0);
    community_votes[1] = !!json_integer(json, "vote_1", 0);
    community_votes[2] = !!json_integer(json, "vote_2", 0);
    json_string(json, "manifest_url", manifest_url, sizeof(manifest_url));
    if (!manifest_url[0])
        snprintf(manifest_url, sizeof(manifest_url),
                 "https://raw.githubusercontent.com/LunaPulse/manifest/main.json");
}

static void save_config(void) {
    char path[1024], temporary[1024];
    FILE *output;
    int written;
    int primary_path_available =
        config_file_path(path, sizeof(path), 0) &&
        config_file_path(temporary, sizeof(temporary), 1);
    if (!primary_path_available) {
        /* If /data is unavailable, use SDL's platform-specific writable
           preference directory instead of silently skipping the save. */
        if (!config_fallback_path(path, sizeof(path), 0) ||
            !config_fallback_path(temporary, sizeof(temporary), 1)) {
            SDL_Log("LunaPulse: settings path unavailable");
            return;
        }
    }
    output = fopen(temporary, "wb");
    if (!output && primary_path_available) {
        /* The primary mount may exist but still reject file creation. */
        if (!config_fallback_path(path, sizeof(path), 0) ||
            !config_fallback_path(temporary, sizeof(temporary), 1)) {
            SDL_Log("LunaPulse: settings fallback path unavailable");
            return;
        }
        output = fopen(temporary, "wb");
    }
    if (!output) {
        SDL_Log("LunaPulse: cannot open settings save file");
        return;
    }
    written = fprintf(output,
        "{\n  \"active_profile\": %d,\n  \"autoplay\": %d,\n"
        "  \"autoplay_threshold\": %d,\n  \"skip_intro\": %d,\n"
        "  \"hdr\": %d,\n  \"layout_mode\": %d,\n"
        "  \"stream_link\": %d,\n  \"player_overlay\": %d,\n"
        "  \"chapter_markers\": %d,\n  \"subtitles_enabled\": %d,\n"
        "  \"audio_language\": %d,\n  \"subtitle_language\": %d,\n"
        "  \"notifications\": %d,\n  \"anilist\": %d,\n"
        "  \"accent_color\": %d,\n  \"background_theme\": %d,\n"
        "  \"show_fps\": %d,\n"
        "  \"vote_0\": %d,\n  \"vote_1\": %d,\n  \"vote_2\": %d,\n"
        "  \"manifest_url\": \"",
        active_profile, autoplay_enabled, autoplay_threshold,
        skip_intro_enabled, hdr_enabled, layout_mode,
        stream_link_enabled, player_overlay_enabled, chapter_markers_enabled,
        subtitles_enabled, audio_language_index, subtitle_language_index,
        notifications_enabled, anilist_enabled,
        accent_color_index, background_theme_index, show_fps_counter,
        community_votes[0], community_votes[1], community_votes[2]);
    if (written < 0) {
        fclose(output);
        remove(temporary);
        SDL_Log("LunaPulse: settings write failed");
        return;
    }
    for (const char *p = manifest_url; *p; ++p) {
        if (*p == '"' || *p == '\\') fputc('\\', output);
        fputc(*p, output);
    }
    fputs("\"\n}\n", output);
    if (fflush(output) != 0 || ferror(output)) {
        fclose(output);
        remove(temporary);
        SDL_Log("LunaPulse: settings flush failed");
        return;
    }
    if (fclose(output) != 0) {
        remove(temporary);
        SDL_Log("LunaPulse: settings close failed");
        return;
    }
    if (rename(temporary, path) != 0) {
        remove(temporary);
        SDL_Log("LunaPulse: settings could not be finalized");
    }
}

static void scan_video_directory(const char *directory) {
    DIR *handle = opendir(directory);
    struct dirent *entry;
    if (!handle) return;
    while ((entry = readdir(handle)) != NULL &&
           local_video_count < sizeof(local_videos) / sizeof(local_videos[0])) {
        const char *extension = strrchr(entry->d_name, '.');
        char path[512];
        struct stat info;
        if (!extension || (strcasecmp(extension, ".mp4") != 0 &&
                           strcasecmp(extension, ".m4v") != 0)) continue;
        int written = snprintf(path, sizeof(path), "%s/%s", directory,
                               entry->d_name);
        if (written <= 0 || (size_t)written >= sizeof(path) ||
            stat(path, &info) != 0 || !S_ISREG(info.st_mode)) continue;
        snprintf(local_videos[local_video_count],
                 sizeof(local_videos[local_video_count]), "%.255s",
                 entry->d_name);
        ++local_video_count;
    }
    closedir(handle);
}

static void scan_local_videos(void) {
    local_video_count = 0;
    scan_video_directory("/data/LunaPulse/videos");
    scan_video_directory("/mnt/usb0");
    scan_video_directory("/mnt/usb1");
    if ((size_t)selected_video >= local_video_count) selected_video = 0;
}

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

static int lp_boot_log_try_lock(void) {
    if (!boot_log_mutex) return 1;
    for (int attempt = 0; attempt < LP_BOOT_LOG_LOCK_RETRIES; ++attempt) {
        if (SDL_TryLockMutex(boot_log_mutex) == 0) return 1;
        SDL_Delay(1);
    }
    SDL_AtomicAdd(&boot_log_lock_timeouts, 1);
    return 0;
}

static void lp_log_output(void *userdata, int category,
                          SDL_LogPriority priority, const char *message) {
    FILE *file = (FILE *)userdata;
    if (!file || !message) return;
    if (!lp_boot_log_try_lock()) {
        fprintf(stderr, "LunaPulse: diagnostic log mutex timeout (SDL log)\n");
        return;
    }
    fprintf(file, "[%10u ms] [%s] [cat:%d] %s\n",
            (unsigned int)SDL_GetTicks(),
            lp_log_priority_name(priority), category, message);
    fflush(file);
    if (boot_log_mutex) SDL_UnlockMutex(boot_log_mutex);
}

void lp_boot_log(const char *step) {
    if (!lp_log_file || !step) return;
    if (!lp_boot_log_try_lock()) {
        fprintf(stderr, "LunaPulse: diagnostic log mutex timeout at: %.160s\n",
                step);
        return;
    }
    fprintf(lp_log_file, "BOOT: %s\n", step);
    fflush(lp_log_file);
    if (boot_log_mutex) SDL_UnlockMutex(boot_log_mutex);
}

static void lp_boot_log_close(void) {
    if (!lp_log_file) return;
    fclose(lp_log_file);
    lp_log_file = NULL;
}

/* Open the boot log before SDL initialization so early startup failures leave
   a flushed breadcrumb at the PS4 data path. */
static void lp_boot_log_init(void) {
    struct stat info;
    if (mkdir("/data/LunaPulse", 0777) != 0 && errno != EEXIST) {
        fprintf(stderr, "LunaPulse: mkdir /data/LunaPulse failed: errno=%d\n",
                errno);
        return;
    }
    if (stat("/data/LunaPulse", &info) != 0 || !S_ISDIR(info.st_mode)) {
        fprintf(stderr, "LunaPulse: /data/LunaPulse is not a directory\n");
        return;
    }
    /* Preserve the previous launch log before opening a fresh session. */
    if (rename("/data/LunaPulse/boot.log",
               "/data/LunaPulse/boot.prev.log") != 0 && errno != ENOENT) {
        fprintf(stderr, "LunaPulse: previous boot log could not be preserved: errno=%d\n",
                errno);
    }
    lp_log_file = fopen("/data/LunaPulse/boot.log", "wb");
    if (!lp_log_file) {
        fprintf(stderr, "LunaPulse: cannot open /data/LunaPulse/boot.log: errno=%d\n",
                errno);
        return;
    }
    snprintf(lp_log_path, sizeof(lp_log_path), "/data/LunaPulse/boot.log");
    lp_boot_log("process entered; boot.log opened");
}

/* SDL diagnostics share the early boot log and flush every line. */
static void lp_log_init(void) {
    char *directory = NULL;
    int written;

    if (lp_log_file) {
        SDL_LogSetOutputFunction(lp_log_output, lp_log_file);
        SDL_Log("============================================================");
        SDL_Log("LunaPulse diagnostic session started");
        SDL_Log("Log file: %s", lp_log_path);
        SDL_Log("Build: %s %s", __DATE__, __TIME__);
        return;
    }

    /* If the PS4 data mount is unavailable, use SDL's writable preference
       directory for post-SDL diagnostics. */
    if (!lp_log_file) {
        directory = SDL_GetPrefPath("LunaPulse", "LunaPulse");
        if (directory) {
            written = snprintf(lp_log_path, sizeof(lp_log_path),
                               "%sboot.log", directory);
            SDL_free(directory);
            if (written <= 0 || (size_t)written >= sizeof(lp_log_path)) {
                lp_log_path[0] = '\0';
            } else {
                lp_log_file = fopen(lp_log_path, "wb");
            }
        }
    }
    if (!lp_log_file) {
        lp_log_path[0] = '\0';
        SDL_Log("LunaPulse: boot log unavailable; continuing without file logging");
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
    lp_boot_log_close();
}

static void fill(SDL_Renderer *renderer, int x, int y, int w, int h,
                 Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Rect rect = { x, y, w, h };
    if (!renderer || w <= 0 || h <= 0 || x >= SCREEN_W || y >= SCREEN_H)
        return;
    if (rect.x < 0) { rect.w += rect.x; rect.x = 0; }
    if (rect.y < 0) { rect.h += rect.y; rect.y = 0; }
    if (rect.x + rect.w > SCREEN_W) rect.w = SCREEN_W - rect.x;
    if (rect.y + rect.h > SCREEN_H) rect.h = SCREEN_H - rect.y;
    if (rect.w <= 0 || rect.h <= 0) return;
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderFillRect(renderer, &rect);
}

static int render_copy_clipped(SDL_Renderer *renderer, SDL_Texture *texture,
                               const SDL_Rect *source,
                               const SDL_Rect *destination) {
    SDL_Rect original, clipped, source_rect;
    int texture_w, texture_h, output_w = SCREEN_W, output_h = SCREEN_H;
    if (!renderer || !texture || !destination ||
        destination->w <= 0 || destination->h <= 0) return -1;
    if (SDL_QueryTexture(texture, NULL, NULL, &texture_w, &texture_h) != 0 ||
        texture_w <= 0 || texture_h <= 0) return -1;
    if (SDL_GetRendererOutputSize(renderer, &output_w, &output_h) != 0 ||
        output_w <= 0 || output_h <= 0) {
        output_w = SCREEN_W;
        output_h = SCREEN_H;
    }

    original = *destination;
    clipped = original;
    if (clipped.x < 0) {
        clipped.w += clipped.x;
        clipped.x = 0;
    }
    if (clipped.y < 0) {
        clipped.h += clipped.y;
        clipped.y = 0;
    }
    if (clipped.x >= output_w || clipped.y >= output_h) return 0;
    if (clipped.x + clipped.w > output_w)
        clipped.w = output_w - clipped.x;
    if (clipped.y + clipped.h > output_h)
        clipped.h = output_h - clipped.y;
    if (clipped.w <= 0 || clipped.h <= 0) return 0;

    if (source) source_rect = *source;
    else source_rect = (SDL_Rect){0, 0, texture_w, texture_h};
    if (source_rect.x < 0 || source_rect.y < 0 ||
        source_rect.w <= 0 || source_rect.h <= 0 ||
        source_rect.x + source_rect.w > texture_w ||
        source_rect.y + source_rect.h > texture_h) return -1;

    {
        int left = clipped.x - original.x;
        int top = clipped.y - original.y;
        int right = original.x + original.w - (clipped.x + clipped.w);
        int bottom = original.y + original.h - (clipped.y + clipped.h);
        int src_left = (int)((double)left * source_rect.w / original.w);
        int src_top = (int)((double)top * source_rect.h / original.h);
        int src_right = (int)((double)right * source_rect.w / original.w);
        int src_bottom = (int)((double)bottom * source_rect.h / original.h);
        source_rect.x += src_left;
        source_rect.y += src_top;
        source_rect.w -= src_left + src_right;
        source_rect.h -= src_top + src_bottom;
    }
    if (source_rect.w <= 0 || source_rect.h <= 0) return 0;
    return SDL_RenderCopy(renderer, texture, &source_rect, &clipped);
}

static void draw_outline(SDL_Renderer *renderer, int x, int y, int w, int h,
                         Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Rect rect = { x, y, w, h };
    if (!renderer || w <= 0 || h <= 0 || x >= SCREEN_W || y >= SCREEN_H)
        return;
    if (rect.x < 0) { rect.w += rect.x; rect.x = 0; }
    if (rect.y < 0) { rect.h += rect.y; rect.y = 0; }
    if (rect.x + rect.w > SCREEN_W) rect.w = SCREEN_W - rect.x;
    if (rect.y + rect.h > SCREEN_H) rect.h = SCREEN_H - rect.y;
    if (rect.w <= 0 || rect.h <= 0) return;
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderDrawRect(renderer, &rect);
    if (rect.w > 2 && rect.h > 2) {
        rect.x++; rect.y++; rect.w -= 2; rect.h -= 2;
        SDL_RenderDrawRect(renderer, &rect);
    }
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
    SDL_SetRenderDrawColor(renderer, accent_r, accent_g, accent_b, 255);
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
    draw_filled_circle(renderer, x + 20, y + 20, 22, accent_r, accent_g, accent_b, 32);
    draw_filled_circle(renderer, x + 20, y + 20, 19, accent_r, accent_g, accent_b, 255);
    draw_filled_circle(renderer, x + 29, y + 14, 17, background_r, background_g, background_b, 255);
    SDL_SetRenderDrawColor(renderer, accent_r, accent_g, accent_b, 255);
    SDL_RenderDrawLine(renderer, x + 17, y + 13, x + 31, y + 20);
    SDL_RenderDrawLine(renderer, x + 31, y + 20, x + 17, y + 27);
    SDL_RenderDrawLine(renderer, x + 17, y + 27, x + 17, y + 13);
}

static int content_item_count(void) {
    size_t count = 0;
    if (selected_nav == 1) {
        /* Browse contains the published trending and seasonal entries only.
           Do not invent selectable cards while the catalog is still empty. */
        if (!anilist_mutex || SDL_LockMutex(anilist_mutex) != 0)
            return 0;
        count = anilist_count + seasonal_count;
        SDL_UnlockMutex(anilist_mutex);
        if (count > ANILIST_BROWSE_CAP)
            count = ANILIST_BROWSE_CAP;
        return (int)count;
    }
    switch (selected_nav) {
        case 0: return 12;
        case 2:
            /* The Schedule view renders only real airing entries. Keep
               controller focus within that same bounded list. */
            if (!anilist_mutex || SDL_LockMutex(anilist_mutex) != 0)
                return 0;
            count = airing_count;
            SDL_UnlockMutex(anilist_mutex);
            if (count > 12) count = 12;
            return (int)count;
        case 3: return 3;
        case 4: return 3 + watchlist_loaded_count();
        default: return 3;
    }
}

static const char *selected_item_title(void) {
    static char title[ANILIST_TITLE_CAP];
    if (selected_nav == 4 && selected_item >= 3) {
        AnilistMedia media;
        if (copy_selected_media(&media, NULL)) {
            snprintf(title, sizeof(title), "%.127s",
                     media.english[0] ? media.english : media.romaji);
            return title;
        }
        return "Saved title unavailable";
    }
    if (selected_nav == 2 && anilist_mutex) {
        if (SDL_LockMutex(anilist_mutex) != 0) return "Loading...";
        if (selected_item >= 0 && (size_t)selected_item < airing_count) {
            const AnilistMedia *media = &airing_items[selected_item].media;
            snprintf(title, sizeof(title), "%.127s",
                     media->english[0] ? media->english : media->romaji);
            SDL_UnlockMutex(anilist_mutex);
            return title;
        }
        SDL_UnlockMutex(anilist_mutex);
    }
    if ((selected_nav == 0 || selected_nav == 1) && anilist_mutex) {
        if (SDL_LockMutex(anilist_mutex) != 0) return "Loading...";
        if (selected_nav == 0 && selected_item >= 6 &&
            (size_t)(selected_item - 6) < seasonal_count) {
            const AnilistMedia *media = &seasonal_items[selected_item - 6];
            const char *live = media->english[0] ? media->english : media->romaji;
            snprintf(title, sizeof(title), "%.127s", live);
            SDL_UnlockMutex(anilist_mutex);
            return title;
        }
        if (selected_nav == 1 && selected_item >= 0 &&
            (size_t)selected_item >= anilist_count &&
            (size_t)selected_item - anilist_count < seasonal_count) {
            const AnilistMedia *media =
                &seasonal_items[(size_t)selected_item - anilist_count];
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

static int watchlist_has_id(int media_id) {
    if (media_id <= 0) return 0;
    for (uint32_t i = 0; i < watchlist_ids_count; ++i)
        if (watchlist_ids[i] == media_id) return 1;
    return 0;
}

static int watchlist_count(void) {
    return (int)watchlist_ids_count;
}

static int selected_item_saved(void) {
    AnilistMedia media;
    return copy_selected_media(&media, NULL) && watchlist_has_id(media.id);
}

typedef struct {
    char magic[8];
    uint32_t version;
    uint32_t count;
    int32_t ids[WATCHLIST_ID_CAPACITY];
} WatchlistIdsFile;

static int watchlist_ids_file_path(char *path, size_t capacity, int temporary) {
    char *directory = SDL_GetPrefPath("LunaPulse", "LunaPulse");
    int written;
    if (!directory) {
        SDL_Log("LunaPulse: ID watchlist directory unavailable: %s", SDL_GetError());
        return 0;
    }
    written = snprintf(path, capacity, "%s%s", directory,
                       temporary ? "watchlist_ids.tmp" : "watchlist_ids.dat");
    SDL_free(directory);
    return written > 0 && (size_t)written < capacity;
}

static void load_watchlist_ids(void) {
    char path[1024];
    WatchlistIdsFile file;
    FILE *input;
    if (!watchlist_ids_file_path(path, sizeof(path), 0)) return;
    input = fopen(path, "rb");
    if (!input) return;
    memset(&file, 0, sizeof(file));
    if (fread(&file, sizeof(file), 1, input) == 1 &&
        fgetc(input) == EOF &&
        memcmp(file.magic, "LUNAWID1", 8) == 0 &&
        file.version == 1 && file.count <= WATCHLIST_ID_CAPACITY) {
        int valid = 1;
        for (uint32_t i = 0; i < file.count && valid; ++i) {
            if (file.ids[i] <= 0) { valid = 0; break; }
            for (uint32_t j = 0; j < i; ++j)
                if (file.ids[j] == file.ids[i]) { valid = 0; break; }
        }
        if (valid) {
            memcpy(watchlist_ids, file.ids, file.count * sizeof(file.ids[0]));
            watchlist_ids_count = file.count;
        } else {
            SDL_Log("LunaPulse: ignored invalid AniList ID watchlist entries");
        }
    } else {
        SDL_Log("LunaPulse: ignored invalid or unsupported AniList ID watchlist file");
    }
    fclose(input);
}

static void save_watchlist_ids(void) {
    char path[1024], temporary[1024];
    WatchlistIdsFile file;
    FILE *output;
    memset(&file, 0, sizeof(file));
    memcpy(file.magic, "LUNAWID1", 8);
    file.version = 1;
    file.count = watchlist_ids_count;
    memcpy(file.ids, watchlist_ids, watchlist_ids_count * sizeof(file.ids[0]));
    if (!watchlist_ids_file_path(path, sizeof(path), 0) ||
        !watchlist_ids_file_path(temporary, sizeof(temporary), 1)) return;
    output = fopen(temporary, "wb");
    if (!output) {
        SDL_Log("LunaPulse: cannot open AniList ID watchlist save file");
        return;
    }
    if (fwrite(&file, sizeof(file), 1, output) != 1 || fflush(output) != 0) {
        SDL_Log("LunaPulse: AniList ID watchlist write failed");
        fclose(output);
        remove(temporary);
        return;
    }
    if (fclose(output) != 0 || rename(temporary, path) != 0) {
        SDL_Log("LunaPulse: AniList ID watchlist save could not be finalized");
        remove(temporary);
    }
}

static void toggle_selected_watchlist(void) {
    AnilistMedia media;
    uint32_t found = WATCHLIST_ID_CAPACITY;
    if (!copy_selected_media(&media, NULL) || media.id <= 0) return;
    for (uint32_t i = 0; i < watchlist_ids_count; ++i) {
        if (watchlist_ids[i] == media.id) { found = i; break; }
    }
    if (found < watchlist_ids_count) {
        for (uint32_t i = found + 1; i < watchlist_ids_count; ++i)
            watchlist_ids[i - 1] = watchlist_ids[i];
        --watchlist_ids_count;
        watchlist_ids[watchlist_ids_count] = 0;
    } else {
        if (watchlist_ids_count >= WATCHLIST_ID_CAPACITY) {
            SDL_Log("LunaPulse: AniList ID watchlist is full");
            return;
        }
        watchlist_ids[watchlist_ids_count++] = media.id;
    }
    save_watchlist_ids();
}

static int publish_downloaded_cover(const char *url, size_t slot,
                                     const char *kind, size_t item_index,
                                     int media_id, size_t max_bytes) {
    uint8_t *transfer_buffer = NULL;
    uint8_t *owned_buffer = NULL;
    size_t image_size = 0;
    int result;
    char crumb[256];

    (void)media_id; /* Artwork is intentionally RAM-only; never write cover files. */
    if (!url || !url[0] ||
        slot >= sizeof(cover_slots) / sizeof(cover_slots[0]))
        return -1;

    snprintf(crumb, sizeof(crumb), "ARTWORK: %s[%u] RAM fetch begin",
             kind, (unsigned int)item_index);
    lp_boot_log(crumb);
    if (max_bytes == 0) max_bytes = LP_COVER_MAX_BYTES;
    transfer_buffer = (uint8_t *)malloc(max_bytes);
    if (!transfer_buffer) {
        lp_boot_log("ARTWORK: RAM transfer buffer allocation failed");
        return -2;
    }

    result = anilist_fetch_cover(url, transfer_buffer, max_bytes, &image_size);
    snprintf(crumb, sizeof(crumb),
             "ARTWORK: %s[%u] RAM fetch end result=%d bytes=%u",
             kind, (unsigned int)item_index, result, (unsigned int)image_size);
    lp_boot_log(crumb);
    if (result != 0 || image_size == 0 || image_size > max_bytes) {
        snprintf(crumb, sizeof(crumb),
                 "ARTWORK: handoff rejected slot=%u result=%d size=%u cap=%u",
                 (unsigned int)slot, result, (unsigned int)image_size,
                 (unsigned int)max_bytes);
        lp_boot_log(crumb);
        free(transfer_buffer);
        return result ? result : -3;
    }

    /* Avoid realloc on the PS4 runtime allocator. The fetch buffer was
       allocated with malloc(max_bytes); copy only the received image bytes
       into an exact-sized malloc allocation, then release the transfer
       buffer. Ownership of owned_buffer moves to cover_slots below. */
    snprintf(crumb, sizeof(crumb),
             "ARTWORK: handoff 01 before compact malloc slot=%u ptr=%p size=%u cap=%u",
             (unsigned int)slot, (void *)transfer_buffer,
             (unsigned int)image_size, (unsigned int)max_bytes);
    lp_boot_log(crumb);
    owned_buffer = (uint8_t *)malloc(image_size);
    if (!owned_buffer) {
        lp_boot_log("ARTWORK: compact image allocation failed");
        free(transfer_buffer);
        return -4;
    }
    memcpy(owned_buffer, transfer_buffer, image_size);
    free(transfer_buffer);
    transfer_buffer = NULL;
    lp_boot_log("ARTWORK: handoff 02 compact copy complete");

    lp_boot_log("ARTWORK: handoff 03 before mutex lock");
    if (SDL_LockMutex(anilist_mutex) != 0) {
        free(owned_buffer);
        lp_boot_log("ARTWORK: catalog mutex lock failed at handoff");
        return -5;
    }
    lp_boot_log("ARTWORK: handoff 04 after mutex lock");

    {
        size_t cached_bytes = 0;
        size_t previous_size = cover_slots[slot].length;
        for (size_t i = 0; i < ANILIST_HERO_SLOT + 1; ++i) {
            if (cover_slots[i].bytes)
                cached_bytes += cover_slots[i].length;
        }
        snprintf(crumb, sizeof(crumb),
                 "ARTWORK: handoff 04b budget slot=%u cached=%u prev=%u new=%u cap=%u",
                 (unsigned int)slot, (unsigned int)cached_bytes,
                 (unsigned int)previous_size, (unsigned int)image_size,
                 (unsigned int)LP_COVER_RAM_BYTES_CAP);
        lp_boot_log(crumb);
        if (cached_bytes < previous_size ||
            cached_bytes - previous_size > LP_COVER_RAM_BYTES_CAP ||
            image_size > LP_COVER_RAM_BYTES_CAP -
                         (cached_bytes - previous_size)) {
            SDL_UnlockMutex(anilist_mutex);
            free(owned_buffer);
            lp_boot_log("ARTWORK: RAM cache budget reached; image deferred");
            return -6;
        }
    }

    snprintf(crumb, sizeof(crumb),
             "ARTWORK: handoff 05 before free slot=%u old_ptr=%p",
             (unsigned int)slot, (void *)cover_slots[slot].bytes);
    lp_boot_log(crumb);
    free(cover_slots[slot].bytes);
    cover_slots[slot].bytes = owned_buffer;
    cover_slots[slot].length = image_size;
    ++anilist_revision;
    lp_boot_log("ARTWORK: handoff 06 before mutex unlock");
    SDL_UnlockMutex(anilist_mutex);
    lp_boot_log("ARTWORK: handoff 07 after mutex unlock");

    snprintf(crumb, sizeof(crumb), "ARTWORK: %s[%u] RAM bytes published slot=%u",
             kind, (unsigned int)item_index, (unsigned int)slot);
    lp_boot_log(crumb);
    return 0;
}

static int publish_media_cover(const AnilistMedia *media, size_t slot,
                               const char *kind, size_t item_index,
                               size_t max_bytes) {
    int result;
    if (!media) return -1;

    result = publish_downloaded_cover(media->cover_url, slot, kind,
                                      item_index, media->id, max_bytes);
    if (result != 0 && media->extra_large_cover_url[0] &&
        strcmp(media->cover_url, media->extra_large_cover_url) != 0) {
        lp_boot_log("ARTWORK: extraLarge cover failed; trying large fallback");
        result = publish_downloaded_cover(media->extra_large_cover_url, slot,
                                          kind, item_index, media->id,
                                          max_bytes);
    }
    return result;
}

typedef struct {
    size_t slot;
    int media_id;
    char cover_url[ANILIST_COVER_CAP];
    char fallback_url[ANILIST_COVER_CAP];
} CoverReloadJob;

static int cover_reload_worker(void *opaque) {
    CoverReloadJob *job = (CoverReloadJob *)opaque;
    int result = -1;
    char crumb[128];
    if (job) {
        snprintf(crumb, sizeof(crumb),
                 "ARTWORK: worker start job=%p slot=%u",
                 (void *)job, (unsigned int)job->slot);
        lp_boot_log(crumb);
        result = publish_downloaded_cover(job->cover_url, job->slot,
                                          "LRU_RELOAD", job->slot,
                                          job->media_id, LP_COVER_MAX_BYTES);
        if (result != 0 && job->fallback_url[0] &&
            strcmp(job->cover_url, job->fallback_url) != 0) {
            result = publish_downloaded_cover(job->fallback_url, job->slot,
                                              "LRU_RELOAD_FALLBACK",
                                              job->slot, job->media_id,
                                              LP_COVER_MAX_BYTES);
        }
        lp_boot_log("ARTWORK: worker before completion mutex");
        if (anilist_mutex && SDL_LockMutex(anilist_mutex) == 0) {
            if (job->slot < sizeof(cover_slots) / sizeof(cover_slots[0])) {
                cover_slots[job->slot].reload_pending = 0;
                cover_slots[job->slot].retry_after =
                    result == 0 ? 0 : SDL_GetTicks() + 5000;
            }
            cover_reload_loading = 0;
            ++anilist_revision;
            SDL_UnlockMutex(anilist_mutex);
            lp_boot_log("ARTWORK: worker after completion mutex");
        } else {
            lp_boot_log("ARTWORK: worker completion mutex lock failed");
        }
        snprintf(crumb, sizeof(crumb),
                 "ARTWORK: worker 01 before free job=%p result=%d",
                 (void *)job, result);
        lp_boot_log(crumb);
        free(job);
        lp_boot_log("ARTWORK: worker 02 after free(job)");
    }
    /* Publish completion independently of the catalog mutex. The render
       thread may reap only after this flag is set, never on a failed lock. */
    SDL_AtomicSet(&cover_reload_done, 1);
    lp_boot_log("ARTWORK: worker 03 exit");
    return result;
}

/* Called with anilist_mutex held by draw_cached_cover. */
static void request_cover_reload(size_t slot) {
    const AnilistMedia *media = NULL;
    CoverReloadJob *job;
    if (slot >= ANILIST_HERO_SLOT || cover_reload_loading ||
        cover_reload_thread || cover_slots[slot].reload_pending ||
        (cover_slots[slot].retry_after != 0 &&
         (Sint32)(SDL_GetTicks() - cover_slots[slot].retry_after) < 0))
        return;
    if (slot < anilist_count) {
        media = &anilist_items[slot];
    } else if (slot >= ANILIST_RESULT_CAP &&
               slot - ANILIST_RESULT_CAP < seasonal_count) {
        media = &seasonal_items[slot - ANILIST_RESULT_CAP];
    }
    if (!media || (!media->cover_url[0] &&
                   !media->extra_large_cover_url[0])) return;

    job = (CoverReloadJob *)calloc(1, sizeof(*job));
    if (!job) return;
    job->slot = slot;
    job->media_id = media->id;
    snprintf(job->cover_url, sizeof(job->cover_url), "%s", media->cover_url);
    snprintf(job->fallback_url, sizeof(job->fallback_url), "%s",
             media->extra_large_cover_url);
    cover_slots[slot].reload_pending = 1;
    cover_reload_loading = 1;
    cover_reload_active_slot = slot;
    SDL_AtomicSet(&cover_reload_done, 0);
    cover_reload_thread = SDL_CreateThread(cover_reload_worker,
                                           "LunaPulseCoverReload", job);
    if (!cover_reload_thread) {
        cover_slots[slot].reload_pending = 0;
        cover_reload_loading = 0;
        cover_slots[slot].retry_after = SDL_GetTicks() + 5000;
        free(job);
        SDL_Log("LunaPulse: could not start artwork reload: %s", SDL_GetError());
    }
}

static void reap_cover_reload_worker(void) {
    if (!cover_reload_thread || !SDL_AtomicGet(&cover_reload_done))
        return;

    /* The atomic completion flag is set at the very end of the worker.
       Waiting here therefore cannot stall the render loop on network I/O. */
    SDL_WaitThread(cover_reload_thread, NULL);
    cover_reload_thread = NULL;

    /* Recover bookkeeping if the worker could not acquire the mutex while
       publishing its completion state. */
    if (anilist_mutex && SDL_LockMutex(anilist_mutex) == 0) {
        if (cover_reload_active_slot <
            sizeof(cover_slots) / sizeof(cover_slots[0]))
            cover_slots[cover_reload_active_slot].reload_pending = 0;
        cover_reload_loading = 0;
        SDL_UnlockMutex(anilist_mutex);
    }
}

typedef struct {
    char url[ANILIST_BANNER_CAP];
    int media_id;
} BannerJob;

static int focused_banner_worker(void *opaque) {
    BannerJob *job = (BannerJob *)opaque;
    int result = -1;
    if (job) {
        lp_boot_log("BANNER: focused banner download started");
        result = publish_downloaded_cover(job->url, ANILIST_HERO_SLOT,
                                          "FOCUSED_BANNER", 0, 0,
                                          ANILIST_BANNER_MAX_BYTES);
        if (anilist_mutex && SDL_LockMutex(anilist_mutex) == 0) {
            if (result == 0) {
                banner_display_id = job->media_id;
                banner_retry_after = 0;
            } else {
                /* A failed banner must be eligible for a later retry even if
                   the same anime remains focused. Back off to avoid a request
                   on every frame while the CDN or network is unavailable. */
                if (banner_requested_id == job->media_id)
                    banner_requested_id = -1;
                banner_retry_after = SDL_GetTicks() + 5000;
            }
            banner_loading = 0;
            ++anilist_revision;
            SDL_UnlockMutex(anilist_mutex);
        }
        lp_boot_log(result == 0 ? "BANNER: focused banner published" :
                                  "BANNER: focused banner failed");
        free(job);
    }
    return result;
}

static void update_focused_banner(void) {
    AnilistMedia media;
    BannerJob *job;
    int loading;
    int requested_id;
    Uint32 retry_after;
    if (selected_nav != 0 || scene != LP_SCENE_MAIN || !anilist_mutex)
        return;
    if (!copy_selected_media(&media, NULL) || media.id <= 0 ||
        !media.banner_url[0])
        return;

    if (SDL_LockMutex(anilist_mutex) != 0) return;
    loading = banner_loading || anilist_loading;
    requested_id = banner_requested_id;
    retry_after = banner_retry_after;
    SDL_UnlockMutex(anilist_mutex);
    if (media.id == requested_id || loading ||
        (retry_after != 0 &&
         (Sint32)(SDL_GetTicks() - retry_after) < 0))
        return;

    if (banner_thread) {
        SDL_WaitThread(banner_thread, NULL);
        banner_thread = NULL;
    }

    job = (BannerJob *)calloc(1, sizeof(*job));
    if (!job) return;
    snprintf(job->url, sizeof(job->url), "%s", media.banner_url);
    job->media_id = media.id;

    if (SDL_LockMutex(anilist_mutex) != 0) {
        free(job);
        return;
    }
    if (cover_slots[ANILIST_HERO_SLOT].texture) {
        SDL_DestroyTexture(cover_slots[ANILIST_HERO_SLOT].texture);
        cover_slots[ANILIST_HERO_SLOT].texture = NULL;
    }
    free(cover_slots[ANILIST_HERO_SLOT].bytes);
    cover_slots[ANILIST_HERO_SLOT].bytes = NULL;
    cover_slots[ANILIST_HERO_SLOT].length = 0;
    banner_loading = 1;
    banner_requested_id = media.id;
    banner_display_id = -1;
    SDL_UnlockMutex(anilist_mutex);

    banner_thread = SDL_CreateThread(focused_banner_worker,
                                     "LunaPulseFocusedBanner", job);
    if (!banner_thread) {
        if (SDL_LockMutex(anilist_mutex) == 0) {
            banner_loading = 0;
            banner_requested_id = -1;
            banner_retry_after = SDL_GetTicks() + 5000;
            SDL_UnlockMutex(anilist_mutex);
        }
        free(job);
        SDL_Log("LunaPulse: could not start focused banner worker: %s",
                SDL_GetError());
    }
}

static int anilist_worker(void *unused) {
    typedef struct {
        char response[ANILIST_RESPONSE_CAP];
        AnilistMedia trending[ANILIST_INITIAL_RESULT_CAP];
        AnilistMedia seasonal[ANILIST_SEASONAL_CAP];
        AnilistSchedule schedule[ANILIST_SCHEDULE_CAP];
    } WorkerData;
    WorkerData *data;
    size_t response_size = 0, parsed_count = 0, season_count = 0;
    size_t schedule_count = 0;
    int result;
    (void)unused;
    lp_boot_log("WORKER: entry");
    data = (WorkerData *)calloc(1, sizeof(*data));
    if (!data) {
        lp_boot_log("WORKER: failed to allocate bounded catalog buffers");
        if (SDL_LockMutex(anilist_mutex) == 0) {
            anilist_error = -201;
            anilist_loading = 0;
            ++anilist_revision;
            SDL_UnlockMutex(anilist_mutex);
        }
        return 0;
    }
    /* Keep SDL's process-wide log callback on the render thread. Worker
       progress is recorded through the serialized boot logger above. */
    lp_boot_log("WORKER: initializing checked HTTPS modules");
    result = anilist_network_init();
    if (result == 0) {
        lp_boot_log("WORKER: fetching catalog JSON");
        result = anilist_fetch_catalog(data->response, sizeof(data->response),
                                       &response_size);
    }
    if (result == 0) {
        lp_boot_log("WORKER: parsing catalog JSON");
        result = anilist_parse_catalog(
            data->response, response_size,
            data->trending, ANILIST_INITIAL_RESULT_CAP, &parsed_count,
            data->seasonal, ANILIST_SEASONAL_CAP, &season_count,
            data->schedule, ANILIST_SCHEDULE_CAP, &schedule_count);
    }
    if (SDL_LockMutex(anilist_mutex) != 0) {
        lp_boot_log("WORKER: failed to lock catalog mutex after parse");
        free(data);
        return 0;
    }
    if (result == 0) {
        memcpy(anilist_items, data->trending, sizeof(data->trending));
        memcpy(seasonal_items, data->seasonal, sizeof(data->seasonal));
        memcpy(airing_items, data->schedule, sizeof(data->schedule));
        anilist_count = parsed_count;
        seasonal_count = season_count;
        airing_count = schedule_count;
    }
    anilist_error = result;
    ++anilist_revision;
    SDL_UnlockMutex(anilist_mutex);
    /* Worker threads must not invoke SDL logging: its process-wide output
       callback is shared with the render thread. */
    lp_boot_log("WORKER: catalog state published");

    /* Do not download every poster during startup. The catalog is already
       published, and draw_cached_cover() requests a poster only when its slot
       is actually needed. update_focused_banner() independently fetches the
       focused title's banner. This avoids a burst of up to 49 sequential HTTPS
       requests immediately after the first frame, reducing startup network and
       memory pressure while preserving RAM-only artwork handling. */

    if (SDL_LockMutex(anilist_mutex) != 0) {
        lp_boot_log("WORKER: failed to lock catalog mutex at completion");
        free(data);
        return 0;
    }
    anilist_loading = 0;
    ++anilist_revision;
    SDL_UnlockMutex(anilist_mutex);
    free(data);
    lp_boot_log("WORKER: finished");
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
        cover_slots[i].last_used = 0;
        cover_slots[i].retry_after = 0;
        cover_slots[i].reload_pending = 0;
    }
    cover_texture_clock = 0;
}

/* Called while draw_ui owns anilist_mutex, so the worker cannot replace
   this slot during decode or texture presentation. All texture creation and
   eviction stays on the SDL render thread. */
static void draw_cached_cover(SDL_Renderer *renderer, size_t index,
                               int x, int y, int width, int height) {
    SDL_Rect destination;
    if (!renderer || width <= 0 || height <= 0 ||
        index >= sizeof(cover_slots) / sizeof(cover_slots[0]))
        return;
    destination = (SDL_Rect){x, y, width, height};
    if (!cover_slots[index].texture && !cover_slots[index].bytes &&
        index < ANILIST_HERO_SLOT)
        request_cover_reload(index);
    if (!cover_slots[index].texture && cover_slots[index].bytes &&
        cover_decode_budget > 0) {
        char crumb[112];
        SDL_Texture *created;
        size_t texture_count = 0;
        CoverSlot *oldest = NULL;
        for (size_t i = 0; i < ANILIST_HERO_SLOT + 1; ++i) {
            if (!cover_slots[i].texture) continue;
            ++texture_count;
            /* Preserve the focused hero banner; poster slots can reload. */
            if (i != index && i != ANILIST_HERO_SLOT &&
                (!oldest || (int32_t)(cover_slots[i].last_used -
                                      oldest->last_used) < 0))
                oldest = &cover_slots[i];
        }
        if (texture_count >= LP_COVER_TEXTURE_CAPACITY && oldest) {
            SDL_DestroyTexture(oldest->texture);
            oldest->texture = NULL;
            oldest->last_used = 0;
        }
        snprintf(crumb, sizeof(crumb), "RENDER: decode slot=%u bytes=%u begin",
                 (unsigned int)index, (unsigned int)cover_slots[index].length);
        lp_boot_log(crumb);
        --cover_decode_budget;
        created = lp_image_texture_from_memory(
            renderer, cover_slots[index].bytes, cover_slots[index].length,
            index == ANILIST_HERO_SLOT ? 1920 : 1024, 1536);
        cover_slots[index].texture = created;
        free(cover_slots[index].bytes);
        cover_slots[index].bytes = NULL;
        cover_slots[index].length = 0;
        if (created) cover_slots[index].last_used = ++cover_texture_clock;
        ++anilist_revision;
        snprintf(crumb, sizeof(crumb), "RENDER: texture slot=%u %s",
                 (unsigned int)index, created ? "created" : "FAILED");
        lp_boot_log(crumb);
        if (!created) {
            /* Avoid refetching a bad/unsupported image on every render frame. */
            cover_slots[index].retry_after = SDL_GetTicks() + 5000;
            SDL_Log("LunaPulse: artwork slot %u failed: %s",
                    (unsigned int)index, SDL_GetError());
        }
    }
    if (cover_slots[index].texture) {
        cover_slots[index].last_used = ++cover_texture_clock;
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
            (void)render_copy_clipped(renderer, cover_slots[index].texture,
                                      &source, &destination);
        }
    }
}

typedef struct {
    char response[ANILIST_RESPONSE_CAP];
    AnilistMedia items[ANILIST_INITIAL_RESULT_CAP];
} TrendingPageData;

static int trending_page_worker(void *opaque)
{
    TrendingPageData *data = (TrendingPageData *)opaque;
    size_t response_size = 0, parsed_count = 0;
    size_t added_indices[ANILIST_INITIAL_RESULT_CAP];
    size_t added_source_indices[ANILIST_INITIAL_RESULT_CAP];
    size_t added_count = 0;
    int page;
    if (SDL_LockMutex(anilist_mutex) == 0) {
        page = trending_page_next;
        SDL_UnlockMutex(anilist_mutex);
    } else {
        page = 0;
    }
    int result = -1;

    if (data) {
        result = anilist_fetch_trending_page(page, data->response,
                                             sizeof(data->response),
                                             &response_size);
        if (result == 0)
            result = anilist_parse_trending(data->response, response_size,
                                            data->items,
                                            ANILIST_INITIAL_RESULT_CAP,
                                            &parsed_count);
    }

    if (result == 0 && SDL_LockMutex(anilist_mutex) == 0) {
        for (size_t i = 0; i < parsed_count &&
             anilist_count < ANILIST_RESULT_CAP; ++i) {
            int duplicate = 0;
            if (data->items[i].id <= 0) continue;
            for (size_t j = 0; j < anilist_count; ++j) {
                if (anilist_items[j].id == data->items[i].id) {
                    duplicate = 1;
                    break;
                }
            }
            if (!duplicate) {
                size_t destination = anilist_count++;
                anilist_items[destination] = data->items[i];
                added_indices[added_count] = destination;
                added_source_indices[added_count] = i;
                ++added_count;
            }
        }
        trending_page_next = page + 1;
        if (parsed_count < ANILIST_INITIAL_RESULT_CAP ||
            anilist_count >= ANILIST_RESULT_CAP)
            trending_page_exhausted = 1;
        trending_page_error = 0;
        trending_page_retry_after = 0;
        ++anilist_revision;
        SDL_UnlockMutex(anilist_mutex);
    } else {
        if (result == 0) result = -1;
        if (SDL_LockMutex(anilist_mutex) == 0) {
            trending_page_error = result;
            /* A failed request is not proof that AniList has no more pages.
               Keep pagination retryable, but back off to avoid per-frame loops. */
            trending_page_exhausted = 0;
            trending_page_retry_after = SDL_GetTicks() + 5000;
            SDL_UnlockMutex(anilist_mutex);
        }
    }

    if (result == 0 && data) {
        for (size_t i = 0; i < added_count; ++i) {
            size_t index = added_indices[i];
            (void)publish_media_cover(&data->items[added_source_indices[i]],
                                      index, "TRENDING_PAGE",
                                      index, LP_COVER_MAX_BYTES);
        }
    }

    if (SDL_LockMutex(anilist_mutex) == 0) {
        trending_page_loading = 0;
        ++anilist_revision;
        SDL_UnlockMutex(anilist_mutex);
    }
    free(data);
    return result;
}

static void maybe_request_trending_page(void)
{
    int should_start = 0, loading = 0, exhausted = 0;
    Uint32 retry_after = 0;
    size_t count = 0;
    if (selected_nav != 1 || scene != LP_SCENE_MAIN || !anilist_mutex)
        return;

    if (trending_page_thread) {
        if (SDL_LockMutex(anilist_mutex) == 0) {
            loading = trending_page_loading;
            SDL_UnlockMutex(anilist_mutex);
        }
        if (!loading) {
            SDL_WaitThread(trending_page_thread, NULL);
            trending_page_thread = NULL;
        }
    }

    if (SDL_LockMutex(anilist_mutex) != 0) return;
    count = anilist_count;
    loading = trending_page_loading || anilist_loading;
    exhausted = trending_page_exhausted;
    retry_after = trending_page_retry_after;
    if (!loading && !exhausted &&
        (retry_after == 0 || (Sint32)(SDL_GetTicks() - retry_after) >= 0) &&
        count >= ANILIST_INITIAL_RESULT_CAP &&
        count < ANILIST_RESULT_CAP && selected_item >= 0 &&
        (size_t)selected_item < count &&
        (size_t)selected_item + 8 >= count) {
        trending_page_loading = 1;
        trending_page_error = 0;
        should_start = 1;
    }
    SDL_UnlockMutex(anilist_mutex);
    if (!should_start) return;

    {
        TrendingPageData *data = (TrendingPageData *)calloc(1, sizeof(*data));
        if (!data) {
            if (SDL_LockMutex(anilist_mutex) == 0) {
                trending_page_loading = 0;
                trending_page_error = -201;
                trending_page_retry_after = SDL_GetTicks() + 5000;
                SDL_UnlockMutex(anilist_mutex);
            }
            return;
        }
        trending_page_thread = SDL_CreateThread(trending_page_worker,
                                                "LunaPulseTrendingPage", data);
        if (!trending_page_thread) {
            free(data);
            if (SDL_LockMutex(anilist_mutex) == 0) {
                trending_page_loading = 0;
                trending_page_error = -200;
                trending_page_retry_after = SDL_GetTicks() + 5000;
                SDL_UnlockMutex(anilist_mutex);
            }
        }
    }
}

static void request_anilist_refresh(void) {
    int already_loading;
    if (!anilist_enabled || !anilist_mutex) return;

    if (SDL_LockMutex(anilist_mutex) != 0) {
        lp_boot_log("REFRESH: catalog mutex lock failed; refresh skipped");
        return;
    }
    already_loading = anilist_loading || trending_page_loading;
    if (!already_loading) {
        anilist_loading = 1;
        anilist_error = 0;
    }
    SDL_UnlockMutex(anilist_mutex);
    if (already_loading) return;

    /* Reap a completed worker before replacing its handle. Keeping ownership
       lets shutdown join the worker before SDL synchronization is destroyed. */
    if (trending_page_thread) {
        SDL_WaitThread(trending_page_thread, NULL);
        trending_page_thread = NULL;
    }
    if (anilist_thread) {
        SDL_WaitThread(anilist_thread, NULL);
        anilist_thread = NULL;
    }
    if (trending_page_thread) {
        SDL_WaitThread(trending_page_thread, NULL);
        trending_page_thread = NULL;
    }
    /* The focused-banner worker can still publish into the hero RAM slot.
       Join it before clearing that slot or starting a fresh catalog load. */
    if (banner_thread) {
        SDL_WaitThread(banner_thread, NULL);
        banner_thread = NULL;
    }
    if (cover_reload_thread) {
        SDL_WaitThread(cover_reload_thread, NULL);
        cover_reload_thread = NULL;
        cover_reload_loading = 0;
    }
    /* Catalog indices are invalid as soon as the old snapshot is cleared.
       Reset UI selection/scroll state on the main thread before publishing the
       replacement catalog, so a shorter refresh cannot leave focus out of range. */
    selected_item = 0;
    home_focus_zone = 0;
    home_scroll_y = 0;
    browse_scroll_y = 0;
    profile_library_focus = 0;
    profile_watchlist_offset = 0;

    if (SDL_LockMutex(anilist_mutex) == 0) {
        trending_page_next = 2;
        trending_page_exhausted = 0;
        trending_page_error = 0;
        trending_page_retry_after = 0;
        banner_loading = 0;
        banner_requested_id = -1;
        banner_display_id = -1;
        banner_retry_after = 0;
        anilist_count = 0;
        seasonal_count = 0;
        airing_count = 0;
        SDL_UnlockMutex(anilist_mutex);
    }
    clear_cover_cache();

    anilist_thread = SDL_CreateThread(anilist_worker, "LunaPulseAniList", NULL);
    if (!anilist_thread) {
        if (SDL_LockMutex(anilist_mutex) == 0) {
            anilist_loading = 0;
            anilist_error = -200;
            ++anilist_revision;
            SDL_UnlockMutex(anilist_mutex);
        } else {
            lp_boot_log("REFRESH: mutex lock failed while reporting worker creation failure");
        }
        SDL_Log("LunaPulse: could not start AniList worker: %s", SDL_GetError());
    }
}

static void move_content_grid(int dx, int dy) {
    int count = content_item_count();
    if (selected_nav == 4) {
        if (profile_library_focus) {
            if (count <= 3 || dy == 0) return;
            if (selected_item < 3 || selected_item >= count) selected_item = 3;
            selected_item += dy;
            if (selected_item < 3) selected_item = count - 1;
            if (selected_item >= count) selected_item = 3;
            if (selected_item - 3 < profile_watchlist_offset)
                profile_watchlist_offset = selected_item - 3;
            if (selected_item - 3 >= profile_watchlist_offset + 6)
                profile_watchlist_offset = selected_item - 8;
        } else {
            if (dy == 0) return;
            selected_item += dy;
            if (selected_item < 0) selected_item = 2;
            if (selected_item > 2) selected_item = 0;
        }
        return;
    }
    int columns = selected_nav == 0 || selected_nav == 1 ? 6 : 1;
    int rows = (count + columns - 1) / columns;
    int column, row, next_column, next_row, next_item;

    /* Browse selection stores catalog indices, but search lays out only
       matching cards. Navigate that filtered list so hidden titles cannot
       consume controller moves or leave the focus outline off-screen. */
    if (selected_nav == 1 && (!browse_search_query_is_empty(search_query) || browse_media_type_filter != 0 || browse_genre_filter >= 0 || browse_year_filter >= 0 || browse_sort_mode != 0) && anilist_mutex) {
        int filtered[ANILIST_BROWSE_CAP];
        int filtered_count = 0;
        int current = -1;
        if (SDL_LockMutex(anilist_mutex) == 0) {
            size_t total = anilist_count + seasonal_count;
            if (total > ANILIST_BROWSE_CAP)
                total = ANILIST_BROWSE_CAP;
            for (size_t i = 0; i < total; ++i) {
                const AnilistMedia *media = browse_media_at((int)i);
                if (browse_media_matches_filters(media, search_query))
                    filtered[filtered_count++] = (int)i;
            }
            browse_sort_indices(filtered, filtered_count);
            for (int i = 0; i < filtered_count; ++i)
                if (filtered[i] == selected_item) { current = i; break; }
            SDL_UnlockMutex(anilist_mutex);
        } else {
            return;
        }
        if (filtered_count <= 0 || (dx == 0 && dy == 0)) return;
        if (current < 0) current = 0;
        rows = (filtered_count + columns - 1) / columns;
        column = current % columns;
        row = current / columns;
        next_column = column + dx;
        next_row = row + dy;
        if (next_column < 0) next_column = columns - 1;
        if (next_column >= columns) next_column = 0;
        if (next_row < 0) next_row = rows - 1;
        if (next_row >= rows) next_row = 0;
        next_item = next_row * columns + next_column;
        if (next_item >= filtered_count) next_item = filtered_count - 1;
        selected_item = filtered[next_item];
        return;
    }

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
        direction_repeat_at = now + 320;
        return direction;
    }
    if ((int32_t)(now - direction_repeat_at) >= 0) {
        direction_repeat_at = now + 160;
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


static void draw_rounded_rect(SDL_Renderer *r, int x, int y, int w, int h,
                              Uint8 red, Uint8 green, Uint8 blue, int radius) {
    rounded_fill(r, x, y, w, h, red, green, blue, radius);
}

static void draw_rounded_outline(SDL_Renderer *r, int x, int y, int w, int h,
                                 Uint8 red, Uint8 green, Uint8 blue,
                                 int radius, int thickness) {
    if (!r || w < 2 || h < 2) return;
    if (radius < 1) radius = 1;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;
    if (thickness < 1) thickness = 1;
    if (thickness > radius) thickness = radius;
    SDL_SetRenderDrawColor(r, red, green, blue, 255);
    for (int t = 0; t < thickness; ++t) {
        int rr = radius - t;
        int left = x + t, right = x + w - 1 - t;
        int top = y + t, bottom = y + h - 1 - t;
        int centers_x[4] = {left + rr, right - rr, right - rr, left + rr};
        int centers_y[4] = {top + rr, top + rr, bottom - rr, bottom - rr};
        static const int arc_start[4] = {180, 270, 0, 90};
        SDL_RenderDrawLine(r, left + rr, top, right - rr, top);
        SDL_RenderDrawLine(r, left + rr, bottom, right - rr, bottom);
        SDL_RenderDrawLine(r, left, top + rr, left, bottom - rr);
        SDL_RenderDrawLine(r, right, top + rr, right, bottom - rr);
        for (int corner = 0; corner < 4; ++corner) {
            for (int angle_step = 0; angle_step <= 90; angle_step += 3) {
                float angle = (float)(arc_start[corner] + angle_step) *
                              3.14159265f / 180.0f;
                int px = centers_x[corner] +
                         (int)lroundf((float)rr * cosf(angle));
                int py = centers_y[corner] +
                         (int)lroundf((float)rr * sinf(angle));
                SDL_RenderDrawPoint(r, px, py);
            }
        }
    }
}

static void draw_text_px(SDL_Renderer *r, int x, int y, const char *value,
                         int pixels, Uint8 red, Uint8 green, Uint8 blue) {
    if (!r || !value || pixels <= 0) return;
    (void)lp_font_draw(r, x, y, value, pixels, red, green, blue);
}

/* Draw synopsis text as bounded, word-wrapped lines. This keeps long AniList
   descriptions inside the TV-safe content area without relying on SDL_ttf
   line-breaking behavior. */
static void draw_wrapped_text_px(SDL_Renderer *r, int x, int y,
                                 const char *value, int pixels,
                                 int max_chars, int max_lines,
                                 Uint8 red, Uint8 green, Uint8 blue)
{
    char line[192];
    const char *cursor = value;
    int line_number = 0;

    if (!r || !value || pixels <= 0 || max_chars < 8 || max_lines <= 0)
        return;
    if (max_chars >= (int)sizeof(line)) max_chars = (int)sizeof(line) - 1;

    while (*cursor && line_number < max_lines) {
        size_t used = 0;
        const char *last_space = NULL;
        while (cursor[used] && cursor[used] != '\n' &&
               used < (size_t)max_chars) {
            if (cursor[used] == ' ') last_space = cursor + used;
            ++used;
        }
        /* max_chars is a byte bound, but AniList descriptions are UTF-8.
           If the limit lands inside a multibyte sequence, move the boundary
           back to its leading byte so the font's UTF-8 sanitizer sees a
           complete character rather than a broken fragment. */
        while (used > 0 && cursor[used] &&
               ((unsigned char)cursor[used] & 0xC0u) == 0x80u)
            --used;
        if (cursor[used] && cursor[used] != '\n' && used == (size_t)max_chars &&
            last_space && last_space > cursor)
            used = (size_t)(last_space - cursor);
        if (used == 0 && *cursor != '\n') {
            used = 1;
        }
        memcpy(line, cursor, used);
        line[used] = '\0';
        draw_text_px(r, x, y + line_number * (pixels + 8), line,
                     pixels, red, green, blue);
        ++line_number;
        cursor += used;
        while (*cursor == ' ') ++cursor;
        if (*cursor == '\n') ++cursor;
    }
}

static size_t cover_slot_for_media(int media_id);

/* Resolve saved IDs against loaded catalogs and copy under the catalog lock. */
static int watchlist_find_media_locked(int media_id, AnilistMedia *out,
                                       size_t *cover_slot) {
    for (size_t i = 0; i < anilist_count; ++i) {
        if (anilist_items[i].id == media_id) {
            if (out) *out = anilist_items[i];
            if (cover_slot) *cover_slot = i;
            return 1;
        }
    }
    for (size_t i = 0; i < seasonal_count; ++i) {
        if (seasonal_items[i].id == media_id) {
            if (out) *out = seasonal_items[i];
            if (cover_slot) *cover_slot = ANILIST_RESULT_CAP + i;
            return 1;
        }
    }
    for (size_t i = 0; i < airing_count; ++i) {
        if (airing_items[i].media.id == media_id) {
            if (out) *out = airing_items[i].media;
            if (cover_slot) *cover_slot = cover_slot_for_media(media_id);
            return 1;
        }
    }
    return 0;
}

static int watchlist_loaded_count(void) {
    int count = 0;
    if (!anilist_mutex || SDL_LockMutex(anilist_mutex) != 0) return 0;
    for (uint32_t i = 0; i < watchlist_ids_count; ++i)
        if (watchlist_find_media_locked(watchlist_ids[i], NULL, NULL)) ++count;
    SDL_UnlockMutex(anilist_mutex);
    return count;
}

static int copy_watchlist_media_at(int visible_index, AnilistMedia *out,
                                   size_t *cover_slot) {
    int visible = 0, found = 0;
    if (cover_slot) *cover_slot = ANILIST_HERO_SLOT;
    if (visible_index < 0 || !out || !anilist_mutex ||
        SDL_LockMutex(anilist_mutex) != 0) return 0;
    for (uint32_t i = 0; i < watchlist_ids_count; ++i) {
        AnilistMedia candidate;
        size_t slot = ANILIST_HERO_SLOT;
        if (!watchlist_find_media_locked(watchlist_ids[i], &candidate, &slot))
            continue;
        if (visible++ == visible_index) {
            *out = candidate;
            if (cover_slot) *cover_slot = slot;
            found = 1;
            break;
        }
    }
    SDL_UnlockMutex(anilist_mutex);
    return found;
}

static int copy_selected_media(AnilistMedia *out, size_t *cover_slot)
{
    int found = 0;
    if (cover_slot) *cover_slot = ANILIST_HERO_SLOT;
    if (selected_nav == 4 && selected_item >= 3)
        return copy_watchlist_media_at(selected_item - 3, out, cover_slot);
    if (!out || !anilist_mutex) return 0;
    if (SDL_LockMutex(anilist_mutex) != 0) return 0;

    if (selected_nav == 2 && selected_item >= 0 &&
        (size_t)selected_item < airing_count) {
        *out = airing_items[selected_item].media;
        if (cover_slot) *cover_slot = cover_slot_for_media(out->id);
        found = 1;
    } else if ((selected_nav == 0 && home_focus_zone == 4 &&
                selected_item >= 0 && (size_t)selected_item < seasonal_count) ||
               (selected_nav == 1 && selected_item >= 0 &&
                (size_t)selected_item >= anilist_count &&
                (size_t)selected_item - anilist_count < seasonal_count)) {
        size_t seasonal_index = selected_nav == 1
            ? (size_t)selected_item - anilist_count : (size_t)selected_item;
        *out = seasonal_items[seasonal_index];
        if (cover_slot) *cover_slot = ANILIST_RESULT_CAP + seasonal_index;
        found = 1;
    } else if (selected_item >= 0 &&
               (size_t)selected_item < anilist_count) {
        *out = anilist_items[selected_item];
        if (cover_slot) *cover_slot = (size_t)selected_item;
        found = 1;
    }

    SDL_UnlockMutex(anilist_mutex);
    return found;
}

static void draw_pill(SDL_Renderer *r, int x, int y, int w, int h,
                      Uint8 red, Uint8 green, Uint8 blue) {
    draw_rounded_rect(r, x, y, w, h, red, green, blue, h / 2);
}

static void toggle_setting(int index, int direction) {
    int step = direction < 0 ? -1 : 1;
    switch (index) {
        case 0: autoplay_enabled = !autoplay_enabled; break;
        case 1: skip_intro_enabled = !skip_intro_enabled; break;
        case 2: hdr_enabled = !hdr_enabled; break;
        case 3: notifications_enabled = !notifications_enabled; break;
        case 4: anilist_enabled = !anilist_enabled; if (anilist_enabled) request_anilist_refresh(); break;
        case 5: accent_color_index = (accent_color_index + step + 6) % 6; apply_theme_colors(); break;
        case 6: background_theme_index = (background_theme_index + step + 4) % 4; apply_theme_colors(); break;
        case 7:
            snprintf(manifest_original, sizeof(manifest_original), "%s", manifest_url);
            manifest_key_index = 46; manifest_validation_error = 0;
            manifest_editing = 1; SDL_StartTextInput(); break;
        case 8:
            /* request_anilist_refresh joins artwork workers before clearing
               their RAM handoff slots; clearing here would race a reload. */
            clear_panel_cache();
            request_anilist_refresh();
            break;
        case 9: show_fps_counter = !show_fps_counter; break;
        case 10: autoplay_threshold += step; if (autoplay_threshold < 85) autoplay_threshold = 85; if (autoplay_threshold > 99) autoplay_threshold = 99; break;
        case 11: layout_mode = (layout_mode + step + 3) % 3; break;
        case 12: stream_link_enabled = !stream_link_enabled; break;
        case 13: player_overlay_enabled = !player_overlay_enabled; break;
        case 14: chapter_markers_enabled = !chapter_markers_enabled; break;
        case 15: subtitles_enabled = !subtitles_enabled; break;
        case 16: audio_language_index = (audio_language_index + step + 4) % 4; break;
        case 17: subtitle_language_index = (subtitle_language_index + step + 4) % 4; break;
        case 18: active_profile = (active_profile + step + 3) % 3; break;
        default: return;
    }
    if (index != 7) save_config();
}

static const char manifest_keyboard[] =
    "1234567890abcdefghijklmnopqrstuvwxyz:/._-?&=#";

static void finish_manifest_edit(void) {
    if (strncmp(manifest_url, "https://", 8) != 0 &&
        strncmp(manifest_url, "http://", 7) != 0) {
        manifest_validation_error = 1;
        SDL_Log("LunaPulse: custom manifest URL must use HTTP or HTTPS");
        return;
    }
    manifest_validation_error = 0;
    manifest_editing = 0;
    SDL_StopTextInput();
    save_config();
}

static void append_manifest_key(void) {
    size_t used = strlen(manifest_url);
    if (manifest_key_index < (int)strlen(manifest_keyboard)) {
        if (used + 1 < sizeof(manifest_url)) {
            manifest_url[used] = manifest_keyboard[manifest_key_index];
            manifest_url[used + 1] = '\0';
        }
    } else if (manifest_key_index == 45) {
        if (used) manifest_url[used - 1] = '\0';
    } else if (manifest_key_index == 46) {
        finish_manifest_edit();
        return;
    } else if (manifest_key_index == 47) {
        snprintf(manifest_url, sizeof(manifest_url), "%s", manifest_original);
        manifest_editing = 0;
        SDL_StopTextInput();
        return;
    }
    manifest_validation_error = 0;
}

static void move_manifest_focus(int direction, int vertical) {
    int row, column;
    if (manifest_key_index >= 45) {
        column = manifest_key_index - 45;
        if (vertical) {
            if (direction < 0)
                manifest_key_index = 40 + (column > 4 ? 4 : column);
        } else {
            column += direction;
            if (column < 0) column = 0;
            if (column > 2) column = 2;
            manifest_key_index = 45 + column;
        }
        return;
    }

    row = manifest_key_index / 10;
    column = manifest_key_index % 10;
    if (vertical) {
        row += direction;
        if (row < 0) row = 0;
        if (row > 5) row = 5;
        if (row == 5) {
            if (column > 2) column = 2;
            manifest_key_index = 45 + column;
        } else {
            if (row == 4 && column > 4) column = 4;
            manifest_key_index = row * 10 + column;
        }
    } else {
        column += direction;
        if (column < 0) column = 0;
        if (column > (row == 4 ? 4 : 9))
            column = row == 4 ? 4 : 9;
        manifest_key_index = row * 10 + column;
    }
}


static void draw_profile_picker(SDL_Renderer *renderer) {
    static const int card_x[] = {300, 780, 1260};
    static const Uint8 avatar_colors[3][3] = {
        {0, 168, 255}, {139, 92, 246}, {35, 43, 56}
    };

    fill(renderer, 0, 0, SCREEN_W, SCREEN_H, background_r, background_g, background_b);
    lp_boot_log("DRAW_UI: background painted");

    /* Quiet branded header and centered profile-selection hierarchy. */
    draw_brand_mark(renderer, 884, 82);
    draw_text_px(renderer, 930, 91, "LunaPulse", 22, 210, 220, 235);
    draw_text_px(renderer, 787, 218, "Who's watching?", 42, 246, 248, 252);
    draw_text_px(renderer, 821, 280, "Choose a profile to continue", 18, 145, 158, 178);

    for (int i = 0; i < 3; ++i) {
        int x = card_x[i];
        int focused = selected_item == i;
        int center_x = x + 180;
        int center_y = 488;
        Uint8 red = avatar_colors[i][0];
        Uint8 green = avatar_colors[i][1];
        Uint8 blue = avatar_colors[i][2];

        draw_rounded_rect(renderer, x, 354, 360, 380,
                          focused ? 25 : 18,
                          focused ? 31 : 24,
                          focused ? 43 : 33, 255);
        if (focused) {
            draw_rounded_outline(renderer, x - 5, 349, 370, 390,
                                 accent_r, accent_g, accent_b, 30, 3);
            draw_rounded_outline(renderer, x - 10, 344, 380, 400,
                                 accent_r, accent_g, accent_b, 10, 1);
        }

        /* Large circular avatars; the create tile uses a clear plus mark. */
        draw_filled_circle(renderer, center_x, center_y, 82, red, green, blue, 255);
        if (i == 2) {
            draw_filled_circle(renderer, center_x, center_y, 70, 20, 27, 38, 255);
            draw_rounded_rect(renderer, center_x - 5, center_y - 30, 10, 60,
                              225, 235, 248, 255);
            draw_rounded_rect(renderer, center_x - 30, center_y - 5, 60, 10,
                              225, 235, 248, 255);
        } else {
            draw_avatar_icon(renderer, center_x, center_y);
        }

        draw_text_px(renderer, center_x - (int)(strlen(profile_names[i]) * 14 / 2), 608, profile_names[i], 25,
                     focused ? 250 : 220, focused ? 252 : 226,
                     focused ? 255 : 237);
        draw_text_px(renderer, center_x - (int)(strlen(i == 2 ? "CREATE PROFILE" : (i == active_profile ? "CURRENT PROFILE" : "SELECT PROFILE")) * 8 / 2), 654,
                     i == 2 ? "CREATE PROFILE" :
                     (i == active_profile ? "CURRENT PROFILE" : "SELECT PROFILE"),
                     14, i == active_profile && i != 2 ? accent_r : 145,
                     i == active_profile && i != 2 ? accent_g : 158,
                     i == active_profile && i != 2 ? accent_b : 178);
    }

    draw_rounded_rect(renderer, 790, 826, 340, 58, 18, 24, 33, 255);
    draw_rounded_outline(renderer, 790, 826, 340, 58, 54, 64, 80, 255, 1);
    draw_text_px(renderer, 902, 846, "MANAGE PROFILES", 15, 194, 205, 220);
    draw_text_px(renderer, 742, 966, "LEFT / RIGHT  SELECT       X  CONTINUE       O  BACK",
                 15, 145, 158, 178);
}

static void draw_settings(SDL_Renderer *renderer) {
    static const char *categories[] = {
        "ACCOUNT & PROFILE", "APPEARANCE", "LAYOUT & DISCOVERY",
        "PLAYBACK & UP NEXT", "PLAYER INTERFACE", "AUDIO & SUBTITLES"
    };
    static const char *descriptions[] = {
        "Profiles and AniList account data", "Theme, color and display",
        "Catalog layout and artwork cache", "Episode behavior and timing",
        "On-screen player preferences", "Language and subtitle defaults"
    };
    static const char *language_names[] = {"Auto", "English", "Japanese", "Spanish"};
    static const char *layout_names[] = {"Poster grid", "Compact rows", "Wide cards"};
    static const int category_items[6][4] = {
        {18, 4, 3, -1}, {5, 6, 2, 9}, {11, 7, 8, -1},
        {0, 1, 10, -1}, {12, 13, 14, -1}, {15, 16, 17, -1}
    };
    static const char *setting_labels[19] = {
        "Autoplay next episode", "Skip opening intros", "HDR preference (SDR output)",
        "Episode notifications", "AniList metadata", "Accent color", "Background theme",
        "Custom manifest URL", "Clear cached artwork", "Show FPS counter",
        "Autoplay threshold", "Home layout", "Stream link preference",
        "Player overlays", "Chapter markers", "Subtitles enabled",
        "Preferred audio language", "Preferred subtitle language", "Active profile"
    };
    static const char *profile_names_local[] = {"Alex", "Guest", "New Profile"};
    int count = 0;
    const int *items = category_items[settings_category];
    while (count < 4 && items[count] >= 0) ++count;

    fill(renderer, 0, 0, SCREEN_W, SCREEN_H, background_r, background_g, background_b);
    draw_text_px(renderer, 64, 54, "Settings", 44, 242, 246, 252);
    draw_text_px(renderer, 64, 112, "Make LunaPulse feel like yours.", 22, 150, 163, 180);

    draw_rounded_rect(renderer, 64, 174, 520, 744, 18, 20, 27, 255);
    draw_text_px(renderer, 100, 210, "PREFERENCES  |  L1 / R1 TO SWITCH", 18, accent_r, accent_g, accent_b);
    for (int i = 0; i < 6; ++i) {
        int y = 264 + i * 94;
        int selected = i == settings_category;
        if (selected) {
            draw_rounded_rect(renderer, 88, y - 14, 472, 76, 12, 29, 48, 255);
            draw_rounded_outline(renderer, 88, y - 14, 472, 76,
                                 accent_r, accent_g, accent_b, 220, 2);
        }
        draw_text_px(renderer, 116, y, categories[i], 18,
                     selected ? 245 : 174, selected ? 248 : 185,
                     selected ? 255 : 199);
        draw_text_px(renderer, 116, y + 30, descriptions[i], 15, 132, 148, 166);
    }

    draw_rounded_rect(renderer, 610, 174, 1246, 744, 18, 20, 27, 255);
    draw_text_px(renderer, 654, 206, categories[settings_category], 20,
                 accent_r, accent_g, accent_b);
    draw_text_px(renderer, 654, 246,
                 "UP / DOWN selects   LEFT / RIGHT changes   X confirms",
                 17, 145, 158, 178);

    for (int row = 0; row < count; ++row) {
        int id = items[row];
        int y = 328 + row * 116;
        char value[128] = "";
        int is_toggle = 0, enabled = 0;
        switch (id) {
            case 0: enabled = autoplay_enabled; is_toggle = 1; break;
            case 1: enabled = skip_intro_enabled; is_toggle = 1; break;
            case 2: enabled = hdr_enabled; is_toggle = 1; break;
            case 3: enabled = notifications_enabled; is_toggle = 1; break;
            case 4: enabled = anilist_enabled; is_toggle = 1; break;
            case 5: snprintf(value, sizeof(value), "%s", accent_color_names[accent_color_index]); break;
            case 6: snprintf(value, sizeof(value), "%s", background_theme_names[background_theme_index]); break;
            case 7: snprintf(value, sizeof(value), "%.96s", manifest_url); break;
            case 8: snprintf(value, sizeof(value), "CLEAR CACHE"); break;
            case 9: enabled = show_fps_counter; is_toggle = 1; break;
            case 10: snprintf(value, sizeof(value), "%d%%", autoplay_threshold); break;
            case 11: snprintf(value, sizeof(value), "%s", layout_names[layout_mode]); break;
            case 12: enabled = stream_link_enabled; is_toggle = 1; break;
            case 13: enabled = player_overlay_enabled; is_toggle = 1; break;
            case 14: enabled = chapter_markers_enabled; is_toggle = 1; break;
            case 15: enabled = subtitles_enabled; is_toggle = 1; break;
            case 16: snprintf(value, sizeof(value), "%s", language_names[audio_language_index]); break;
            case 17: snprintf(value, sizeof(value), "%s", language_names[subtitle_language_index]); break;
            case 18: snprintf(value, sizeof(value), "%s", profile_names_local[active_profile]); break;
            default: break;
        }
        if (row == settings_focus) {
            draw_rounded_rect(renderer, 638, y - 12, 1188, 76, 9, 29, 48, 255);
            draw_rounded_outline(renderer, 638, y - 12, 1188, 76,
                                 accent_r, accent_g, accent_b, 210, 2);
        }
        draw_text_px(renderer, 670, y, setting_labels[id], 21, 230, 235, 243);
        if (is_toggle) {
            draw_pill(renderer, 1640, y - 5, 92, 30,
                      enabled ? 0 : 40, enabled ? 91 : 48,
                      enabled ? 128 : 60);
            draw_text_px(renderer, 1660, y + 2, enabled ? "ON" : "OFF", 16,
                         enabled ? 242 : 174, enabled ? 249 : 185,
                         enabled ? 255 : 199);
        } else {
            draw_text_px(renderer, 1260, y, value, 19,
                         id == 5 ? accent_r : 220,
                         id == 5 ? accent_g : 228,
                         id == 5 ? accent_b : 239);
            if (id == 7) draw_text_px(renderer, 1690, y + 30,
                                      manifest_editing ? "EDITING" : "EDIT",
                                      13, accent_r, accent_g, accent_b);
        }
        if (id == 18)
            draw_text_px(renderer, 670, y + 34,
                         "Profile selection only; separate profile storage is not yet available.",
                         12, 132, 148, 166);
    }
    draw_text_px(renderer, 100, 874, "Saved on this PS4", 14, 132, 148, 166);
    draw_text_px(renderer, 654, 874,
                 "L1 / R1 CATEGORY     O BACK     Preferences saved automatically",
                 16, 132, 148, 166);

    /* Appearance preview reflects theme and accent changes immediately. */
    if (settings_category == 1) {
        draw_rounded_rect(renderer, 654, 770, 1150, 64,
                          background_r, background_g, background_b, 12);
        draw_pill(renderer, 680, 786, 36, 30, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 734, 788, "LIVE PREVIEW  LunaPulse", 19,
                     242, 246, 252);
    }
    if (manifest_editing) {
        draw_rounded_rect(renderer, 880, 315, 850, 530, background_r, background_g, background_b, 22);
        draw_text_px(renderer, 920, 342, "ON-SCREEN URL KEYBOARD", 17, accent_r, accent_g, accent_b);
        for (int i = 0; i < (int)strlen(manifest_keyboard); ++i) {
            int x = 920 + (i % 10) * 76, y = 390 + (i / 10) * 64;
            if (i == manifest_key_index) {
                draw_rounded_rect(renderer, x - 6, y - 6, 62, 46, 8, 29, 48, 14);
                draw_rounded_outline(renderer, x - 6, y - 6, 62, 46, accent_r, accent_g, accent_b, 14, 2);
            }
            char character[2] = {manifest_keyboard[i], '\0'};
            draw_text_px(renderer, x + 12, y + 6, character, 18, 230, 235, 243);
        }
        static const char *actions[] = {"DEL", "SAVE", "CANCEL"};
        for (int i = 0; i < 3; ++i) {
            int index = 45 + i, x = 920 + i * 230, y = 780;
            if (manifest_key_index == index)
                draw_rounded_outline(renderer, x - 8, y - 8, 190, 48, accent_r, accent_g, accent_b, 20, 2);
            draw_text_px(renderer, x + 20, y + 6, actions[i], 16, 230, 235, 243);
        }
        if (manifest_validation_error)
            draw_text_px(renderer, 920, 820, "URL must begin with http:// or https://", 15, 255, 120, 120);
    }
}


static void activate_update_action(void) {
    LpUpdateSnapshot update;
    lp_updater_get_snapshot(&update);
    if (update.state == LP_UPDATE_AVAILABLE)
        lp_updater_start_install(0);
    else if (update.state == LP_UPDATE_NEEDS_REPLACE_CONFIRMATION)
        lp_updater_start_install(1);
    else if (update.state != LP_UPDATE_CHECKING &&
             update.state != LP_UPDATE_INSTALLING &&
             update.state != LP_UPDATE_INSTALLED)
        lp_updater_check_async();
}

static void draw_update_toast(SDL_Renderer *renderer) {
    LpUpdateSnapshot update;
    lp_updater_get_snapshot(&update);
    if (update.state != LP_UPDATE_AVAILABLE &&
        update.state != LP_UPDATE_NEEDS_REPLACE_CONFIRMATION &&
        update.state != LP_UPDATE_INSTALLING) return;
    draw_rounded_rect(renderer, 1270, 30, 580, 66, 20, 26, 36, 245);
    draw_rounded_outline(renderer, 1270, 30, 580, 66,
                         accent_r, accent_g, accent_b, 225, 2);
    draw_text_px(renderer, 1300, 52,
        update.state == LP_UPDATE_INSTALLING ?
        "LUNAPULSE UPDATE  |  INSTALLING" :
        (update.state == LP_UPDATE_AVAILABLE ?
         "UPDATE AVAILABLE  |  PRESS R3 FOR DETAILS" :
         "UPDATE READY  |  CONFIRM IN NOTIFICATIONS"),
        17, 242, 246, 252);
}

static void draw_notifications(SDL_Renderer *renderer) {
    LpUpdateSnapshot update;
    char status[160];
    draw_rounded_rect(renderer, 1080, 92, 776, 860, background_r, background_g, background_b, 24);
    draw_rounded_outline(renderer, 1080, 92, 776, 860, accent_r, accent_g, accent_b, 24, 2);
    draw_text_px(renderer, 1124, 130, "Notifications", 26, 242, 246, 252);

    lp_updater_get_snapshot(&update);
    draw_rounded_rect(renderer, 1110, 174, 716, 236, 12, 20, 27, 255);
    draw_rounded_outline(renderer, 1110, 174, 716, 236,
                         accent_r, accent_g, accent_b, 100, 1);
    draw_text_px(renderer, 1140, 194, "LUNAPULSE UPDATES", 17,
                 accent_r, accent_g, accent_b);
    switch (update.state) {
        case LP_UPDATE_CHECKING:
            snprintf(status, sizeof(status), "Checking the latest GitHub release...");
            break;
        case LP_UPDATE_CURRENT:
            snprintf(status, sizeof(status), "You're running the latest LunaPulse build.");
            break;
        case LP_UPDATE_AVAILABLE:
            snprintf(status, sizeof(status), "A newer version is available: %.80s",
                     update.release_name);
            break;
        case LP_UPDATE_NEEDS_REPLACE_CONFIRMATION:
            snprintf(status, sizeof(status), "Confirm replacement of the installed LunaPulse app.");
            break;
        case LP_UPDATE_INSTALLING:
            snprintf(status, sizeof(status), "Downloading update: %d%%",
                     update.progress_percent);
            break;
        case LP_UPDATE_INSTALLED:
            snprintf(status, sizeof(status), "Update downloaded. The PS4 is finishing installation.");
            break;
        case LP_UPDATE_ERROR:
            snprintf(status, sizeof(status), "Update failed (0x%08X). Press X to retry.",
                     (unsigned int)update.error_code);
            break;
        default:
            snprintf(status, sizeof(status), "Press X to check for a new version.");
            break;
    }
    draw_text_px(renderer, 1140, 232, status, 18, 230, 235, 243);
    if (update.state == LP_UPDATE_AVAILABLE) {
        draw_wrapped_text_px(renderer, 1140, 268,
                             update.release_notes[0] ? update.release_notes :
                             "A new LunaPulse package is ready.",
                             14, 78, 2, 155, 168, 188);
        draw_text_px(renderer, 1140, 354, "X  UPDATE NOW       O  LATER",
                     16, 242, 246, 252);
    } else if (update.state == LP_UPDATE_NEEDS_REPLACE_CONFIRMATION) {
        draw_wrapped_text_px(renderer, 1140, 270,
            "The PS4 reported that LunaPulse is already installed. Confirming will remove the old app entry and queue the new package. Your /data/LunaPulse settings are kept.",
            14, 78, 3, 220, 190, 150);
        draw_text_px(renderer, 1140, 365, "X  CONFIRM REPLACE       O  CANCEL",
                     15, 242, 246, 252);
    } else if (update.state == LP_UPDATE_INSTALLING) {
        draw_rounded_rect(renderer, 1140, 300, 650, 16, 8, 37, 45, 255);
        draw_rounded_rect(renderer, 1140, 300,
                          650 * update.progress_percent / 100, 16,
                          accent_r, accent_g, accent_b, 255);
        draw_text_px(renderer, 1140, 344,
                     "Keep the PS4 powered on while the update is running.",
                     14, 155, 168, 188);
    } else if (update.state == LP_UPDATE_CURRENT) {
        draw_text_px(renderer, 1140, 286, "No update is needed right now.",
                     15, 155, 168, 188);
        draw_text_px(renderer, 1140, 354, "X  CHECK AGAIN       O  CLOSE",
                     15, 242, 246, 252);
    } else {
        draw_text_px(renderer, 1140, 354, "X  CHECK / RETRY       O  CLOSE",
                     15, 242, 246, 252);
    }

    draw_text_px(renderer, 1124, 446,
                 notifications_enabled ? "UPCOMING ANILIST AIRINGS" : "EPISODE ALERTS PAUSED",
                 16, accent_r, accent_g, accent_b);
    if (!notifications_enabled) {
        draw_text_px(renderer, 1124, 500, "Enable episode notifications in Settings.",
                     16, 174, 185, 199);
    } else if (anilist_mutex) {
        if (SDL_LockMutex(anilist_mutex) != 0) {
            draw_text_px(renderer, 1124, 500, "Schedule is temporarily unavailable.",
                         16, 174, 185, 199);
        } else {
            if (airing_count == 0)
                draw_text_px(renderer, 1124, 500,
                             anilist_loading ? "Loading this week's schedule..." :
                             "No airing entries are available.",
                             16, 174, 185, 199);
            for (size_t i = 0; i < airing_count && i < 5; ++i) {
                char line[160];
                const char *title = airing_items[i].media.english[0] ?
                    airing_items[i].media.english : airing_items[i].media.romaji;
                snprintf(line, sizeof(line), "EP %d  %.96s",
                         airing_items[i].episode, title);
                draw_text_px(renderer, 1124, 500 + (int)i * 70,
                             line, 16, 230, 235, 243);
            }
            SDL_UnlockMutex(anilist_mutex);
        }
    }
    draw_text_px(renderer, 1124, 890, "X  ACTION       O  CLOSE",
                 15, 174, 185, 199);
}

static void draw_player(SDL_Renderer *renderer) {
    fill(renderer, 0, 0, SCREEN_W, SCREEN_H, background_r, background_g, background_b);
    {
        AnilistMedia media;
        size_t slot = ANILIST_HERO_SLOT;
        char heading[192];
        const char *title = copy_selected_media(&media, &slot) ?
            (media.english[0] ? media.english : media.romaji) : "Selected anime";
        snprintf(heading, sizeof(heading), "%.140s  |  EPISODE %d",
                 title, selected_episode_number);
        draw_text_px(renderer, 64, 58, heading, 30, 242, 246, 252);
    }
    draw_rounded_rect(renderer, 64, 138, 1320, 754, 20, 24, 33, 22);
    draw_rounded_rect(renderer, 90, 164, 1268, 702, 4, 6, 9, 20);
    draw_rounded_outline(renderer, 90, 164, 1268, 702, 42, 50, 68, 20, 1);
    draw_filled_circle(renderer, 724, 470, 48, accent_r, accent_g, accent_b, 255);
    draw_text_px(renderer, 684, 460, player_paused ? "PAUSE" : "PLAY",
                 16, background_r, background_g, background_b);
    if (local_video_count > 0)
        draw_text_px(renderer, 160, 656, local_videos[selected_video], 18, 240, 244, 251);
    draw_pill(renderer, 160, 700, 1128, 8, 42, 50, 68);
    draw_pill(renderer, 160, 700, 1128 * player_position / 100, 8, accent_r, accent_g, accent_b);
    draw_text_px(renderer, 160, 730, "EPISODE STREAMING IS NOT AVAILABLE IN THIS BUILD",
                 18, 240, 244, 251);
    draw_text_px(renderer, 160, 770,
                 "Episode selection is active; playback requires a video source.",
                 17, 174, 185, 199);
    draw_rounded_rect(renderer, 1420, 138, 436, 754, 20, 24, 33, 22);
    draw_text_px(renderer, 1460, 182, "LOCAL VIDEO LIBRARY", 17, accent_r, accent_g, accent_b);
    draw_text_px(renderer, 1460, 226, "/data/LunaPulse/videos", 16, 174, 185, 199);
    draw_text_px(renderer, 1460, 254, "USB0 / USB1", 14, 132, 148, 166);
    if (local_video_count == 0) {
        draw_text_px(renderer, 1460, 330, "No MP4 or M4V files found.", 16, 174, 185, 199);
    } else {
        /* Keep the selected entry visible when the library contains more
           than the ten rows that fit in this panel. */
        size_t first_visible = selected_video > 9
            ? (size_t)selected_video - 9 : 0;
        size_t visible_end = first_visible + 10;
        if (visible_end > local_video_count) visible_end = local_video_count;
        for (size_t i = first_visible; i < visible_end; ++i) {
            int y = 320 + (int)(i - first_visible) * 48;
            if ((int)i == selected_video) {
                draw_rounded_rect(renderer, 1440, y - 8, 396, 40, 8, 29, 48, 16);
                draw_rounded_outline(renderer, 1440, y - 8, 396, 40, accent_r, accent_g, accent_b, 16, 2);
            }
            draw_text_px(renderer, 1460, y, local_videos[i], 16, 230, 235, 243);
        }
    }
    draw_text_px(renderer, 64, 946,
                 "UP / DOWN  SELECT FILE      LEFT / RIGHT  SEEK PREVIEW      O  BACK",
                 15, 174, 185, 199);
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


/* Return a byte prefix that never ends inside a UTF-8 continuation
   sequence. The font renderer can replace unsupported code points, but it
   should never receive a title that was truncated halfway through a codepoint. */
static size_t utf8_safe_prefix_bytes(const char *value, size_t limit) {
    size_t length;
    if (!value) return 0;
    length = strlen(value);
    if (limit > length) limit = length;
    while (limit > 0 &&
           ((unsigned char)value[limit] & 0xC0u) == 0x80u)
        --limit;
    return limit;
}

static void copy_utf8_prefix(char *destination, size_t capacity,
                             const char *source, size_t max_bytes) {
    size_t length;
    if (!destination || capacity == 0) return;
    destination[0] = '\0';
    if (!source) return;
    length = utf8_safe_prefix_bytes(source, max_bytes);
    if (length >= capacity) length = utf8_safe_prefix_bytes(source, capacity - 1);
    memcpy(destination, source, length);
    destination[length] = '\0';
}

static void poster_card(SDL_Renderer *r, int x, int y, int w, int h,
                        int index, size_t cover_index, int selected,
                        const char *title) {
    char live_title[ANILIST_TITLE_CAP];
    const char *display_title = title ? title : "";
    int score = 0;
    int media_id = 0;
    draw_rounded_rect(r, x, y, w, h, 20, 24, 33, 12);
    if (cover_index < ANILIST_HERO_SLOT && anilist_mutex) {
        if (SDL_LockMutex(anilist_mutex) != 0) {
            draw_poster_fallback(r, x, y + 44, w, h - 44, index);
            return;
        }
        if (cover_index < ANILIST_RESULT_CAP &&
            cover_index < anilist_count) {
            const AnilistMedia *media = &anilist_items[cover_index];
            const char *source = media->english[0] ? media->english : media->romaji;
            copy_utf8_prefix(live_title, sizeof(live_title), source, 30);
            display_title = live_title;
            score = media->average_score;
            media_id = media->id;
        } else if (cover_index >= ANILIST_RESULT_CAP &&
                   cover_index < ANILIST_HERO_SLOT &&
                   cover_index - ANILIST_RESULT_CAP < seasonal_count) {
            const AnilistMedia *media = &seasonal_items[cover_index - ANILIST_RESULT_CAP];
            const char *source = media->english[0] ? media->english : media->romaji;
            snprintf(live_title, sizeof(live_title), "%.30s", source);
            display_title = live_title;
            score = media->average_score;
            media_id = media->id;
        }
        draw_cached_cover(r, cover_index, x, y, w, h);
        SDL_UnlockMutex(anilist_mutex);
    }
    if (selected) {
        draw_rounded_outline(r, x - 4, y - 4, w + 8, h + 8,
                              accent_r, accent_g, accent_b, 16, 3);
    } else {
        draw_rounded_outline(r, x, y, w, h, 45, 56, 74, 14, 1);
    }
    {
        char clipped_title[32]; size_t title_len = strlen(display_title);
        size_t max_chars = (size_t)(w > 0 ? w / 10 : 12);
        if (max_chars > sizeof(clipped_title) - 1) max_chars = sizeof(clipped_title) - 1;
        if (title_len > max_chars) {
            size_t keep = max_chars > 3 ?
                          utf8_safe_prefix_bytes(display_title, max_chars - 3) :
                          utf8_safe_prefix_bytes(display_title, max_chars);
            memcpy(clipped_title, display_title, keep);
            if (max_chars > 3) memcpy(clipped_title + keep, "...", 4);
            else clipped_title[keep] = '\0';
        } else {
            copy_utf8_prefix(clipped_title, sizeof(clipped_title),
                             display_title, max_chars);
        }
        draw_text_px(r, x, y + h + 10, clipped_title, 17, 226, 231, 240);
    }
    if (score > 0) {
        char score_text[24]; snprintf(score_text, sizeof(score_text), "* %d.%d", score / 10, score % 10);
        draw_pill(r, x + w - 64, y + 8, 60, 26, 20, 24, 33);
        draw_text_px(r, x + w - 58, y + 13, score_text, 13, 255, 255, 255);
    }
    if (watchlist_has_id(media_id)) {
        draw_pill(r, x + 8, y + 8, 72, 26, 0, 91, 128);
        draw_text_px(r, x + 17, y + 13, "SAVED", 14, 238, 248, 255);
    }
}

static size_t cover_slot_for_media(int media_id) {
    for (size_t i = 0; i < anilist_count; ++i)
        if (anilist_items[i].id == media_id) return i;
    for (size_t i = 0; i < seasonal_count; ++i)
        if (seasonal_items[i].id == media_id) return ANILIST_RESULT_CAP + i;
    return ANILIST_HERO_SLOT;
}


static void draw_fps_overlay(SDL_Renderer *renderer) {
    if (show_fps_counter) {
        char label[32]; snprintf(label, sizeof(label), "FPS: %d", debug_fps);
        draw_text_px(renderer, 18, 18, label, 14, 160, 170, 185);
    }
}

/* Defined with the episode navigation helpers below; used by Title Details. */
static int detail_media_episode_count(const AnilistMedia *media);

static void draw_ui(SDL_Renderer *renderer) {
    lp_boot_log("DRAW_UI ENTRY 01: function entered");
    int home_catalog_ready = 0;
    lp_boot_log("DRAW_UI ENTRY 02: first local initialized");
    int home_season_ready = 0;
    lp_boot_log("DRAW_UI ENTRY 03: second local initialized");
    int home_schedule_ready = 0;
    lp_boot_log("DRAW_UI ENTRY 04: third local initialized");
    lp_boot_log("DRAW_UI ENTRY 05: before decode budget write");
    cover_decode_budget = 1;
    lp_boot_log("DRAW_UI ENTRY 06: after decode budget write");
    {
        char state[112];
        lp_boot_log("DRAW_UI ENTRY 07: before state snapshot formatting");
        int current_scene = scene;
        int current_settings = settings_open;
        int current_nav = selected_nav;
        lp_boot_log("DRAW_UI ENTRY 08: state values copied");
        snprintf(state, sizeof(state),
                 "DRAW_UI STATE: scene=%d settings=%d nav=%d",
                 current_scene, current_settings, current_nav);
        lp_boot_log("DRAW_UI ENTRY 09: state formatting returned");
        lp_boot_log(state);
        lp_boot_log("DRAW_UI ENTRY 10: state logged");
    }
    lp_boot_log("DRAW_UI ENTRY 11: before scene branch selection");

    if (scene == LP_SCENE_PROFILE_PICKER) { lp_boot_log("DRAW_UI TRACE: profile picker branch"); draw_profile_picker(renderer); draw_fps_overlay(renderer); return; }
    if (scene == LP_SCENE_PLAYER) { lp_boot_log("DRAW_UI TRACE: player branch"); draw_player(renderer); draw_fps_overlay(renderer); return; }
    if (settings_open) { lp_boot_log("DRAW_UI TRACE: settings branch"); draw_settings(renderer); draw_fps_overlay(renderer); return; }

    lp_boot_log("DRAW_UI TRACE: before AniList mutex check");
    if (anilist_mutex) {
        lp_boot_log("DRAW_UI: waiting for initial AniList snapshot lock");
        if (SDL_LockMutex(anilist_mutex) == 0) {
            lp_boot_log("DRAW_UI: acquired initial AniList snapshot lock");
            home_catalog_ready = anilist_count > 0;
            home_season_ready = seasonal_count > 0;
            home_schedule_ready = airing_count > 0;
            SDL_UnlockMutex(anilist_mutex);
            lp_boot_log("DRAW_UI: released initial AniList snapshot lock");
        } else {
            lp_boot_log("DRAW_UI: initial AniList snapshot lock failed");
        }
    }

    /* Premium TV canvas: deep obsidian, no debug overlays or wireframe chrome. */
    fill(renderer, 0, 0, SCREEN_W, SCREEN_H, background_r, background_g, background_b);

    /* Top navigation, aligned to a 1080p television safe area. */
    draw_brand_mark(renderer, 54, 16);
    draw_text_px(renderer, 104, 24, "LunaPulse", 28, 244, 247, 252);
    {
        static const int nav_x[NAV_COUNT] = {650, 790, 935, 1095, 1280};
        static const int nav_w[NAV_COUNT] = {66, 78, 102, 124, 82};
        for (int i = 0; i < NAV_COUNT; ++i) {
            draw_text_px(renderer, nav_x[i], 31, nav_labels[i], 19,
                         i == selected_nav ? 247 : 163,
                         i == selected_nav ? 249 : 173,
                         i == selected_nav ? 255 : 190);
            if (i == selected_nav)
                draw_pill(renderer, nav_x[i], 69, nav_w[i], 4, accent_r, accent_g, accent_b);
        }
    }
    draw_filled_circle(renderer, 1580, 43, 25, 20, 24, 33, 255);
    draw_search_icon(renderer, 1580, 41);
    draw_filled_circle(renderer, 1670, 43, 25, 20, 24, 33, 255);
    draw_bell_icon(renderer, 1670, 41);
    draw_filled_circle(renderer, 1790, 43, 26, 20, 24, 33, 255);
    draw_avatar_icon(renderer, 1790, 43);
    if (header_action_focus == 0) draw_rounded_outline(renderer, 1548, 11, 64, 64, accent_r, accent_g, accent_b, 30, 3);
    if (header_action_focus == 1) draw_rounded_outline(renderer, 1638, 11, 64, 64, accent_r, accent_g, accent_b, 30, 3);
    if (header_action_focus == 2) draw_rounded_outline(renderer, 1758, 10, 64, 66, accent_r, accent_g, accent_b, 30, 3);

    lp_boot_log("DRAW_UI: header painted; entering selected page");
    if (selected_nav == 0) {
        char hero_title[ANILIST_TITLE_CAP] = "Discover Anime";
        char hero_meta[128] = "LIVE TRENDING | ANILIST";
        char hero_description[ANILIST_DESCRIPTION_CAP] = "";
        AnilistMedia focused_media;
        size_t focused_slot = ANILIST_HERO_SLOT;
        lp_boot_log("HOME: before copy_selected_media");
        int has_focused_media = copy_selected_media(&focused_media, &focused_slot);
        lp_boot_log(has_focused_media ? "HOME: copy_selected_media found media" :
                                       "HOME: copy_selected_media returned no media");
        lp_boot_log("HOME: before hero background fill");
        fill(renderer, 0, 104, SCREEN_W, 220, background_r, background_g, background_b);
        lp_boot_log("HOME: hero background fill returned");
        if (has_focused_media) {
            const char *live = focused_media.english[0] ?
                               focused_media.english : focused_media.romaji;
            snprintf(hero_title, sizeof(hero_title), "%.127s", live);
            if (focused_media.episodes > 0)
                snprintf(hero_meta, sizeof(hero_meta), "TRENDING NOW | %d EPISODES | SCORE %d/100",
                         focused_media.episodes, focused_media.average_score);
            else
                snprintf(hero_meta, sizeof(hero_meta), "TRENDING NOW | EPISODES TBD | SCORE %d/100",
                         focused_media.average_score);
            snprintf(hero_description, sizeof(hero_description), "%.1023s",
                     focused_media.description);
        } else if (anilist_mutex) {
            lp_boot_log("HOME: waiting for fallback catalog lock");
            if (SDL_LockMutex(anilist_mutex) == 0) {
            lp_boot_log("HOME: acquired fallback catalog lock");
            if (anilist_count > 0) {
                const AnilistMedia *hero = &anilist_items[0];
                const char *live = hero->english[0] ? hero->english : hero->romaji;
                snprintf(hero_title, sizeof(hero_title), "%.127s", live);
                if (hero->episodes > 0)
                    snprintf(hero_meta, sizeof(hero_meta), "TRENDING NOW | %d EPISODES | SCORE %d/100",
                             hero->episodes, hero->average_score);
                else
                    snprintf(hero_meta, sizeof(hero_meta), "TRENDING NOW | EPISODES TBD | SCORE %d/100",
                             hero->average_score);
                snprintf(hero_description, sizeof(hero_description), "%.1023s",
                         hero->description);
            }
            SDL_UnlockMutex(anilist_mutex);
            lp_boot_log("HOME: released fallback catalog lock");
            } else {
                lp_boot_log("HOME: fallback catalog lock failed");
            }
        }
        if (anilist_mutex) {
            lp_boot_log("HOME: waiting for banner cover lock");
            if (SDL_LockMutex(anilist_mutex) == 0) {
            lp_boot_log("HOME: acquired banner cover lock");
            draw_cached_cover(renderer,
                has_focused_media && banner_display_id == focused_media.id ?
                ANILIST_HERO_SLOT :
                (has_focused_media && focused_slot < ANILIST_HERO_SLOT ?
                 focused_slot : ANILIST_HERO_SLOT),
                672, 104, 1248, 220);
            lp_boot_log("HOME: banner cover draw returned");
            SDL_UnlockMutex(anilist_mutex);
            lp_boot_log("HOME: released banner cover lock");
            } else {
                lp_boot_log("HOME: banner cover lock failed");
            }
        }
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        lp_boot_log("HOME: entering hero fades and text");
        for (int x = 0; x < 1120; x += 20) {
            float t = (float)x / 1120.0f;
            Uint8 alpha = (Uint8)(255.0f * (1.0f - t) * (1.0f - t));
            SDL_SetRenderDrawColor(renderer, background_r, background_g, background_b, alpha);
            SDL_Rect strip = {x, 104, 20, 220}; SDL_RenderFillRect(renderer, &strip);
        }
        /* A second, bottom-up fade blends the banner into the page instead of
           leaving a hard horizontal edge beneath the artwork. */
        for (int y = 104; y < 324; y += 22) {
            float t = (float)(y - 104 + 22) / 220.0f;
            Uint8 alpha = (Uint8)(150.0f * t * t);
            SDL_SetRenderDrawColor(renderer, background_r, background_g, background_b, alpha);
            SDL_Rect strip = {0, y, SCREEN_W, 22}; SDL_RenderFillRect(renderer, &strip);
        }
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        draw_pill(renderer, 72, 112, 154, 28, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 88, 119, home_catalog_ready ? "LIVE PICKS" : "LUNAPULSE PICKS", 13, 7, 15, 23);
        draw_text_px(renderer, 72, 154, hero_title, 32, 248, 249, 252);
        draw_text_px(renderer, 74, 194, hero_meta, 15, accent_r, accent_g, accent_b);
        if (hero_description[0])
            draw_wrapped_text_px(renderer, 74, 212, hero_description, 13, 68, 3,
                                 213, 219, 230);
        else
            draw_text_px(renderer, 74, 218,
                         "Discover your next favorite anime and follow every new episode.",
                         15, 213, 219, 230);
        draw_pill(renderer, 72, 278, 154, 34, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 99, 288, "PLAY NOW", 14, 7, 15, 23);
        if (home_focus_zone == 1 && selected_item == 0) draw_rounded_outline(renderer, 68, 274, 162, 42, accent_r, accent_g, accent_b, 24, 3);
        draw_pill(renderer, 240, 278, 150, 34, 20, 24, 33);
        draw_text_px(renderer, 267, 288, "MORE INFO", 14, 242, 245, 250);
        if (home_focus_zone == 1 && selected_item == 1) draw_rounded_outline(renderer, 236, 274, 158, 42, accent_r, accent_g, accent_b, 24, 3);

        draw_rounded_rect(renderer, 64, 334, 560, 54, 20, 24, 33, 16);
        draw_rounded_rect(renderer, 680, 334, 560, 54, 20, 24, 33, 16);
        draw_rounded_rect(renderer, 1296, 334, 560, 54, 20, 24, 33, 16);
        draw_text_px(renderer, 88, 342, "MY WATCHLIST", 13, accent_r, accent_g, accent_b);
        { char saved[48]; snprintf(saved, sizeof(saved), "%d saved titles", watchlist_count()); draw_text_px(renderer, 88, 361, saved, 16, 241, 244, 249); }
        draw_text_px(renderer, 704, 342, "AIRING THIS WEEK", 13, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 704, 361, home_schedule_ready ? "Weekly schedule ready" : "Explore upcoming episodes", 15, 241, 244, 249);
        draw_text_px(renderer, 1320, 342, "THIS SEASON", 13, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 1320, 361, home_season_ready ? "Season catalog ready" : "Season catalog loading", 15, 241, 244, 249);
        if (home_focus_zone == 2) draw_rounded_outline(renderer, 60 + selected_item * 616, 330, 568, 62, accent_r, accent_g, accent_b, 18, 3);

        /* The top navigation and hero remain pinned. Only the poster catalog
           scrolls, inside its own viewport, so rows cannot paint over the
           pinned header or bottom help bar. All offsets are integer pixels. */
        lp_boot_log("HOME: hero and summary cards completed; entering poster catalog");
        {
            /* The OpenOrbis software-renderer clip command can hit an unset
               viewport in its command queue. Keep drawing within the content
               region by submitting only complete rows that fit on screen. */
            int trending_heading_y = 400 - home_scroll_y;
            int seasonal_heading_y = 710 - home_scroll_y;
            if (trending_heading_y >= 396 && trending_heading_y + 24 <= 1038) {
                draw_text_px(renderer, 64, trending_heading_y, "Trending Now", 21, 244, 247, 252);
                draw_text_px(renderer, 250, trending_heading_y + 6, "LIVE FROM ANILIST", 12, 125, 141, 161);
            }
            for (int i = 0; i < 6; ++i) {
                int x = 64 + i * 304;
                int y = 430 - home_scroll_y;
                if (y >= 396 && y + 265 <= 1038)
                    poster_card(renderer, x, y, 185, 265, i, (size_t)i,
                                home_focus_zone == 3 && selected_item == i,
                                home_catalog_ready ? "Anime title" : "Loading");
            }
            if (seasonal_heading_y >= 396 && seasonal_heading_y + 24 <= 1038) {
                draw_text_px(renderer, 64, seasonal_heading_y, "This Season", 21, 244, 247, 252);
                draw_text_px(renderer, 250, seasonal_heading_y + 6, "SEASONAL ANILIST PICKS", 12, 125, 141, 161);
            }
            for (int i = 0; i < 6; ++i) {
                size_t slot = ANILIST_RESULT_CAP + (size_t)i;
                int x = 64 + i * 304;
                int y = 740 - home_scroll_y;
                if (y >= 396 && y + 265 <= 1038)
                    poster_card(renderer, x, y, 185, 265, i, slot,
                                home_focus_zone == 4 && selected_item == i,
                                home_season_ready ? "Season title" : "Loading");
            }
        }
        lp_boot_log("HOME: poster catalog completed");
    } else if (selected_nav == 1) {
        draw_text_px(renderer, 64, 126, "Browse", 38, 244, 247, 252);
        if (search_open) {
            draw_rounded_rect(renderer, 64, 178, 900, 48, 20, 24, 33, 18);
            draw_rounded_outline(renderer, 64, 178, 900, 48, accent_r, accent_g, accent_b, 18, 2);
            draw_text_px(renderer, 88, 190, search_query[0] ? search_query : "Search anime titles...",
                         17, 225, 232, 242);
            draw_text_px(renderer, 820, 190, "ENTER DONE  |  O CLOSE", 13, accent_r, accent_g, accent_b);
        }
        draw_text_px(renderer, 64, search_open ? 244 : 184, browse_year_mode ? "L2/R2: YEAR  |  L2+R2: GENRE  |  SQUARE: SORT" : "L1/R1: FORMAT  |  L2/R2: GENRE  |  L2+R2: YEAR  |  SQUARE: SORT", 16, 151, 165, 184);
        {
            static const char *filters[] = {"ALL", "TV", "MOVIE", "OVA", "ONA", "SPECIAL", "GENRE", "YEAR", "SORT"};
            int x = 64;
            for (int i = 0; i < 9; ++i) {
                int widths[] = {74, 64, 108, 82, 82, 112, 104, 92, 92};
                draw_pill(renderer, x, search_open ? 286 : 226, widths[i], 38,
                          ((i == browse_media_type_filter) || (i == 6 && browse_genre_filter >= 0) || (i == 7 && browse_year_filter >= 0) || (i == 8 && browse_sort_mode != 0)) ? accent_r : 20, ((i == browse_media_type_filter) || (i == 6 && browse_genre_filter >= 0) || (i == 7 && browse_year_filter >= 0) || (i == 8 && browse_sort_mode != 0)) ? accent_g : 24,
                          ((i == browse_media_type_filter) || (i == 6 && browse_genre_filter >= 0) || (i == 7 && browse_year_filter >= 0) || (i == 8 && browse_sort_mode != 0)) ? accent_b : 33);
                draw_text_px(renderer, x + 16, search_open ? 297 : 237, filters[i], 14,
                             ((i == browse_media_type_filter) || (i == 6 && browse_genre_filter >= 0) || (i == 7 && browse_year_filter >= 0) || (i == 8 && browse_sort_mode != 0)) ? 255 : 190, ((i == browse_media_type_filter) || (i == 6 && browse_genre_filter >= 0) || (i == 7 && browse_year_filter >= 0) || (i == 8 && browse_sort_mode != 0)) ? 255 : 201,
                             ((i == browse_media_type_filter) || (i == 6 && browse_genre_filter >= 0) || (i == 7 && browse_year_filter >= 0) || (i == 8 && browse_sort_mode != 0)) ? 255 : 216);
                x += widths[i] + 12;
            }
        }
        {
            char genre_label[112], year_label[8];
            if (browse_year_filter >= 0) snprintf(year_label, sizeof(year_label), "%d", browse_year_filter);
            else snprintf(year_label, sizeof(year_label), "All");
            snprintf(genre_label, sizeof(genre_label), "Popular on LunaPulse  |  Genre: %s  |  Year: %s  |  Sort: %s",
                     browse_genre_filter >= 0 && browse_genre_filter < BROWSE_GENRE_COUNT ? browse_genres[browse_genre_filter] : "All", year_label,
                     browse_sort_mode == 1 ? "Top Rated" : browse_sort_mode == 2 ? "Newest" : browse_sort_mode == 3 ? "A-Z" : "Trending");
            draw_text_px(renderer, 64, search_open ? 352 : 292, genre_label, 23, 244, 247, 252);
        }
        if (!anilist_mutex) {
            draw_text_px(renderer, 64, search_open ? 426 : 366, "Catalog is unavailable", 18, 205, 174, 174);
        } else {
            size_t browse_trending_count = 0, browse_seasonal_count = 0;
            size_t browse_count = 0;
            int browse_loading = 0;
            if (SDL_LockMutex(anilist_mutex) != 0) {
                draw_text_px(renderer, 64, search_open ? 426 : 366,
                             "Catalog is temporarily unavailable", 18, 174, 185, 199);
                goto browse_catalog_done;
            }
            browse_trending_count = anilist_count;
            browse_seasonal_count = seasonal_count;
            browse_count = browse_trending_count + browse_seasonal_count;
            browse_loading = anilist_loading;
            SDL_UnlockMutex(anilist_mutex);
            if (browse_count == 0) {
                draw_text_px(renderer, 64, search_open ? 426 : 366,
                             browse_loading ? "Loading your anime catalog..." :
                             "No titles yet. Press Triangle to refresh.",
                             18, 174, 185, 199);
            } else {
                int visible_index = 0;
                int ordered[ANILIST_BROWSE_CAP];
                int ordered_count = 0;
                if (!anilist_mutex || SDL_LockMutex(anilist_mutex) != 0)
                    goto browse_catalog_done;
                for (size_t i = 0; i < browse_count && i < ANILIST_BROWSE_CAP; ++i) {
                    const AnilistMedia *media = browse_media_at((int)i);
                    if (browse_media_matches_filters(media, search_query))
                        ordered[ordered_count++] = (int)i;
                }
                browse_sort_indices(ordered, ordered_count);
                SDL_UnlockMutex(anilist_mutex);
                for (int order_index = 0; order_index < ordered_count; ++order_index) {
                    int catalog_index = ordered[order_index];
                    char title[ANILIST_TITLE_CAP];
                    int x, y;
                    size_t cover_slot;
                    int watchlist_index = catalog_index;
                    if (!anilist_mutex || SDL_LockMutex(anilist_mutex) != 0)
                        break;
                    const AnilistMedia *media = browse_media_at(catalog_index);
                    if (!media) { SDL_UnlockMutex(anilist_mutex); continue; }
                    snprintf(title, sizeof(title), "%.127s",
                             media->english[0] ? media->english : media->romaji);
                    cover_slot = (size_t)catalog_index < anilist_count
                        ? (size_t)catalog_index
                        : (size_t)ANILIST_RESULT_CAP +
                          (size_t)catalog_index - anilist_count;
                    SDL_UnlockMutex(anilist_mutex);
                    x = 64 + (visible_index % 6) * 300;
                    y = (search_open ? 390 : 330) +
                        (visible_index / 6) * 338 - browse_scroll_y;
                    if (y >= 300 && y + 300 <= 1038)
                        poster_card(renderer, x, y, 190, 275, watchlist_index,
                                    cover_slot,
                                    content_focus && selected_item == catalog_index, title);
                    ++visible_index;
                }
                if (visible_index == 0) {
                    draw_text_px(renderer, 64, search_open ? 426 : 366,
                                 (!browse_search_query_is_empty(search_query) || browse_media_type_filter != 0 || browse_genre_filter >= 0 || browse_year_filter >= 0)
                                     ? "No anime match the current filters. Try another filter or title."
                                     : "No anime titles are available yet.",
                                 18, 174, 185, 199);
                }
            }
        }
        browse_catalog_done: ;
    } else if (selected_nav == 2) {
        draw_text_px(renderer, 64, 126, "Schedule", 38, 244, 247, 252);
        draw_text_px(renderer, 64, 184, "Upcoming episodes from the live AniList calendar", 18, 151, 165, 184);
        draw_pill(renderer, 64, 224, 164, 38, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 84, 235, "THIS WEEK", 14, 7, 15, 23);
        if (!anilist_mutex) {
            draw_text_px(renderer, 64, 310, "Schedule service unavailable", 18, 205, 174, 174);
        } else {
            static const char *weekdays[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
            if (SDL_LockMutex(anilist_mutex) != 0) {
                draw_text_px(renderer, 64, 310, "Schedule is temporarily unavailable",
                             18, 174, 185, 199);
                goto schedule_catalog_done;
            }
            if (airing_count == 0) {
                draw_text_px(renderer, 64, 310,
                             anilist_loading ? "Loading this week's airings..." :
                             "No airing data is available yet.",
                             18, 174, 185, 199);
            }
            for (size_t i = 0; i < airing_count && i < 12; ++i) {
                int x = 64 + (int)(i % 3) * 608;
                int y = 292 + (int)(i / 3) * 174;
                time_t epoch = (time_t)airing_items[i].airing_at;
                struct tm *airing_time = gmtime(&epoch);
                char when[40];
                char episode[40];
                size_t cover_slot = cover_slot_for_media(airing_items[i].media.id);
                if (airing_time)
                    snprintf(when, sizeof(when), "%s  %02d:%02d UTC",
                             weekdays[airing_time->tm_wday],
                             airing_time->tm_hour, airing_time->tm_min);
                else snprintf(when, sizeof(when), "UPCOMING");
                snprintf(episode, sizeof(episode), "EPISODE %d", airing_items[i].episode);
                draw_rounded_rect(renderer, x, y, 560, 150, 20, 24, 33, 16);
                if (cover_slot < ANILIST_HERO_SLOT)
                    draw_cached_cover(renderer, cover_slot, x + 12, y + 12, 84, 126);
                draw_text_px(renderer, x + 116, y + 20, when, 14, accent_r, accent_g, accent_b);
                draw_text_px(renderer, x + 116, y + 52,
                             airing_items[i].media.english[0] ?
                             airing_items[i].media.english : airing_items[i].media.romaji,
                             19, 240, 244, 251);
                draw_text_px(renderer, x + 116, y + 88, episode, 15, 174, 185, 199);
                if (content_focus && selected_item == (int)i)
                    draw_rounded_outline(renderer, x - 3, y - 3, 566, 156,
                                         accent_r, accent_g, accent_b, 18, 3);
            }
            SDL_UnlockMutex(anilist_mutex);
            schedule_catalog_done: ;
        }
    } else if (selected_nav == 3) {
        static const char *authors[] = {"LunaPulse Picks", "Anime Club", "Watch Party"};
        static const char *posts[] = {
            "What are you watching this week? Share a recommendation.",
            "Weekend watchlist: choose a series and enjoy a mini marathon.",
            "New episodes are easier to follow from the Schedule tab."
        };
        draw_text_px(renderer, 64, 126, "Community", 38, 244, 247, 252);
        draw_text_px(renderer, 64, 184, "A place for anime fans", 18, 151, 165, 184);
        draw_pill(renderer, 64, 224, 124, 38, community_tab ? 20 : 0,
                  community_tab ? 24 : 168, community_tab ? 33 : 255);
        draw_text_px(renderer, 84, 235, "FOR YOU", 14,
                     community_tab ? 190 : 7, community_tab ? 201 : 15,
                     community_tab ? 216 : 23);
        draw_pill(renderer, 202, 224, 142, 38, community_tab ? 0 : 20,
                  community_tab ? 168 : 24, community_tab ? 255 : 33);
        draw_text_px(renderer, 222, 235, "FOLLOWING", 14,
                     community_tab ? 7 : 190, community_tab ? 15 : 201,
                     community_tab ? 23 : 216);
        if (community_tab) {
            draw_rounded_rect(renderer, 64, 290, 1100, 540, 20, 24, 33, 20);
            draw_text_px(renderer, 112, 360, "Your following feed is quiet", 25, 242, 246, 252);
            draw_text_px(renderer, 112, 416, "Followed creators and posts will appear here.", 18, 174, 185, 199);
        } else {
            for (int i = 0; i < 3; ++i) {
                int y = 290 + i * 178;
                draw_rounded_rect(renderer, 64, y, 1100, 154, 20, 24, 33, 18);
                draw_filled_circle(renderer, 112, y + 48, 24, accent_r, accent_g, accent_b, 255);
                draw_avatar_icon(renderer, 112, y + 48);
                draw_text_px(renderer, 158, y + 28, authors[i], 18, 244, 247, 252);
                draw_text_px(renderer, 158, y + 68, posts[i], 17, 190, 201, 216);
                draw_text_px(renderer, 158, y + 112,
                             community_votes[i] ? "<3  LIKED" : "<3  LIKE THIS POST",
                             15, community_votes[i] ? 0 : 150,
                             community_votes[i] ? 168 : 163,
                             community_votes[i] ? 255 : 180);
                if (content_focus && selected_item == i)
                    draw_rounded_outline(renderer, 60, y - 4, 1108, 162,
                                         accent_r, accent_g, accent_b, 18, 3);
            }
        }
        draw_rounded_rect(renderer, 1200, 290, 656, 510, 20, 24, 33, 18);
        draw_text_px(renderer, 1244, 334, "YOUR ANIME WEEK", 17, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 1244, 388, "New episodes, fresh picks", 22, 242, 246, 252);
        draw_text_px(renderer, 1244, 436, "Open Schedule to see what's airing.", 17, 174, 185, 199);
        draw_text_px(renderer, 1244, 530, "LOCAL ACTIVITY", 15, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 1244, 570, "Your saved list stays on this console.", 17, 174, 185, 199);
    } else if (selected_nav == 4) {
        char saved[64];
        draw_text_px(renderer, 64, 126, "Profile", 38, 244, 247, 252);
        draw_rounded_rect(renderer, 64, 210, 700, 690, 20, 24, 33, 18);
        draw_filled_circle(renderer, 190, 340, 66, accent_r, accent_g, accent_b, 255);
        draw_avatar_icon(renderer, 190, 340);
        draw_text_px(renderer, 290, 294, profile_names[active_profile], 30, 242, 246, 252);
        draw_text_px(renderer, 290, 350, "Your profile on this console", 17, 174, 185, 199);
        snprintf(saved, sizeof(saved), "%d SAVED TITLES", watchlist_count());
        draw_text_px(renderer, 290, 398, saved, 16, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 104, 500, "PROFILE", 15, accent_r, accent_g, accent_b);
        {
            static const char *actions[] = {"Switch / add profile", "Settings", "Episode alerts"};
            for (int i = 0; i < 3; ++i) {
                int y = 554 + i * 82;
                if (content_focus && selected_item == i) {
                    draw_rounded_rect(renderer, 88, y - 12, 650, 58, 8, 29, 48, 18);
                    draw_rounded_outline(renderer, 88, y - 12, 650, 58,
                                         accent_r, accent_g, accent_b, 18, 2);
                }
                draw_text_px(renderer, 120, y, actions[i], 18, 230, 235, 243);
            }
        }
        draw_rounded_rect(renderer, 808, 210, 1048, 690, 20, 24, 33, 18);
        draw_text_px(renderer, 856, 254, "YOUR LIBRARY", 17, accent_r, accent_g, accent_b);
        draw_text_px(renderer, 856, 304, "Watchlist", 24, 242, 246, 252);
        {
            int visible_index = 0;
            int shown = 0;
            if (anilist_mutex && SDL_LockMutex(anilist_mutex) == 0) {
                for (uint32_t saved_index = 0;
                     saved_index < watchlist_ids_count;
                     ++saved_index) {
                    const AnilistMedia *media = NULL;
                    size_t cover_slot = ANILIST_HERO_SLOT;
                    int media_id = watchlist_ids[saved_index];
                    char title[ANILIST_TITLE_CAP];
                    for (size_t k = 0; k < anilist_count; ++k) {
                        if (anilist_items[k].id == media_id) {
                            media = &anilist_items[k];
                            cover_slot = k;
                            break;
                        }
                    }
                    if (!media) {
                        for (size_t k = 0; k < seasonal_count; ++k) {
                            if (seasonal_items[k].id == media_id) {
                                media = &seasonal_items[k];
                                cover_slot = ANILIST_RESULT_CAP + k;
                                break;
                            }
                        }
                    }
                    if (!media) {
                        for (size_t k = 0; k < airing_count; ++k) {
                            if (airing_items[k].media.id == media_id) {
                                media = &airing_items[k].media;
                                cover_slot = cover_slot_for_media(media_id);
                                break;
                            }
                        }
                    }
                    if (!media) continue;
                    {
                        int row = visible_index - profile_watchlist_offset;
                        snprintf(title, sizeof(title), "%.127s",
                                 media->english[0] ? media->english : media->romaji);
                        if (row >= 0 && row < 6) {
                            int x = 856;
                            int y = 354 + row * 76;
                            if (content_focus && profile_library_focus &&
                                selected_item == visible_index + 3) {
                                draw_rounded_rect(renderer, x - 12, y - 6, 900, 70,
                                                  8, 29, 48, 18);
                                draw_rounded_outline(renderer, x - 12, y - 6,
                                                     900, 70, accent_r, accent_g,
                                                     accent_b, 18, 2);
                            }
                            if (cover_slot < ANILIST_HERO_SLOT)
                                draw_cached_cover(renderer, cover_slot, x, y, 42, 62);
                            else
                                draw_rounded_rect(renderer, x, y, 42, 62,
                                                  20, 24, 33, 8);
                            draw_text_px(renderer, x + 60, y + 8, title, 16,
                                         230, 235, 243);
                            draw_text_px(renderer, x + 60, y + 34, "SAVED", 12,
                                         accent_r, accent_g, accent_b);
                        }
                    }
                    ++visible_index;
                }
                shown = visible_index;
                SDL_UnlockMutex(anilist_mutex);
            } else {
                draw_text_px(renderer, 856, 364, "Library is temporarily unavailable.",
                             17, 174, 185, 199);
            }
            if (watchlist_ids_count == 0) {
                draw_text_px(renderer, 856, 372,
                             "No saved anime yet. Browse titles and press Square to save.",
                             16, 174, 185, 199);
            } else if (shown == 0) {
                draw_text_px(renderer, 856, 372,
                             "Saved titles are waiting for the AniList catalog to load.",
                             16, 174, 185, 199);
            } else if (shown > 6) {
                char more[96];
                snprintf(more, sizeof(more), "Showing %d-%d of %d loaded titles",
                         profile_watchlist_offset + 1,
                         profile_watchlist_offset + 6 < shown
                             ? profile_watchlist_offset + 6 : shown,
                         shown);
                draw_text_px(renderer, 856, 824, more, 14, 174, 185, 199);
            }
        }
        draw_text_px(renderer, 856, 854,
                     content_focus && profile_library_focus
                         ? "X: Open title   Square: Remove from watchlist"
                         : "Use left/right to focus the library; saved IDs stay on this console.",
                     13, 132, 148, 166);
    }

    if (detail_open) {
        AnilistMedia detail_media;
        size_t detail_cover_slot = ANILIST_HERO_SLOT;
        int has_detail_media = copy_selected_media(&detail_media, &detail_cover_slot);
        draw_rounded_rect(renderer, 250, 116, 1420, 820, background_r, background_g, background_b, 28);
        draw_rounded_outline(renderer, 250, 116, 1420, 820, accent_r, accent_g, accent_b, 28, 2);
        draw_text_px(renderer, 310, 166, "TITLE DETAILS", 20, accent_r, accent_g, accent_b);

        /* Two-column 1080p details layout: portrait artwork on the left,
           complete metadata and a wrapped synopsis on the right. */
        if (anilist_mutex && has_detail_media && detail_cover_slot < ANILIST_HERO_SLOT) {
            if (SDL_LockMutex(anilist_mutex) == 0) {
                draw_cached_cover(renderer, detail_cover_slot, 310, 218, 250, 360);
                SDL_UnlockMutex(anilist_mutex);
            } else {
                draw_rounded_rect(renderer, 310, 218, 250, 360, 20, 24, 33, 18);
            }
        } else {
            draw_rounded_rect(renderer, 310, 218, 250, 360, 20, 24, 33, 18);
        }
        draw_text_px(renderer, 600, 218,
                     has_detail_media ?
                     (detail_media.english[0] ? detail_media.english : detail_media.romaji) :
                     selected_item_title(),
                     31, 244, 247, 252);

        if (has_detail_media) {
            char metadata[256];
            char tags[256];
            const char *format = detail_media.format[0] ? detail_media.format : "ANIME";
            int episode_total = detail_media_episode_count(&detail_media);
            if (detail_media.episodes > 0) {
                snprintf(metadata, sizeof(metadata),
                         "%s  |  %d EPISODES  |  SCORE %d/100  |  %d",
                         format, episode_total, detail_media.average_score,
                         detail_media.season_year);
            } else if (detail_media.next_airing_episode > 1) {
                snprintf(metadata, sizeof(metadata),
                         "%s  |  %d+ EPISODES  |  NEXT EP. %d  |  SCORE %d/100",
                         format, episode_total,
                         detail_media.next_airing_episode,
                         detail_media.average_score);
            } else {
                snprintf(metadata, sizeof(metadata),
                         "%s  |  EPISODES TBD  |  SCORE %d/100  |  %d",
                         format, detail_media.average_score,
                         detail_media.season_year);
            }
            draw_text_px(renderer, 602, 276, metadata, 16, 190, 201, 216);
            snprintf(tags, sizeof(tags), "%.240s", detail_media.genres);
            draw_text_px(renderer, 602, 312, tags[0] ? tags : "GENRES NOT AVAILABLE",
                         15, accent_r, accent_g, accent_b);
            draw_text_px(renderer, 602, 366, "SYNOPSIS", 16, accent_r, accent_g, accent_b);
            draw_wrapped_text_px(renderer, 602, 400,
                                 detail_media.description[0] ?
                                 detail_media.description :
                                 "No synopsis is available from AniList for this title.",
                                 16, 72, 8, 190, 201, 216);
        } else {
            draw_text_px(renderer, 602, 276, "AniList details are not available yet.",
                         17, 190, 201, 216);
            draw_text_px(renderer, 602, 366, "SYNOPSIS", 16, accent_r, accent_g, accent_b);
        }

        draw_text_px(renderer, 310, 626,
                     selected_item_saved() ? "SQUARE  REMOVE FROM WATCHLIST" : "SQUARE  ADD TO WATCHLIST",
                     15, 242, 246, 252);
        draw_text_px(renderer, 600, 626, "SELECT AN EPISODE", 16,
                     accent_r, accent_g, accent_b);
        {
            int episode_count = has_detail_media ?
                                detail_media_episode_count(&detail_media) : 12;
            if (episode_count > 500) episode_count = 500;
            int page_count = (episode_count + 15) / 16;
            int first_episode = detail_episode_page * 16;
            char page_label[48];
            snprintf(page_label, sizeof(page_label), "PAGE %d / %d",
                     detail_episode_page + 1, page_count);
            draw_text_px(renderer, 1580, 626, page_label, 13, 166, 180, 198);
            for (int tile = 0; tile < 16; ++tile) {
                int episode = first_episode + tile + 1;
                int x = 310 + (tile % 8) * 164;
                int y = 670 + (tile / 8) * 72;
                int active = (first_episode + tile) == detail_episode_index;
                if (episode > episode_count) continue;
                draw_rounded_rect(renderer, x, y, 150, 52,
                                  active ? 25 : 20,
                                  active ? 64 : 24,
                                  active ? 91 : 33, 12);
                if (active)
                    draw_rounded_outline(renderer, x, y, 150, 52,
                                         accent_r, accent_g, accent_b, 12, 3);
                {
                    char episode_label[32];
                    snprintf(episode_label, sizeof(episode_label), "EPISODE %d", episode);
                    draw_text_px(renderer, x + 22, y + 17, episode_label, 14,
                                 active ? 255 : 220, active ? 255 : 228,
                                 active ? 255 : 239);
                }
            }
            draw_text_px(renderer, 310, 826,
                         "D-PAD  SELECT     L1 / R1  CHANGE PAGE     X  OPEN EPISODE",
                         13, 174, 185, 199);
        }
        draw_text_px(renderer, 310, 868, "CIRCLE  BACK", 16, 166, 180, 198);
    }

    lp_boot_log("DRAW_UI: selected page painted");
    if (notifications_open) draw_notifications(renderer);
    draw_rounded_rect(renderer, 0, 1038, SCREEN_W, 42, background_r, background_g, background_b, 0);
    draw_text_px(renderer, 64, 1048,
                 "X  SELECT     O  BACK     TRIANGLE  SEARCH     OPTIONS  SETTINGS     L1 / R1  SWITCH TAB",
                 12, 142, 154, 174);
    draw_fps_overlay(renderer);
    lp_boot_log("DRAW_UI: completed all drawing");
}

static uint64_t ui_signature(void) {
    uint64_t signature = 1469598103934665603ULL;
    size_t i;
#define LP_HASH_VALUE(value) do { \
    signature = (signature ^ (uint64_t)(value)) * 1099511628211ULL; \
} while (0)
    LP_HASH_VALUE(selected_nav);
    LP_HASH_VALUE(home_focus_zone); LP_HASH_VALUE(home_scroll_y); LP_HASH_VALUE(browse_scroll_y); LP_HASH_VALUE(header_action_focus); LP_HASH_VALUE(search_open);
    LP_HASH_VALUE(accent_color_index); LP_HASH_VALUE(background_theme_index); LP_HASH_VALUE(show_fps_counter);
    if (show_fps_counter) LP_HASH_VALUE(debug_fps);
    for (i = 0; search_query[i]; ++i) LP_HASH_VALUE(search_query[i]);
    LP_HASH_VALUE(content_focus);
    LP_HASH_VALUE(selected_item);
    LP_HASH_VALUE(detail_open);
    LP_HASH_VALUE(detail_episode_index);
    LP_HASH_VALUE(detail_episode_page);
    LP_HASH_VALUE(selected_episode_number);
    LP_HASH_VALUE(settings_open);
    LP_HASH_VALUE(settings_focus);
    LP_HASH_VALUE(notifications_open);
    LP_HASH_VALUE(community_tab);
    LP_HASH_VALUE(scene);
    LP_HASH_VALUE(active_profile);
    LP_HASH_VALUE(autoplay_enabled);
    LP_HASH_VALUE(skip_intro_enabled);
    LP_HASH_VALUE(hdr_enabled);
    LP_HASH_VALUE(notifications_enabled);
    LP_HASH_VALUE(anilist_enabled);
    LP_HASH_VALUE(manifest_editing);
    LP_HASH_VALUE(manifest_key_index);
    LP_HASH_VALUE(manifest_validation_error);
    LP_HASH_VALUE(player_paused);
    LP_HASH_VALUE(player_position);
    LP_HASH_VALUE(selected_video);
    LP_HASH_VALUE(community_votes[0]);
    LP_HASH_VALUE(community_votes[1]);
    LP_HASH_VALUE(community_votes[2]);
    for (i = 0; manifest_url[i]; ++i) LP_HASH_VALUE(manifest_url[i]);
    LP_HASH_VALUE(watchlist_ids_count);
    for (i = 0; i < watchlist_ids_count; ++i)
        LP_HASH_VALUE((uint32_t)watchlist_ids[i]);
    if (anilist_mutex && SDL_LockMutex(anilist_mutex) == 0) {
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
    profile_library_focus = 0;
    profile_watchlist_offset = 0;
    header_action_focus = -1;
    content_focus = 0;
    home_focus_zone = 0;
    detail_open = 0;
    selected_item = 0;
    /* Navigation resets the selected card to the start of each section.
       Clear Browse's old offset at the same time so focus and visible cards
       cannot disagree while the scroll animation catches up. */
    browse_scroll_y = 0;
    repeated_direction = 0;
    direction_repeat_at = 0;
}

static void open_settings(void) {
    settings_open = 1;
    header_action_focus = -1;
    settings_focus = 0;
    settings_category = 0;
    detail_open = 0;
    content_focus = 0;
    manifest_editing = 0;
    SDL_StopTextInput();
    /* Settings can be opened from several screens and shortcuts. */
    direction_repeat(0);
}

static void close_settings(void) {
    if (manifest_editing) {
        snprintf(manifest_url, sizeof(manifest_url), "%s", manifest_original);
        manifest_editing = 0;
        SDL_StopTextInput();
    }
    settings_open = 0;
    direction_repeat(0);
}

static void open_search(void) {
    if (manifest_editing) {
        snprintf(manifest_url, sizeof(manifest_url), "%s", manifest_original);
        manifest_editing = 0; SDL_StopTextInput();
    }
    scene = LP_SCENE_MAIN; settings_open = 0; notifications_open = 0; detail_open = 0;
    selected_nav = 1;
    content_focus = 0;
    home_focus_zone = 0;
    selected_item = 0;
    header_action_focus = -1;
    search_open = 1;
    /* Reopening Search must restore focus to a result matching the retained
       query, rather than assuming catalog index zero is still visible. */
    reset_browse_search_selection();
    SDL_StartTextInput();
    repeated_direction = 0;
    direction_repeat_at = 0;
}

static void close_search(void) {
    search_open = 0;
    SDL_StopTextInput();
    /* Search has its own close path rather than close_current_view(). */
    direction_repeat(0);
}

static void home_vertical_focus(int direction) {
    int previous_zone = home_focus_zone;
    if (direction > 0) {
        if (home_focus_zone < 4) ++home_focus_zone;
    } else if (home_focus_zone > 0) {
        --home_focus_zone;
    }
    content_focus = home_focus_zone != 0;
    if (home_focus_zone != previous_zone)
        selected_item = 0;
    /* Do not reset the shared repeat gate here. A held direction must obey
       the normal initial delay and repeat interval, even at a focus boundary. */
}

static void home_horizontal_focus(int direction) {
    int count = home_focus_zone == 1 ? 2 :
                home_focus_zone == 2 ? 3 : 6;
    if (home_focus_zone <= 0) return;
    selected_item += direction;
    if (selected_item < 0) selected_item = count - 1;
    if (selected_item >= count) selected_item = 0;
}

/* Details uses a 4x4 page of episode tiles. Keep the selected episode as an
   absolute zero-based index so page changes never lose the real episode. */
/* AniList reports episodes as null for some currently-airing titles.
   In that case, the next airing episode is the most reliable current total:
   episode 12 airing next means 11 episodes are already available. */
static int detail_media_episode_count(const AnilistMedia *media) {
    int count = 0;
    if (media) {
        count = media->episodes;
        if (count <= 0 && media->next_airing_episode > 1)
            count = media->next_airing_episode - 1;
    }
    if (count > 500) count = 500;
    return count;
}

static int detail_episode_count(void) {
    AnilistMedia media;
    size_t slot = ANILIST_HERO_SLOT;
    if (!copy_selected_media(&media, &slot)) return 0;
    return detail_media_episode_count(&media);
}

static void detail_move_episode(int dx, int dy) {
    int count = detail_episode_count();
    if (count <= 0) return;
    int index = detail_episode_page * 16 +
                (detail_episode_index % 16);
    int column = index % 8;
    int row = (index % 16) / 8;
    if (dx < 0 && column > 0) --index;
    else if (dx > 0 && column < 7 && index + 1 < count) ++index;
    else if (dy < 0 && row > 0) index -= 8;
    else if (dy > 0 && row < 1 && index + 8 < count) index += 8;
    if (index >= count) index = count - 1;
    detail_episode_index = index;
    detail_episode_page = index / 16;
}

static void detail_change_page(int direction) {
    int count = detail_episode_count();
    if (count <= 0) return;
    int pages = (count + 15) / 16;
    int page = detail_episode_page + direction;
    if (page < 0) page = pages - 1;
    if (page >= pages) page = 0;
    detail_episode_page = page;
    detail_episode_index = page * 16;
    if (detail_episode_index >= count)
        detail_episode_index = count - 1;
}

static int lp_contains_case(const char *text, const char *query) {
    if (!query || !query[0]) return 1;
    if (!text) return 0;
    for (; *text; ++text) {
        const char *a = text, *b = query;
        while (*a && *b &&
               tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            ++a; ++b;
        }
        if (!*b) return 1;
    }
    return 0;
}

static int browse_search_query_is_empty(const char *query) {
    if (!query) return 1;
    while (*query) {
        if (!isspace((unsigned char)*query)) return 0;
        ++query;
    }
    return 1;
}

static int browse_media_matches_search(const AnilistMedia *media, const char *query) {
    char normalized[96];
    size_t start = 0, end, length;
    if (!media) return 0;
    if (browse_search_query_is_empty(query)) return 1;

    /* Ignore accidental spaces around a search term. Keep the displayed
       input unchanged; normalize only the text used for matching. */
    while (query[start] && isspace((unsigned char)query[start])) ++start;
    end = strlen(query);
    while (end > start && isspace((unsigned char)query[end - 1])) --end;
    length = end - start;
    if (length >= sizeof(normalized)) length = sizeof(normalized) - 1;
    memcpy(normalized, query + start, length);
    normalized[length] = '\0';

    /* Search both title variants so an English display title does not hide
       a result when the user types its Romaji title (or vice versa). */
    return lp_contains_case(media->english, normalized) ||
           lp_contains_case(media->romaji, normalized);
}

static int browse_media_has_genre(const char *genres, const char *wanted) {
    const char *start;
    if (!genres || !wanted || !wanted[0]) return 0;
    start = genres;
    while (*start) {
        const char *end = strchr(start, ',');
        size_t length = end ? (size_t)(end - start) : strlen(start);
        while (length && isspace((unsigned char)*start)) { ++start; --length; }
        while (length && isspace((unsigned char)start[length - 1])) --length;
        if (strlen(wanted) == length && strncasecmp(start, wanted, length) == 0)
            return 1;
        if (!end) break;
        start = end + 1;
    }
    return 0;
}

static void browse_cycle_year_filter(int step) {
    int min_year = 0, max_year = 0;
    if (!anilist_mutex || (step != -1 && step != 1) || SDL_LockMutex(anilist_mutex) != 0) return;
    size_t total = anilist_count + seasonal_count;
    if (total > ANILIST_BROWSE_CAP) total = ANILIST_BROWSE_CAP;
    for (size_t i = 0; i < total; ++i) {
        const AnilistMedia *m = i < anilist_count ? &anilist_items[i] : &seasonal_items[i - anilist_count];
        int y = m->season_year;
        if (y < 1900 || y > 2100) continue;
        if (!min_year || y < min_year) min_year = y;
        if (y > max_year) max_year = y;
    }
    if (min_year && max_year) {
        if (browse_year_filter < 0) {
            browse_year_filter = step > 0 ? max_year : min_year;
        } else {
            int candidate = browse_year_filter + step, found = -1;
            while (candidate >= min_year && candidate <= max_year) {
                for (size_t i = 0; i < total; ++i) {
                    const AnilistMedia *m = i < anilist_count ? &anilist_items[i] : &seasonal_items[i - anilist_count];
                    if (m->season_year == candidate) { found = candidate; break; }
                }
                if (found >= 0) break;
                candidate += step;
            }
            /* Cycle across the years that actually exist instead of falling
               back to ALL at either end of the available year range. */
            browse_year_filter = found >= 0 ? found : (step > 0 ? min_year : max_year);
        }
    } else {
        browse_year_filter = -1;
    }
    SDL_UnlockMutex(anilist_mutex);
}
static const AnilistMedia *browse_media_at(int index) {
    size_t total = anilist_count + seasonal_count;
    if (index < 0 || (size_t)index >= total || (size_t)index >= ANILIST_BROWSE_CAP)
        return NULL;
    return (size_t)index < anilist_count
        ? &anilist_items[index]
        : &seasonal_items[(size_t)index - anilist_count];
}

/* Stable insertion sort keeps AniList's original order for equal values.
   Call only while anilist_mutex is held. */
static int browse_media_precedes(const AnilistMedia *a, const AnilistMedia *b) {
    if (!a || !b) return a != NULL;
    if (browse_sort_mode == 1) {
        if (a->average_score != b->average_score)
            return a->average_score > b->average_score;
    } else if (browse_sort_mode == 2) {
        if (a->season_year != b->season_year)
            return a->season_year > b->season_year;
        if (a->average_score != b->average_score)
            return a->average_score > b->average_score;
    } else if (browse_sort_mode == 3) {
        const char *at = a->english[0] ? a->english : a->romaji;
        const char *bt = b->english[0] ? b->english : b->romaji;
        int order = strcasecmp(at, bt);
        if (order != 0) return order < 0;
    }
    return 0;
}

static void browse_sort_indices(int *indices, int count) {
    if (!indices || count < 2 || browse_sort_mode == 0) return;
    for (int i = 1; i < count; ++i) {
        int value = indices[i];
        const AnilistMedia *candidate = browse_media_at(value);
        int j = i;
        while (j > 0 && browse_media_precedes(candidate,
                                               browse_media_at(indices[j - 1]))) {
            indices[j] = indices[j - 1];
            --j;
        }
        indices[j] = value;
    }
}

static int browse_media_matches_filters(const AnilistMedia *media, const char *query) {
    static const char *formats[] = {"", "TV", "MOVIE", "OVA", "ONA", "SPECIAL"};
    if (!media) return 0;
    if (browse_media_type_filter > 0 && browse_media_type_filter < 6 &&
        strcasecmp(media->format, formats[browse_media_type_filter]) != 0)
        return 0;
    if (browse_genre_filter >= 0 && browse_genre_filter < BROWSE_GENRE_COUNT &&
        !browse_media_has_genre(media->genres, browse_genres[browse_genre_filter]))
        return 0;
    if (browse_year_filter >= 0 && media->season_year != browse_year_filter)
        return 0;
    return browse_media_matches_search(media, query);
}

static void activate_main_selection(void) {
    if (header_action_focus >= 0) {
        int action = header_action_focus; header_action_focus = -1;
        if (action == 0) open_search();
        else if (action == 1) notifications_open = 1;
        else { selected_nav = 4;
                profile_library_focus = 0;
                profile_watchlist_offset = 0;
                selected_item = 0; content_focus = 0; }
        return;
    }
    if (detail_open) {
        selected_episode_number = detail_episode_index + 1;
        scene = LP_SCENE_PLAYER;
        player_paused = 1;
        player_position = 0;
        return;
    }
    if (!content_focus) {
        content_focus = 1;
        selected_item = 0;
        return;
    }
    if (selected_nav == 3) {
        community_votes[selected_item % 3] =
            !community_votes[selected_item % 3];
        save_config();
    } else if (selected_nav == 4) {
        if (selected_item >= 3) {
            detail_episode_index = 0;
            detail_episode_page = 0;
            detail_open = 1;
        } else if (selected_item == 0) {
            scene = LP_SCENE_PROFILE_PICKER;
            selected_item = active_profile;
            content_focus = 0;
        } else if (selected_item == 1) {
            open_settings();
        } else {
            notifications_open = 1;
        }
    } else if (selected_nav == 0 && selected_item == 0) {
        scan_local_videos();
        scene = LP_SCENE_PLAYER;
        player_paused = 1;
        player_position = 0;
    } else {
        detail_episode_index = 0;
        detail_episode_page = 0;
        detail_open = 1;
    }
}

static void close_current_view(void) {
    if (manifest_editing) {
        snprintf(manifest_url, sizeof(manifest_url), "%s", manifest_original);
        manifest_editing = 0;
        SDL_StopTextInput();
    } else if (scene != LP_SCENE_MAIN) {
        scene = LP_SCENE_MAIN;
        content_focus = 0;
    } else if (settings_open) {
        close_settings();
    } else if (notifications_open) {
        notifications_open = 0;
    } else if (detail_open) {
        detail_open = 0;
    } else if (content_focus) {
        content_focus = 0;
    } else {
        selected_nav = 0;
        selected_item = 0;
    }
    /* Do not carry a held direction's repeat deadline across view changes. */
    direction_repeat(0);
}

static int stick_axis(uint8_t value) {
    /* DS4 stick samples are centered near 128. The old 45/210 thresholds
       required roughly two-thirds travel, making ordinary stick movement
       feel unresponsive. Keep a centered dead zone, then accept normal input. */
    if (value < 96) return -1;
    if (value > 160) return 1;
    return 0;
}

static int user_service_already_initialized(int result) {
    if (result == (int)ORBIS_USER_SERVICE_ERROR_ALREADY_INITIALIZED) return 1;
#ifdef SCE_USER_SERVICE_ERROR_ALREADY_INITIALIZED
    if (result == SCE_USER_SERVICE_ERROR_ALREADY_INITIALIZED) return 1;
#endif
    return 0;
}

static int pad_already_initialized(int result) {
#ifdef SCE_PAD_ERROR_ALREADY_INITIALIZED
    return result == SCE_PAD_ERROR_ALREADY_INITIALIZED;
#elif defined(ORBIS_PAD_ERROR_ALREADY_INITIALIZED)
    return result == ORBIS_PAD_ERROR_ALREADY_INITIALIZED;
#else
    (void)result;
    return 0;
#endif
}

static void initialize_dualshock4(void) {
    int32_t userId = ORBIS_USER_SERVICE_USER_ID_INVALID;
    int result;

    /* Controller support is optional: keep keyboard navigation available if
       the user service or controller cannot be opened. */
    lp_boot_log("calling sceUserServiceInitialize");
    result = sceUserServiceInitialize(NULL);
    if (result < 0 && !user_service_already_initialized(result)) {
        lp_boot_log("UserService init failed; controller disabled");
        SDL_Log("LunaPulse: user service init failed (%d); using SDL events",
                result);
        return;
    }
    lp_boot_log("UserService ready or already initialized");
    lp_boot_log("calling scePadInit");
    result = scePadInit();
    if (result < 0 && !pad_already_initialized(result)) {
        lp_boot_log("Pad init failed; controller disabled");
        SDL_Log("LunaPulse: pad init failed (%d); using SDL events", result);
        return;
    }
    lp_boot_log("Pad ready or already initialized");
    lp_boot_log("calling sceUserServiceGetInitialUser");
    result = sceUserServiceGetInitialUser(&userId);
    if (result < 0 || userId < 0 ||
        userId == ORBIS_USER_SERVICE_USER_ID_INVALID) {
        lp_boot_log("initial user lookup failed; controller disabled");
        SDL_Log("LunaPulse: initial user lookup failed (%d, user=%d); using SDL events",
                result, userId);
        return;
    }

    pad_user_id = userId;
    lp_boot_log("calling scePadOpen for verified active user");
    pad_handle = scePadOpen(userId, 0, 0, NULL);
    pad_retry_at = SDL_GetTicks() + 2000;
    if (pad_handle < 0) {
        lp_boot_log("scePadOpen failed; SDL events remain active");
        SDL_Log("LunaPulse: scePadOpen failed (%d); using SDL events",
                pad_handle);
        pad_handle = -1;
        return;
    }
    lp_boot_log("DualShock 4 opened");
    SDL_Log("LunaPulse: DualShock 4 connected");
}

static void handle_dualshock4(void) {
    OrbisPadData state;
    uint32_t pressed;
    int direction = 0;
    int horizontal_axis = 0;
    int vertical_axis = 0;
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
                browse_trigger_pending = 0;
                browse_trigger_pending_at = 0;
                repeated_direction = 0;
                direction_repeat_at = 0;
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
            browse_trigger_pending = 0;
            browse_trigger_pending_at = 0;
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

    /* Triangle is Search only on the normal main screen. Let modal views
       handle it themselves (close Search / finish manifest editing). */
    if ((pressed & ORBIS_PAD_BUTTON_TRIANGLE) &&
        scene == LP_SCENE_MAIN && !settings_open &&
        !notifications_open && !detail_open && !search_open) {
        open_search();
        return;
    }

    /* L2/R2 are analog triggers on a DS4; detect a deliberate pull once
       per press, independently of the digital shoulder button bits. */
    l2_pressed = state.analogButtons.l2 >= 150 ||
                 (state.buttons & ORBIS_PAD_BUTTON_L2) != 0;
    r2_pressed = state.analogButtons.r2 >= 150 ||
                 (state.buttons & ORBIS_PAD_BUTTON_R2) != 0;
    if (scene == LP_SCENE_MAIN && !settings_open && !notifications_open &&
        !detail_open && !search_open && selected_nav == 1 && content_focus) {
        Uint32 trigger_now = SDL_GetTicks();
        int l2_edge = l2_pressed && !previous_l2_pressed;
        int r2_edge = r2_pressed && !previous_r2_pressed;
        int both_pressed = l2_pressed && r2_pressed;
        int pending_valid = browse_trigger_pending != 0 &&
            (Uint32)(trigger_now - browse_trigger_pending_at) <= 250u;

        /* Briefly defer a lone trigger so an L2+R2 chord can be recognized
           without accidentally stepping the genre/year filter first. */
        if (both_pressed && ((l2_edge && r2_edge) || pending_valid)) {
            browse_year_mode = !browse_year_mode;
            browse_trigger_pending = 0;
            browse_trigger_pending_at = 0;
            repeated_direction = 0;
        } else if (browse_trigger_pending &&
                   (Uint32)(trigger_now - browse_trigger_pending_at) > 250u) {
            int step = browse_trigger_pending;
            browse_trigger_pending = 0;
            browse_trigger_pending_at = 0;
            if (browse_year_mode) {
                browse_cycle_year_filter(step);
            } else if (step < 0) {
                browse_genre_filter = browse_genre_filter < 0
                    ? BROWSE_GENRE_COUNT - 1
                    : (browse_genre_filter + BROWSE_GENRE_COUNT - 1) %
                      BROWSE_GENRE_COUNT;
            } else {
                browse_genre_filter = browse_genre_filter < 0
                    ? 0 : (browse_genre_filter + 1) % BROWSE_GENRE_COUNT;
            }
            reset_browse_search_selection();
            repeated_direction = 0;
        } else if (!browse_trigger_pending && (l2_edge || r2_edge)) {
            browse_trigger_pending = l2_edge ? -1 : 1;
            browse_trigger_pending_at = trigger_now;
        }
    } else {
        browse_trigger_pending = 0;
        browse_trigger_pending_at = 0;
        if (scene == LP_SCENE_MAIN && !settings_open && !notifications_open &&
            !detail_open && !search_open && l2_pressed && !previous_l2_pressed) {
            move_nav(-1);
            repeated_direction = 0;
        } else if (scene == LP_SCENE_MAIN && !settings_open &&
                   !notifications_open && !detail_open && !search_open &&
                   r2_pressed && !previous_r2_pressed) {
            move_nav(1);
            repeated_direction = 0;
        }
    }
    previous_l2_pressed = l2_pressed;
    previous_r2_pressed = r2_pressed;

    if (scene != LP_SCENE_MAIN || settings_open || notifications_open) {
        int vertical = stick_axis(state.leftStick.y);
        int horizontal = stick_axis(state.leftStick.x);
        if (vertical == 0) vertical = stick_axis(state.rightStick.y);
        if (horizontal == 0) horizontal = stick_axis(state.rightStick.x);
        if (state.buttons & ORBIS_PAD_BUTTON_UP) vertical = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_DOWN) vertical = 1;
        if (state.buttons & ORBIS_PAD_BUTTON_LEFT) horizontal = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_RIGHT) horizontal = 1;
        direction = direction_repeat(vertical ? vertical * 2 : horizontal);
        if (scene == LP_SCENE_PROFILE_PICKER) {
            if (direction == -1 || direction == 1) {
                selected_item = (selected_item + direction + 3) % 3;
            } else if (direction == -2 || direction == 2) {
                selected_item = (selected_item + (direction < 0 ? 2 : 1)) % 3;
            }
            if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                active_profile = selected_item;
                save_config();
                scene = LP_SCENE_MAIN;
                selected_nav = 4;
                profile_library_focus = 0;
                profile_watchlist_offset = 0;
                selected_item = 0;
                content_focus = 0;
                direction_repeat(0);
            }
            if (pressed & ORBIS_PAD_BUTTON_CIRCLE) close_current_view();
        } else if (scene == LP_SCENE_PLAYER) {
            if ((direction == -2 || direction == 2) && local_video_count > 0) {
                int step = direction < 0 ? -1 : 1;
                selected_video = (selected_video + step +
                                  (int)local_video_count) %
                                 (int)local_video_count;
            }
            if (direction == -1 || direction == 1) {
                player_position += direction * 5;
                if (player_position < 0) player_position = 0;
                if (player_position > 100) player_position = 100;
            }
            if (pressed & ORBIS_PAD_BUTTON_CROSS)
                player_paused = !player_paused;
            if (pressed & ORBIS_PAD_BUTTON_CIRCLE) close_current_view();
        } else if (settings_open) {
            if (manifest_editing) {
                if (direction) {
                    move_manifest_focus(
                        (direction == -2 || direction == 2)
                            ? direction / 2 : direction,
                        direction == -2 || direction == 2);
                }
                if (pressed & ORBIS_PAD_BUTTON_CROSS) append_manifest_key();
                if (pressed & ORBIS_PAD_BUTTON_SQUARE) {
                    size_t used = strlen(manifest_url);
                    if (used) manifest_url[used - 1] = '\0';
                }
                if (pressed & ORBIS_PAD_BUTTON_TRIANGLE)
                    finish_manifest_edit();
                if (pressed & ORBIS_PAD_BUTTON_CIRCLE) close_current_view();
            } else {
                static const int category_counts[6] = {3, 4, 3, 3, 3, 3};
                if (pressed & ORBIS_PAD_BUTTON_L1) {
                    settings_category = (settings_category + 5) % 6;
                    settings_focus = 0;
                }
                if (pressed & ORBIS_PAD_BUTTON_R1) {
                    settings_category = (settings_category + 1) % 6;
                    settings_focus = 0;
                }
                if (direction == -2 || direction == 2)
                    settings_focus = (settings_focus + (direction < 0 ? category_counts[settings_category] - 1 : 1)) % category_counts[settings_category];
                if (direction == -1 || direction == 1) {
                    static const int map[6][4] = {{18,4,3,-1},{5,6,2,9},{11,7,8,-1},{0,1,10,-1},{12,13,14,-1},{15,16,17,-1}};
                    toggle_setting(map[settings_category][settings_focus], direction);
                }
                if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                    static const int map[6][4] = {{18,4,3,-1},{5,6,2,9},{11,7,8,-1},{0,1,10,-1},{12,13,14,-1},{15,16,17,-1}};
                    toggle_setting(map[settings_category][settings_focus], 0);
                }
                if (pressed & ORBIS_PAD_BUTTON_CIRCLE) close_settings();
            }
            if (pressed & ORBIS_PAD_BUTTON_OPTIONS) close_settings();
        } else if (notifications_open) {
            if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                activate_update_action();
                direction_repeat(0);
            }
            if (pressed & (ORBIS_PAD_BUTTON_CIRCLE | ORBIS_PAD_BUTTON_OPTIONS)) {
                notifications_open = 0;
                direction_repeat(0);
            }
        }
        return;
    }

    if (search_open) {
        if (pressed & (ORBIS_PAD_BUTTON_CIRCLE | ORBIS_PAD_BUTTON_TRIANGLE))
            close_search();
        if (pressed & ORBIS_PAD_BUTTON_CROSS) close_search();
        return;
    }

    /* Episode grid navigation has priority while Title Details is open. */
    if (detail_open) {
        horizontal_axis = stick_axis(state.leftStick.x);
        if (!horizontal_axis) horizontal_axis = stick_axis(state.rightStick.x);
        vertical_axis = stick_axis(state.leftStick.y);
        if (!vertical_axis) vertical_axis = stick_axis(state.rightStick.y);
        if (state.buttons & ORBIS_PAD_BUTTON_LEFT) horizontal_axis = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_RIGHT) horizontal_axis = 1;
        if (state.buttons & ORBIS_PAD_BUTTON_UP) vertical_axis = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_DOWN) vertical_axis = 1;
        direction = direction_repeat(horizontal_axis ? horizontal_axis :
                                     (vertical_axis ? vertical_axis * 2 : 0));
        if (direction == -1) detail_move_episode(-1, 0);
        else if (direction == 1) detail_move_episode(1, 0);
        else if (direction == -2) detail_move_episode(0, -1);
        else if (direction == 2) detail_move_episode(0, 1);
        if (pressed & ORBIS_PAD_BUTTON_L1) detail_change_page(-1);
        if (pressed & ORBIS_PAD_BUTTON_R1) detail_change_page(1);
        if (pressed & ORBIS_PAD_BUTTON_CROSS) activate_main_selection();
        if (pressed & ORBIS_PAD_BUTTON_SQUARE) {
            toggle_selected_watchlist();
            /* Removing a Profile title from its details overlay changes the
               visible watchlist length too; keep the underlying selection valid. */
            if (selected_nav == 4) {
                int count = content_item_count();
                if (count <= 3) {
                    profile_library_focus = 0;
                    selected_item = 0;
                    profile_watchlist_offset = 0;
                } else if (selected_item >= count) {
                    selected_item = count - 1;
                    if (selected_item - 3 < profile_watchlist_offset)
                        profile_watchlist_offset = selected_item - 3;
                }
            }
        }
        if (pressed & ORBIS_PAD_BUTTON_CIRCLE) close_current_view();
        if (pressed & ORBIS_PAD_BUTTON_OPTIONS) open_settings();
        return;
    }

    /* Browse uses L1/R1 to cycle supported media-format filters while
       the poster grid is focused; elsewhere shoulders retain tab navigation. */
    if (!detail_open && selected_nav == 1 && content_focus &&
        (pressed & (ORBIS_PAD_BUTTON_L1 | ORBIS_PAD_BUTTON_R1))) {
        int step = (pressed & ORBIS_PAD_BUTTON_R1) ? 1 : -1;
        browse_media_type_filter = (browse_media_type_filter + step + 6) % 6;
        reset_browse_search_selection();
        repeated_direction = 0;
    } else if (!detail_open && selected_nav == 3 &&
        (pressed & (ORBIS_PAD_BUTTON_L1 | ORBIS_PAD_BUTTON_R1))) {
        community_tab = (pressed & ORBIS_PAD_BUTTON_R1) ? 1 : 0;
        selected_item = 0;
    } else if (!detail_open && (pressed & ORBIS_PAD_BUTTON_L1)) {
        move_nav(-1);
        repeated_direction = 0;
    } else if (!detail_open && (pressed & ORBIS_PAD_BUTTON_R1)) {
        move_nav(1);
        repeated_direction = 0;
    }

    /* Square cycles Browse ordering without changing active filters. */
    if (scene == LP_SCENE_MAIN && !settings_open && !notifications_open &&
        !detail_open && !search_open && selected_nav == 1 && content_focus &&
        (pressed & ORBIS_PAD_BUTTON_SQUARE)) {
        browse_sort_mode = (browse_sort_mode + 1) % 4;
        reset_browse_search_selection();
        browse_scroll_y = 0;
        repeated_direction = 0;
    }

    /* D-pad and left-stick navigation share the same repeat behavior.
       Home/Browse use horizontal poster movement while focused; the other
       views use vertical list movement. In the header, left/right changes tabs. */
    if (selected_nav == 0 && !detail_open) {
        horizontal_axis = stick_axis(state.leftStick.x);
        /* Home navigation reads the left stick only. Mixing the right stick
           into focus movement made small camera-stick drift move the page
           between vertical focus zones while the user was scrolling. */
        vertical_axis = stick_axis(state.leftStick.y);
        if (state.buttons & ORBIS_PAD_BUTTON_LEFT) direction = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_RIGHT) direction = 1;
        else if (state.buttons & ORBIS_PAD_BUTTON_UP) direction = -2;
        else if (state.buttons & ORBIS_PAD_BUTTON_DOWN) direction = 2;
        else if (horizontal_axis) direction = horizontal_axis;
        else if (vertical_axis) direction = vertical_axis < 0 ? -2 : 2;
        direction = direction_repeat(direction);
        if (direction == -1 || direction == 1) {
            if (home_focus_zone == 0) move_nav(direction);
            else home_horizontal_focus(direction);
        } else if (direction == -2) home_vertical_focus(-1);
        else if (direction == 2) home_vertical_focus(1);
    } else if (content_focus && !detail_open && selected_nav == 1) {
        horizontal_axis = stick_axis(state.leftStick.x);
        if (!horizontal_axis) horizontal_axis = stick_axis(state.rightStick.x);
        vertical_axis = stick_axis(state.leftStick.y);
        if (!vertical_axis) vertical_axis = stick_axis(state.rightStick.y);
        if (state.buttons & ORBIS_PAD_BUTTON_LEFT) direction = -1;
        else if (state.buttons & ORBIS_PAD_BUTTON_RIGHT) direction = 1;
        else if (state.buttons & ORBIS_PAD_BUTTON_UP) direction = -2;
        else if (state.buttons & ORBIS_PAD_BUTTON_DOWN) direction = 2;
        else if (horizontal_axis) direction = horizontal_axis;
        else if (vertical_axis) direction = vertical_axis < 0 ? -2 : 2;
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
        if (selected_nav == 4) {
            int horizontal = stick_axis(state.leftStick.x);
            if (horizontal == 0) horizontal = stick_axis(state.rightStick.x);
            if (state.buttons & ORBIS_PAD_BUTTON_LEFT) horizontal = -1;
            else if (state.buttons & ORBIS_PAD_BUTTON_RIGHT) horizontal = 1;
            if (horizontal) {
                /* Keep the repeat gate intact while a horizontal direction is
                   held; resetting it here made Profile panel focus move every
                   frame instead of honoring the shared repeat delay. */
                horizontal = direction_repeat(horizontal);
                if (horizontal) {
                    profile_library_focus = horizontal > 0;
                    if (profile_library_focus) {
                        if (content_item_count() > 3 && selected_item < 3)
                            selected_item = 3;
                    } else if (selected_item >= 3) {
                        selected_item = 0;
                    }
                }
            } else if (direction) {
                direction = direction_repeat(direction);
                if (direction) move_content(direction);
            } else {
                direction_repeat(0);
            }
        } else {
            direction = direction_repeat(direction);
            if (direction) move_content(direction);
        }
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
        if (direction > 0 && selected_nav == NAV_COUNT - 1 && header_action_focus < 0) { header_action_focus = 0; direction_repeat(0); }
        else if (direction > 0 && header_action_focus >= 0) header_action_focus = (header_action_focus + 1) % 3;
        else if (direction < 0 && header_action_focus >= 0) { if (header_action_focus == 0) { header_action_focus = -1; selected_nav = NAV_COUNT - 1; } else --header_action_focus; }
        else if (direction) move_nav(direction);
        else if ((state.buttons & ORBIS_PAD_BUTTON_DOWN) || vertical_axis > 0) {
            if (header_action_focus == 0) {
                open_search();
            } else if (header_action_focus == 1) {
                notifications_open = 1;
                header_action_focus = -1;
            } else if (header_action_focus == 2) {
                selected_nav = 4;
                header_action_focus = -1;
                profile_library_focus = 0;
                profile_watchlist_offset = 0;
                selected_item = 0;
            } else {
                content_focus = 1;
                selected_item = 0;
            }
            direction_repeat(0);
        }
    } else {
        direction_repeat(0);
    }

    /* Triangle refreshes AniList or opens the local-player HUD from details.
       Square saves a focused title; Options opens Settings and R3 opens alerts. */
    /* The touchpad click is not a navigation input; Triangle is Search. */

    if (pressed & ORBIS_PAD_BUTTON_CROSS) {
        activate_main_selection();
        /* A selection can enter a modal/detail/player scene. Start its
           navigation with a fresh repeat delay instead of inheriting a
           direction that was held on the previous screen. */
        direction_repeat(0);
    }
    if (pressed & ORBIS_PAD_BUTTON_SQUARE) {
        if (content_focus && !detail_open) {
            /* Browse reserves Square for its sort cycle above; do not
               also toggle the selected anime's watchlist state here. */
            if (selected_nav != 1 && selected_nav != 4) {
                toggle_selected_watchlist();
            } else if (selected_nav == 4 && profile_library_focus && selected_item >= 3) {
                toggle_selected_watchlist();
                {
                    int count = content_item_count();
                    if (count <= 3) {
                        profile_library_focus = 0;
                        selected_item = 0;
                        profile_watchlist_offset = 0;
                    } else if (selected_item >= count) {
                        selected_item = count - 1;
                        if (selected_item - 3 < profile_watchlist_offset)
                            profile_watchlist_offset = selected_item - 3;
                    }
                }
            }
        }
    }
    if (pressed & ORBIS_PAD_BUTTON_CIRCLE) {
        close_current_view();
    }
    if (pressed & ORBIS_PAD_BUTTON_OPTIONS) {
        open_settings();
        direction_repeat(0);
    }
    if (pressed & ORBIS_PAD_BUTTON_L3) {
        detail_open = 0;
        content_focus = 0;
        selected_nav = 0;
        header_action_focus = -1;
        profile_library_focus = 0;
        profile_watchlist_offset = 0;
        home_focus_zone = 0;
        home_scroll_y = 0;
        browse_scroll_y = 0;
        selected_item = 0;
        direction_repeat(0);
    }
    if (pressed & ORBIS_PAD_BUTTON_R3) {
        notifications_open = 1;
        direction_repeat(0);
    }
}
/* Keep Browse focus on the first visible result in the active filtered/sorted order. */
static void reset_browse_search_selection(void) {
    if (selected_nav != 1) return;
    selected_item = 0;
    browse_scroll_y = 0;
    if ((browse_search_query_is_empty(search_query) &&
         browse_media_type_filter == 0 && browse_genre_filter < 0 &&
         browse_year_filter < 0 && browse_sort_mode == 0) || !anilist_mutex)
        return;
    if (SDL_LockMutex(anilist_mutex) != 0) return;
    {
        size_t total = anilist_count + seasonal_count;
        int ordered[ANILIST_BROWSE_CAP];
        int ordered_count = 0;
        if (total > ANILIST_BROWSE_CAP)
            total = ANILIST_BROWSE_CAP;
        for (size_t i = 0; i < total; ++i) {
            const AnilistMedia *media = browse_media_at((int)i);
            if (browse_media_matches_filters(media, search_query))
                ordered[ordered_count++] = (int)i;
        }
        browse_sort_indices(ordered, ordered_count);
        if (ordered_count > 0)
            selected_item = ordered[0];
    }
    SDL_UnlockMutex(anilist_mutex);
}

static void handle_events(void) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) running = 0;
        if (event.type == SDL_MOUSEMOTION || event.type == SDL_MOUSEBUTTONDOWN ||
            event.type == SDL_MOUSEBUTTONUP || event.type == SDL_MOUSEWHEEL ||
            event.type == SDL_FINGERDOWN || event.type == SDL_FINGERMOTION ||
            event.type == SDL_FINGERUP) continue;
        if (event.type == SDL_TEXTINPUT && search_open) {
            size_t used = strlen(search_query);
            size_t incoming = strlen(event.text.text);
            if (used < sizeof(search_query) - 1 && incoming > 0) {
                size_t available = sizeof(search_query) - used - 1;
                size_t append = incoming < available ? incoming : available;
                /* SDL text input is UTF-8. If the buffer fills mid-character,
                   back up to the previous complete codepoint before copying. */
                while (append < incoming && append > 0 &&
                       (((unsigned char)event.text.text[append] & 0xC0u) == 0x80u))
                    --append;
                if (append > 0) {
                    memcpy(search_query + used, event.text.text, append);
                    search_query[used + append] = '\0';
                    reset_browse_search_selection();
                }
            }
        }
        if (event.type == SDL_TEXTINPUT && manifest_editing) {
            for (const unsigned char *p =
                     (const unsigned char *)event.text.text; *p; ++p) {
                size_t used = strlen(manifest_url);
                if (used + 1 >= sizeof(manifest_url)) break;
                if (isalnum(*p) || strchr(":/._-?&=%+#", *p)) {
                    manifest_url[used] = (char)*p;
                    manifest_url[used + 1] = '\0';
                    manifest_validation_error = 0;
                }
            }
        }
        if (event.type == SDL_KEYDOWN && !event.key.repeat) {
            if (scene == LP_SCENE_PROFILE_PICKER) {
                if (event.key.keysym.sym == SDLK_LEFT ||
                    event.key.keysym.sym == SDLK_RIGHT ||
                    event.key.keysym.sym == SDLK_UP ||
                    event.key.keysym.sym == SDLK_DOWN) {
                    int delta = (event.key.keysym.sym == SDLK_LEFT ||
                                 event.key.keysym.sym == SDLK_UP) ? -1 : 1;
                    selected_item = (selected_item + delta + 3) % 3;
                } else if (event.key.keysym.sym == SDLK_RETURN ||
                           event.key.keysym.sym == SDLK_SPACE) {
                    active_profile = selected_item;
                    save_config();
                    scene = LP_SCENE_MAIN;
                    selected_nav = 4;
                profile_library_focus = 0;
                profile_watchlist_offset = 0;
                selected_item = 0;
                    content_focus = 0;
                } else if (event.key.keysym.sym == SDLK_ESCAPE ||
                           event.key.keysym.sym == SDLK_BACKSPACE) {
                    close_current_view();
                }
                continue;
            }
            if (scene == LP_SCENE_PLAYER) {
                if (event.key.keysym.sym == SDLK_UP ||
                    event.key.keysym.sym == SDLK_DOWN) {
                    if (local_video_count > 0) {
                        int delta = event.key.keysym.sym == SDLK_UP ? -1 : 1;
                        selected_video = (selected_video + delta +
                                          (int)local_video_count) %
                                         (int)local_video_count;
                    }
                } else if (event.key.keysym.sym == SDLK_LEFT ||
                           event.key.keysym.sym == SDLK_RIGHT) {
                    player_position += event.key.keysym.sym == SDLK_LEFT ? -5 : 5;
                    if (player_position < 0) player_position = 0;
                    if (player_position > 100) player_position = 100;
                } else if (event.key.keysym.sym == SDLK_SPACE ||
                           event.key.keysym.sym == SDLK_RETURN) {
                    player_paused = !player_paused;
                } else if (event.key.keysym.sym == SDLK_ESCAPE ||
                           event.key.keysym.sym == SDLK_BACKSPACE) {
                    close_current_view();
                }
                continue;
            }
            if (settings_open) {
                switch (event.key.keysym.sym) {
                    case SDLK_UP:
                    case SDLK_DOWN: {
                        int delta = event.key.keysym.sym == SDLK_UP ? -1 : 1;
                        if (manifest_editing) {
                            move_manifest_focus(delta, 1);
                        } else {
                            static const int category_counts[6] = {3, 4, 3, 3, 3, 3};
                            settings_focus = (settings_focus + delta + category_counts[settings_category]) % category_counts[settings_category];
                        }
                        break;
                    }
                    case SDLK_LEFT:
                    case SDLK_RIGHT:
                        if (manifest_editing) {
                            move_manifest_focus(
                                event.key.keysym.sym == SDLK_LEFT ? -1 : 1, 0);
                        } else {
                            static const int map[6][4] = {{18,4,3,-1},{5,6,2,9},{11,7,8,-1},{0,1,10,-1},{12,13,14,-1},{15,16,17,-1}};
                            toggle_setting(map[settings_category][settings_focus], event.key.keysym.sym == SDLK_LEFT ? -1 : 1);
                        }
                        break;
                    case SDLK_RETURN:
                    case SDLK_SPACE:
                        if (manifest_editing) {
                            finish_manifest_edit();
                        } else {
                            static const int map[6][4] = {{18,4,3,-1},{5,6,2,9},{11,7,8,-1},{0,1,10,-1},{12,13,14,-1},{15,16,17,-1}};
                            toggle_setting(map[settings_category][settings_focus], 0);
                        }
                        break;
                    case SDLK_PAGEUP:
                    case SDLK_PAGEDOWN:
                        if (!manifest_editing) {
                            settings_category = (settings_category +
                                (event.key.keysym.sym == SDLK_PAGEUP ? 5 : 1)) % 6;
                            settings_focus = 0;
                        }
                        break;
                    case SDLK_BACKSPACE:
                        if (manifest_editing) {
                            size_t used = strlen(manifest_url);
                            if (used) manifest_url[used - 1] = '\0';
                            manifest_validation_error = 0;
                        } else {
                            close_settings();
                        }
                        break;
                    case SDLK_ESCAPE:
                        close_current_view();
                        break;
                    default: break;
                }
                continue;
            }
            if (notifications_open) {
                if (event.key.keysym.sym == SDLK_RETURN ||
                    event.key.keysym.sym == SDLK_SPACE) {
                    activate_update_action();
                } else if (event.key.keysym.sym == SDLK_ESCAPE ||
                           event.key.keysym.sym == SDLK_BACKSPACE) {
                    notifications_open = 0;
                    direction_repeat(0);
                }
                continue;
            }
            if (search_open) {
                if (event.key.keysym.sym == SDLK_ESCAPE) close_search();
                else if (event.key.keysym.sym == SDLK_BACKSPACE) {
                    size_t used = strlen(search_query);
                    if (used > 0) {
                        size_t start = used - 1;
                        /* SDL_TEXTINPUT appends UTF-8. Remove the complete
                           final codepoint instead of leaving broken bytes. */
                        while (start > 0 &&
                               (((unsigned char)search_query[start] & 0xC0u) == 0x80u))
                            --start;
                        search_query[start] = '\0';
                        reset_browse_search_selection();
                    }
                } else if (event.key.keysym.sym == SDLK_RETURN) close_search();
                continue;
            }
            if (detail_open && (event.key.keysym.sym == SDLK_PAGEUP ||
                                event.key.keysym.sym == SDLK_PAGEDOWN)) {
                detail_change_page(event.key.keysym.sym == SDLK_PAGEUP ? -1 : 1);
                continue;
            }
            switch (event.key.keysym.sym) {
                case SDLK_ESCAPE:
                case SDLK_BACKSPACE:
                    close_current_view();
                    break;
                case SDLK_LEFT:
                case SDLK_RIGHT:
                    if (detail_open) {
                        detail_move_episode(event.key.keysym.sym == SDLK_LEFT ? -1 : 1, 0);
                        break;
                    }
                    if (content_focus && selected_nav == 4) {
                        int step = event.key.keysym.sym == SDLK_LEFT ? -1 : 1;
                        profile_library_focus = step > 0;
                        if (profile_library_focus) {
                            if (content_item_count() > 3 && selected_item < 3)
                                selected_item = 3;
                        } else if (selected_item >= 3) {
                            selected_item = 0;
                        }
                    } else if (selected_nav == 0 && content_focus)
                        home_horizontal_focus(event.key.keysym.sym == SDLK_LEFT ? -1 : 1);
                    else if (content_focus && selected_nav == 1)
                        move_content(event.key.keysym.sym == SDLK_LEFT ? -1 : 1);
                    else if (content_focus && selected_nav == 3)
                        community_tab = event.key.keysym.sym == SDLK_RIGHT ? 1 : 0;
                    else if (!content_focus) {
                        int step = event.key.keysym.sym == SDLK_LEFT ? -1 : 1;
                        if (step > 0 && selected_nav == NAV_COUNT - 1 && header_action_focus < 0) header_action_focus = 0;
                        else if (header_action_focus >= 0 && step > 0) header_action_focus = (header_action_focus + 1) % 3;
                        else if (header_action_focus >= 0 && step < 0) { if (header_action_focus == 0) { header_action_focus = -1; selected_nav = NAV_COUNT - 1; } else --header_action_focus; }
                        else move_nav(step);
                    }
                    break;
                case SDLK_UP:
                case SDLK_DOWN:
                    if (detail_open) {
                        detail_move_episode(0, event.key.keysym.sym == SDLK_UP ? -1 : 1);
                        break;
                    }
                    if (!content_focus && header_action_focus >= 0 && event.key.keysym.sym == SDLK_DOWN) {
                        int action = header_action_focus;
                        header_action_focus = -1;
                        if (action == 0) {
                            open_search();
                        } else if (action == 1) {
                            notifications_open = 1;
                        } else {
                            selected_nav = 4;
                            profile_library_focus = 0;
                            profile_watchlist_offset = 0;
                            selected_item = 0;
                            content_focus = 0;
                        }
                    } else if (!content_focus && header_action_focus >= 0) {
                        /* Header action focus is horizontal; Up must not move
                           the underlying page or change its selected tab. */
                        break;
                    } else if (selected_nav == 0)
                        home_vertical_focus(event.key.keysym.sym == SDLK_UP ? -1 : 1);
                    else if (content_focus)
                        move_content_grid(0, event.key.keysym.sym == SDLK_UP ? -1 : 1);
                    else
                        move_nav(event.key.keysym.sym == SDLK_UP ? -1 : 1);
                    break;
                case SDLK_r:
                    request_anilist_refresh();
                    break;
                case SDLK_n:
                    notifications_open = 1;
                    break;
                case SDLK_o:
                    open_settings();
                    break;
                case SDLK_RETURN:
                case SDLK_SPACE:
                    activate_main_selection();
                    break;
                case SDLK_f:
                    open_search();
                    break;
                case SDLK_t:
                    if (detail_open && selected_nav < 3) {
                        scan_local_videos();
                        scene = LP_SCENE_PLAYER;
                    } else {
                        request_anilist_refresh();
                    }
                    break;
                default: break;
            }
        }
    }
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    lp_boot_log_init();
    lp_boot_log("config directory and boot logger initialized");

    /* Keep startup deliberately minimal while diagnosing PS4 launch freezes.
       Do not initialize SDL game-controller or audio subsystems here. */
    lp_boot_log("using SDL window renderer; no software-only hint");
    lp_boot_log("calling SDL_Init(SDL_INIT_VIDEO)");
    SDL_Log("LunaPulse: entering SDL_Init");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        lp_boot_log("FAIL: SDL_Init(SDL_INIT_VIDEO)");
        SDL_Log("LunaPulse: SDL video initialization failed: %s", SDL_GetError());
        SDL_Quit();
        lp_boot_log_close();
        return 1;
    }
    lp_boot_log("SDL video initialized");

    lp_log_init();
    lp_boot_log("creating boot-log mutex");
    boot_log_mutex = SDL_CreateMutex();
    if (!boot_log_mutex)
        lp_boot_log("boot-log mutex unavailable; stdio remains line-flushed");
    SDL_Log("Startup stage: SDL video initialized");

    /* Create a renderer attached to the PS4 window so SDL_RenderPresent
       submits frames through the active video backend, not an off-screen
       SDL_Surface. Prefer accelerated/vsync, then try SDL's default flags. */
    lp_boot_log("calling SDL_CreateWindow");
    SDL_Log("Startup stage: creating window");
    SDL_Window *window = SDL_CreateWindow(
        "LunaPulse", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        SCREEN_W, SCREEN_H, 0
    );
    if (!window) {
        lp_boot_log("FAIL: SDL_CreateWindow");
        SDL_Log("LunaPulse: window creation failed: %s", SDL_GetError());
        lp_log_shutdown();
        SDL_Quit();
        return 2;
    }
    lp_boot_log("SDL window created");

    SDL_Log("Startup stage: window created");
    lp_boot_log("calling SDL_CreateRenderer accelerated+vsync");
    SDL_Renderer *renderer = SDL_CreateRenderer(
        window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) {
        char error[256];
        snprintf(error, sizeof(error), "%s", SDL_GetError());
        SDL_Log("LunaPulse: accelerated renderer unavailable: %s", error);
        lp_boot_log("SDL_CreateRenderer accelerated+vsync failed; trying default flags");
        renderer = SDL_CreateRenderer(window, -1, 0);
    }
    if (!renderer) {
        lp_boot_log("FAIL: SDL_CreateRenderer accelerated and default paths");
        SDL_Log("LunaPulse: window renderer creation failed: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        lp_log_shutdown();
        SDL_Quit();
        return 4;
    }

    {
        SDL_RendererInfo info;
        memset(&info, 0, sizeof(info));
        if (SDL_GetRendererInfo(renderer, &info) == 0) {
            char renderer_info[256];
            snprintf(renderer_info, sizeof(renderer_info),
                     "RENDERER: name=%s flags=0x%08x",
                     info.name ? info.name : "(unnamed)",
                     (unsigned int)info.flags);
            lp_boot_log(renderer_info);
            SDL_Log("LunaPulse: renderer=%s flags=0x%08x",
                    info.name ? info.name : "(unnamed)",
                    (unsigned int)info.flags);
        } else {
            SDL_Log("LunaPulse: SDL_GetRendererInfo failed: %s", SDL_GetError());
            lp_boot_log("RENDERER: SDL_GetRendererInfo failed");
        }
    }
    lp_boot_log("window renderer created");

    /* Present a native first-light frame immediately, before fonts, artwork,
       or catalog work. SDL_RenderPresent now targets the window renderer. */
    lp_boot_log("BOOT FRAME: drawing obsidian startup background");
    SDL_SetRenderDrawColor(renderer, 11, 13, 18, 255);
    if (SDL_RenderClear(renderer) != 0) {
        lp_boot_log("FAIL: BOOT FRAME SDL_RenderClear");
        SDL_Log("LunaPulse: initial renderer clear failed: %s", SDL_GetError());
    } else {
        lp_boot_log("BOOT FRAME: SDL_RenderClear returned");
        SDL_RenderPresent(renderer);
        lp_boot_log("BOOT FRAME: window renderer presented");
    }

    SDL_Log("Startup stage: window renderer created");
    /* A missing font or artwork decoder must not prevent the native UI from
       starting; catalog networking is launched on the owned worker below. */
    lp_boot_log("initializing native font atlas");
    if (lp_font_init(renderer) != 0)
        SDL_Log("LunaPulse: Inter font unavailable; text rendering disabled");
    else
        SDL_Log("Startup stage: Inter font initialized");
    lp_boot_log("font initialization returned");
    lp_boot_log("loading AniList ID watchlist");
    load_watchlist_ids();
    SDL_Log("Startup stage: AniList ID watchlist loaded (%u titles)",
            (unsigned int)watchlist_ids_count);
    lp_boot_log("loading local JSON settings");
    load_config();
    lp_boot_log("scanning local video directories");
    scan_local_videos();
    SDL_Log("Startup stage: local settings and video scan complete");
    lp_boot_log("creating AniList mutex");
    anilist_mutex = SDL_CreateMutex();
    if (!anilist_mutex)
        SDL_Log("LunaPulse: AniList mutex unavailable: %s", SDL_GetError());
    if (lp_updater_init() != 0)
        SDL_Log("LunaPulse: native updater could not initialize");

    lp_boot_log("initializing optional DualShock 4 input");
    initialize_dualshock4();
    lp_boot_log("AniList worker deferred until first frame is presented");
    lp_boot_log("entering render/input loop");
    SDL_Log("Startup stage: entering main loop");
    {
        Uint32 last_heartbeat = SDL_GetTicks();
        unsigned int frame_count = 0;
        unsigned int startup_frame = 0;
        int anilist_refresh_started = 0;
        int updater_exit_seen = 0;
        Uint32 last_clock_tick = SDL_GetTicks();
        Uint32 fps_window_start = last_clock_tick;
        unsigned int fps_window_frames = 0;
        Uint64 next_frame = SDL_GetPerformanceCounter();
        Uint64 frame_ticks = SDL_GetPerformanceFrequency() / 60;
        uint64_t last_ui_signature = UINT64_MAX;
        while (running) {
            uint64_t current_ui_signature;
            Uint64 now;
            ++frame_count;
            ++startup_frame;
            if (startup_frame <= 3) {
                char checkpoint[48];
                snprintf(checkpoint, sizeof(checkpoint),
                         "FRAME %u: input", startup_frame);
                lp_boot_log(checkpoint);
            }
            if (SDL_GetTicks() - last_heartbeat >= 10000) {
                SDL_Log("Heartbeat: frames=%u nav=%d selected=%d focus=%d",
                        frame_count, selected_nav, selected_item, content_focus);
                frame_count = 0;
                last_heartbeat = SDL_GetTicks();
            }
            handle_events();
            handle_dualshock4();
            reap_cover_reload_worker();
            update_focused_banner();
            maybe_request_trending_page();
            if (anilist_refresh_started && !update_check_started) {
                int catalog_ready = anilist_mutex ? 0 : 1;
                if (anilist_mutex && SDL_TryLockMutex(anilist_mutex) == 0) {
                    catalog_ready = !anilist_loading;
                    SDL_UnlockMutex(anilist_mutex);
                }
                if (catalog_ready) {
                    /* Diagnostic isolation: do not start the automatic
                       updater worker after AniList completes. Manual update
                       checks remain available through the UI. */
                    lp_boot_log("DIAGNOSTIC: automatic updater check skipped");
                    update_check_started = 1;
                }
            }
            /* Present the update prompt automatically once per session.
               Closing Notifications with Circle/Escape is the Later action. */
            if (!update_prompt_shown) {
                LpUpdateSnapshot update_snapshot;
                lp_updater_get_snapshot(&update_snapshot);
                if (update_snapshot.state == LP_UPDATE_AVAILABLE) {
                    notifications_open = 1;
                    update_prompt_shown = 1;
                }
            }
            if (!updater_exit_seen && lp_updater_should_exit()) {
                updater_exit_seen = 1;
                running = 0;
            }
            {
                /* Move the catalog by a whole-pixel row offset. Four-pixel
                   easing keeps motion smooth without fractional text positions. */
                int target_scroll = (selected_nav == 0 && home_focus_zone == 4) ? 320 : 0;
                int browse_position = selected_item;
                if (selected_nav == 1 && (!browse_search_query_is_empty(search_query) || browse_media_type_filter != 0 || browse_genre_filter >= 0 || browse_year_filter >= 0 || browse_sort_mode != 0) && anilist_mutex) {
                    int visible_position = 0;
                    int found_position = -1;
                    if (SDL_LockMutex(anilist_mutex) == 0) {
                        size_t total = anilist_count + seasonal_count;
                        if (total > ANILIST_BROWSE_CAP)
                            total = ANILIST_BROWSE_CAP;
                        int ordered[ANILIST_BROWSE_CAP];
                        int ordered_count = 0;
                        for (size_t i = 0; i < total; ++i) {
                            const AnilistMedia *media = browse_media_at((int)i);
                            if (browse_media_matches_filters(media, search_query))
                                ordered[ordered_count++] = (int)i;
                        }
                        browse_sort_indices(ordered, ordered_count);
                        for (int i = 0; i < ordered_count; ++i) {
                            if (ordered[i] == selected_item) {
                                found_position = visible_position;
                                break;
                            }
                            ++visible_position;
                        }
                        SDL_UnlockMutex(anilist_mutex);
                    }
                    browse_position = found_position >= 0 ? found_position : 0;
                }
                int browse_target = (selected_nav == 1 && browse_position / 6 > 1)
                    ? ((browse_position / 6) - 1) * 338 : 0;
                if (browse_scroll_y < browse_target) {
                    browse_scroll_y += 8;
                    if (browse_scroll_y > browse_target) browse_scroll_y = browse_target;
                } else if (browse_scroll_y > browse_target) {
                    browse_scroll_y -= 8;
                    if (browse_scroll_y < browse_target) browse_scroll_y = browse_target;
                }
                if (home_scroll_y < target_scroll) {
                    home_scroll_y += 4;
                    if (home_scroll_y > target_scroll) home_scroll_y = target_scroll;
                } else if (home_scroll_y > target_scroll) {
                    home_scroll_y -= 4;
                    if (home_scroll_y < target_scroll) home_scroll_y = target_scroll;
                }
            }
            ++fps_window_frames;
            if (show_fps_counter && SDL_GetTicks() - fps_window_start >= 1000) {
                Uint32 elapsed = SDL_GetTicks() - fps_window_start;
                debug_fps = elapsed ? (int)(fps_window_frames * 1000u / elapsed) : 0;
                fps_window_frames = 0;
                fps_window_start = SDL_GetTicks();
            }
            current_ui_signature = ui_signature();
            needs_redraw = (current_ui_signature != last_ui_signature || startup_frame <= 3);
            if (SDL_GetTicks() - last_clock_tick >= 1000) {
                last_clock_tick = SDL_GetTicks();
                needs_redraw = 1;
            }
            if (startup_frame <= 3) {
                char checkpoint[48];
                snprintf(checkpoint, sizeof(checkpoint),
                         "FRAME %u: render", startup_frame);
                lp_boot_log(checkpoint);
            }
            if (needs_redraw) {
                if (startup_frame <= 3) lp_boot_log("FRAME: calling draw_ui");
                draw_ui(renderer);
                draw_update_toast(renderer);
                if (startup_frame <= 3) lp_boot_log("FRAME: draw_ui returned");
                /* The window renderer owns PS4 display submission. Do not
                   mix this with SDL_UpdateWindowSurface. */
                SDL_RenderPresent(renderer);
                if (startup_frame <= 3)
                    lp_boot_log("FRAME: window renderer presented");
                /* Do not start background networking until a complete native
                   frame has reached the PS4 window surface. This keeps the
                   first render independent of worker scheduling and locks. */
                if (!anilist_refresh_started) {
                    anilist_refresh_started = 1;
                    lp_boot_log("first frame presented; starting AniList worker");
                    request_anilist_refresh();
                }
                last_ui_signature = current_ui_signature;
                needs_redraw = 0;
            } else if (startup_frame <= 3) {
                char checkpoint[64];
                snprintf(checkpoint, sizeof(checkpoint),
                         "FRAME %u: present (unchanged)", startup_frame);
                lp_boot_log(checkpoint);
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
    lp_boot_log("main loop exited; joining worker and releasing resources");

    if (pad_handle >= 0)
        scePadClose(pad_handle);

    /* Join the owned worker before releasing its mutex or shutting SDL down.
       This prevents a detached network thread from touching destroyed SDL
       synchronization state during application exit. */
    if (banner_thread) {
        SDL_WaitThread(banner_thread, NULL);
        banner_thread = NULL;
    }
    if (cover_reload_thread) {
        SDL_WaitThread(cover_reload_thread, NULL);
        cover_reload_thread = NULL;
        cover_reload_loading = 0;
    }
    if (trending_page_thread) {
        SDL_WaitThread(trending_page_thread, NULL);
        trending_page_thread = NULL;
    }
    if (anilist_thread) {
        SDL_WaitThread(anilist_thread, NULL);
        anilist_thread = NULL;
    }
    lp_updater_shutdown();
    if (anilist_mutex) {
        SDL_DestroyMutex(anilist_mutex);
        anilist_mutex = NULL;
    }
    if (boot_log_mutex) {
        SDL_DestroyMutex(boot_log_mutex);
        boot_log_mutex = NULL;
    }

    clear_cover_cache();
    clear_panel_cache();
    lp_image_cache_shutdown();
    lp_font_shutdown();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    lp_boot_log("shutdown complete");
    lp_log_shutdown();
    SDL_Quit();
    return 0;
}
