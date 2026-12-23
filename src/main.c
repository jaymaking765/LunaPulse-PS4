#include <SDL.h>
#include "anilist.h"
#include "anilist_json.h"
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SCREEN_W 1920
#define SCREEN_H 1080
#define NAV_COUNT 5

static const char *nav_labels[NAV_COUNT] = {
    "HOME", "BROWSE", "SCHEDULE", "COMMUNITY", "PROFILE"
};
static int selected_nav = 0;
static int content_focus = 0;
static int selected_item = 0;
static int detail_open = 0;
static int watchlist[3][6] = {{0}};
static int running = 1;

#define ANILIST_RESULT_CAP 6
#define ANILIST_RESPONSE_CAP 32768
static SDL_mutex *anilist_mutex = NULL;
static AnilistMedia anilist_items[ANILIST_RESULT_CAP];
static size_t anilist_count = 0;
static int anilist_loading = 0;
static int anilist_error = 0;
static Uint32 last_move = 0;
static int pad_handle = -1;
static uint32_t previous_pad_buttons = 0;

static void fill(SDL_Renderer *renderer, int x, int y, int w, int h,
                 Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Rect rect = { x, y, w, h };
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderFillRect(renderer, &rect);
}

static const uint8_t *glyph(char c) {
    static const uint8_t blank[7] = {0,0,0,0,0,0,0};
    static const uint8_t letters[26][7] = {
        {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},
        {14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
        {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},
        {14,4,4,4,4,4,14},{7,2,2,2,18,18,12},
        {17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},
        {14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
        {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},
        {17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
    };
    static const uint8_t digits[10][7] = {
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},
        {14,17,1,2,4,8,31},{30,1,1,14,1,1,30},
        {2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
        {14,17,17,14,17,17,14},{14,17,17,15,1,1,14}
    };
    if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
    if (c >= 'a' && c <= 'z') return letters[c - 'a'];
    if (c >= '0' && c <= '9') return digits[c - '0'];
    return blank;
}

static void draw_text(SDL_Renderer *renderer, int x, int y,
                      const char *text, int scale,
                      Uint8 red, Uint8 green, Uint8 blue) {
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    while (*text) {
        const uint8_t *bits = glyph(*text++);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (bits[row] & (1u << (4 - col))) {
                    SDL_Rect pixel = {
                        x + col * scale, y + row * scale, scale, scale
                    };
                    SDL_RenderFillRect(renderer, &pixel);
                }
            }
        }
        x += 6 * scale;
    }
}

static void draw_outline(SDL_Renderer *renderer, int x, int y, int w, int h,
                         Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Rect rect = { x, y, w, h };
    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderDrawRect(renderer, &rect);
    rect.x++; rect.y++; rect.w -= 2; rect.h -= 2;
    SDL_RenderDrawRect(renderer, &rect);
}

static int content_item_count(void) {
    switch (selected_nav) {
        case 0: return 5;
        case 1: return 4;
        case 2: return 6;
        case 3: return 2;
        default: return 1;
    }
}

static const char *selected_item_title(void) {
    static const char *home_titles[] = {
        "ANIME PICK 1", "ANIME PICK 2", "ANIME PICK 3",
        "ANIME PICK 4", "ANIME PICK 5"
    };
    static const char *browse_titles[] = {
        "DISCOVER COLLECTION 1", "DISCOVER COLLECTION 2",
        "DISCOVER COLLECTION 3", "DISCOVER COLLECTION 4"
    };
    static const char *schedule_titles[] = {
        "AIRING DAY 1", "AIRING DAY 2", "AIRING DAY 3",
        "AIRING DAY 4", "AIRING DAY 5", "AIRING DAY 6"
    };
    static const char *community_titles[] = {
        "LOCAL WATCHLIST", "COMMUNITY FEATURES"
    };
    if (selected_nav == 0) return home_titles[selected_item % 5];
    if (selected_nav == 1) return browse_titles[selected_item % 4];
    if (selected_nav == 2) return schedule_titles[selected_item % 6];
    if (selected_nav == 3) return community_titles[selected_item % 2];
    return "MY WATCHLIST";
}

static int watchlist_count(void) {
    int count = 0;
    for (int section = 0; section < 3; ++section)
        for (int item = 0; item < 6; ++item)
            count += watchlist[section][item] != 0;
    return count;
}

static int selected_item_saved(void) {
    return selected_nav < 3 && selected_item >= 0 && selected_item < 6 &&
           watchlist[selected_nav][selected_item] != 0;
}

/* Store only the small native watchlist in SDL's per-app preference folder.
   SDL resolves the platform-specific writable location; no hard-coded PS4
   mount path is assumed. The versioned header rejects stale/corrupt files. */
typedef struct {
    char magic[8];
    uint32_t version;
    uint8_t items[3][6];
} WatchlistFile;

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
    FILE *input;
    if (!watchlist_file_path(path, sizeof(path), 0)) return;
    input = fopen(path, "rb");
    if (!input) return; /* First launch: an empty watchlist is expected. */
    if (fread(&file, sizeof(file), 1, input) == 1 &&
        memcmp(file.magic, "LUNAPLS1", 8) == 0 &&
        file.version == 1) {
        for (int section = 0; section < 3; ++section)
            for (int item = 0; item < 6; ++item)
                watchlist[section][item] = file.items[section][item] ? 1 : 0;
    } else {
        SDL_Log("LunaPulse: ignoring invalid or unsupported watchlist file");
    }
    fclose(input);
}

static void save_watchlist(void) {
    char path[1024], temporary[1024];
    WatchlistFile file = {{0}, 1, {{0}}};
    FILE *output;
    if (!watchlist_file_path(path, sizeof(path), 0) ||
        !watchlist_file_path(temporary, sizeof(temporary), 1)) return;
    memcpy(file.magic, "LUNAPLS1", 8);
    for (int section = 0; section < 3; ++section)
        for (int item = 0; item < 6; ++item)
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
    if (selected_nav < 3 && selected_item >= 0 && selected_item < 6) {
        watchlist[selected_nav][selected_item] =
            !watchlist[selected_nav][selected_item];
        save_watchlist();
    }
}

static int anilist_worker(void *unused) {
    char response[ANILIST_RESPONSE_CAP];
    size_t response_size = 0, parsed_count = 0;
    AnilistMedia parsed[ANILIST_RESULT_CAP];
    int result;
    (void)unused;
    memset(parsed, 0, sizeof(parsed));
    result = anilist_fetch_trending(response, sizeof(response), &response_size);
    if (result == 0)
        result = anilist_parse_trending(response, response_size, parsed,
                                        ANILIST_RESULT_CAP, &parsed_count);
    SDL_LockMutex(anilist_mutex);
    if (result == 0) {
        memcpy(anilist_items, parsed, sizeof(parsed));
        anilist_count = parsed_count;
    }
    anilist_error = result;
    anilist_loading = 0;
    SDL_UnlockMutex(anilist_mutex);
    return 0;
}

static void request_anilist_refresh(void) {
    SDL_Thread *thread;
    if (selected_nav != 1 || !anilist_mutex) return;
    SDL_LockMutex(anilist_mutex);
    if (anilist_loading) {
        SDL_UnlockMutex(anilist_mutex);
        return;
    }
    anilist_loading = 1;
    anilist_error = 0;
    SDL_UnlockMutex(anilist_mutex);
    thread = SDL_CreateThread(anilist_worker, "LunaPulseAniList", NULL);
    if (!thread) {
        SDL_LockMutex(anilist_mutex);
        anilist_loading = 0;
        anilist_error = -200;
        SDL_UnlockMutex(anilist_mutex);
        SDL_Log("LunaPulse: could not start AniList worker: %s", SDL_GetError());
        return;
    }
    /* Do not block the render loop or application exit waiting on network I/O. */
    SDL_DetachThread(thread);
}

static void move_content(int direction) {
    Uint32 now = SDL_GetTicks();
    if (now - last_move < 150) return;
    last_move = now;
    int count = content_item_count();
    selected_item = (selected_item + direction + count) % count;
}

static void draw_ui(SDL_Renderer *renderer) {
    fill(renderer, 0, 0, SCREEN_W, SCREEN_H, 11, 13, 18);
    fill(renderer, 0, 0, 286, SCREEN_H, 14, 17, 24);
    fill(renderer, 284, 0, 2, SCREEN_H, 30, 39, 53);

    draw_text(renderer, 48, 55, "LUNAPULSE", 4, 242, 247, 255);
    draw_text(renderer, 65, 120, "YOUR ANIME UNIVERSE", 1, 0, 168, 255);

    for (int i = 0; i < NAV_COUNT; ++i) {
        int y = 220 + i * 78;
        if (i == selected_nav) {
            fill(renderer, 22, y - 18, 240, 58, 7, 51, 78);
            fill(renderer, 22, y - 18, 4, 58, 0, 168, 255);
        }
        draw_text(renderer, 65, y, nav_labels[i], 2,
                  i == selected_nav ? 245 : 132,
                  i == selected_nav ? 249 : 145,
                  i == selected_nav ? 255 : 163);
    }

    draw_text(renderer, 350, 65, "YOUR UNIVERSE  /", 2, 151, 164, 182);
    draw_text(renderer, 650, 65, nav_labels[selected_nav], 2, 0, 168, 255);

    if (selected_nav == 0) {
        fill(renderer, 350, 125, 1510, 420, 19, 29, 45);
        fill(renderer, 350, 125, 8, 420, 0, 168, 255);
        draw_text(renderer, 405, 190, "FEATURED UNIVERSE", 2, 0, 168, 255);
        draw_text(renderer, 405, 260, "FIND YOUR NEXT WORLD", 5, 245, 247, 252);
        draw_text(renderer, 410, 350, "DISCOVER STORIES WORTH GETTING LOST IN",
                  2, 165, 177, 195);
        fill(renderer, 405, 420, 230, 62, 0, 125, 205);
        draw_text(renderer, 440, 442, "EXPLORE ANIME", 2, 255, 255, 255);
        draw_text(renderer, 350, 610, "TRENDING NOW", 3, 244, 247, 252);
        for (int i = 0; i < 5; ++i) {
            int x = 350 + i * 300;
            fill(renderer, x, 675, 260, 315, 20, 29, 43);
            fill(renderer, x, 675, 260, 5,
                 i == 0 ? 0 : 30, i == 0 ? 168 : 47, i == 0 ? 255 : 64);
            draw_text(renderer, x + 20, 720, "ANIME PICK", 2, 220, 230, 243);
            draw_text(renderer, x + 20, 950, "OPEN DETAILS", 1, 0, 168, 255);
            if (content_focus && selected_item == i)
                draw_outline(renderer, x - 3, 672, 266, 321, 0, 168, 255);
        }
    } else if (selected_nav == 1) {
        draw_text(renderer, 350, 150, "EXPLORE ANIME", 4, 245, 247, 252);
        draw_text(renderer, 350, 220, "BROWSE YOUR NEXT FAVORITE", 2, 0, 168, 255);
        fill(renderer, 350, 285, 1510, 82, 20, 29, 43);
        draw_text(renderer, 385, 320, "SEARCH AND ANIME FILTERS", 2, 210, 220, 235);
        if (anilist_mutex) SDL_LockMutex(anilist_mutex);
        for (int i = 0; i < 4; ++i) {
            int x = 350 + i * 385;
            fill(renderer, x, 410, 350, 470, 20, 29, 43);
            if ((size_t)i < anilist_count) {
                const char *title = anilist_items[i].english[0]
                    ? anilist_items[i].english : anilist_items[i].romaji;
                char meta[64], short_title[36];
                snprintf(short_title, sizeof(short_title), "%.30s", title);
                draw_text(renderer, x + 24, 455, "ANILIST TRENDING", 1, 0, 168, 255);
                draw_text(renderer, x + 24, 510, short_title, 2, 235, 240, 248);
                snprintf(meta, sizeof(meta), "EPISODES %d", anilist_items[i].episodes);
                draw_text(renderer, x + 24, 760, meta, 1, 160, 174, 194);
                snprintf(meta, sizeof(meta), "SCORE %d", anilist_items[i].average_score);
                draw_text(renderer, x + 24, 795, meta, 1, 160, 174, 194);
            } else {
                draw_text(renderer, x + 24, 455, "DISCOVER", 2, 0, 168, 255);
                draw_text(renderer, x + 24, 535, "ANIME COLLECTION", 2, 235, 240, 248);
                draw_text(renderer, x + 24, 820, "PRESS TRIANGLE TO LOAD", 1, 145, 160, 180);
            }
            if (content_focus && selected_item == i)
                draw_outline(renderer, x - 3, 407, 356, 476, 0, 168, 255);
        }
        if (anilist_loading)
            draw_text(renderer, 350, 910, "LOADING ANILIST...", 2, 0, 168, 255);
        else if (anilist_error)
            draw_text(renderer, 350, 910, "ANILIST FAILED - TRIANGLE TO RETRY", 2, 255, 145, 120);
        else if (anilist_count > 0)
            draw_text(renderer, 350, 910, "LIVE TRENDING DATA LOADED", 2, 0, 190, 145);
        else
            draw_text(renderer, 350, 910, "PRESS TRIANGLE TO LOAD LIVE TRENDING ANIME", 2, 145, 160, 180);
        if (anilist_mutex) SDL_UnlockMutex(anilist_mutex);
    } else if (selected_nav == 2) {
        draw_text(renderer, 350, 150, "WEEKLY AIR SCHEDULE", 4, 245, 247, 252);
        draw_text(renderer, 350, 220, "UPCOMING EPISODES", 2, 0, 168, 255);
        for (int i = 0; i < 6; ++i) {
            int y = 285 + i * 112;
            fill(renderer, 350, y, 1510, 92, 20, 29, 43);
            draw_text(renderer, 385, y + 24, "DAY", 2, 0, 168, 255);
            draw_text(renderer, 560, y + 24, "AIRING INFORMATION", 2, 225, 232, 242);
            draw_text(renderer, 1500, y + 24, "ANI LIST", 1, 130, 148, 170);
            if (content_focus && selected_item == i)
                draw_outline(renderer, 347, y - 3, 1516, 98, 0, 168, 255);
        }
    } else if (selected_nav == 3) {
        draw_text(renderer, 350, 150, "COMMUNITY HUB", 4, 245, 247, 252);
        draw_text(renderer, 350, 220, "YOUR WATCHLIST AND ANIME DISCOVERY", 2, 0, 168, 255);
        fill(renderer, 350, 285, 730, 520, 20, 29, 43);
        fill(renderer, 1110, 285, 750, 520, 20, 29, 43);
        draw_text(renderer, 395, 345, "YOUR CORNER OF THE UNIVERSE", 2, 0, 168, 255);
        draw_text(renderer, 395, 430, "LOCAL WATCHLIST", 3, 235, 240, 248);
        char saved_count[32];
        snprintf(saved_count, sizeof(saved_count), "SAVED TITLES: %d", watchlist_count());
        draw_text(renderer, 395, 510, saved_count, 2, 145, 160, 180);
        if (content_focus && selected_item == 0)
            draw_outline(renderer, 347, 282, 736, 526, 0, 168, 255);
        draw_text(renderer, 1155, 345, "DISCOVER TOGETHER", 2, 0, 168, 255);
        draw_text(renderer, 1155, 430, "COMMUNITY FEATURES", 3, 235, 240, 248);
        draw_text(renderer, 1155, 510, "POSTING IS NOT CONNECTED YET", 1, 145, 160, 180);
        if (content_focus && selected_item == 1)
            draw_outline(renderer, 1107, 282, 756, 526, 0, 168, 255);
    } else {
        draw_text(renderer, 350, 150, "YOUR PROFILE", 4, 245, 247, 252);
        draw_text(renderer, 350, 220, "PERSONAL SPACE ON THIS DEVICE", 2, 0, 168, 255);
        fill(renderer, 350, 285, 1510, 230, 20, 29, 43);
        fill(renderer, 395, 330, 135, 135, 28, 66, 105);
        draw_text(renderer, 435, 385, "LP", 4, 245, 249, 255);
        draw_text(renderer, 575, 350, "LOCAL PROFILE", 3, 235, 240, 248);
        draw_text(renderer, 575, 425, "NATIVE PROFILE IN DEVELOPMENT", 1, 145, 160, 180);
        draw_text(renderer, 350, 590, "MY WATCHLIST", 3, 244, 247, 252);
        fill(renderer, 350, 650, 1510, 270, 20, 29, 43);
        draw_text(renderer, 395, 710, "YOUR SAVED ANIME WILL APPEAR HERE", 2, 145, 160, 180);
        if (content_focus)
            draw_outline(renderer, 347, 647, 1516, 276, 0, 168, 255);
    }
    if (detail_open) {
        fill(renderer, 310, 115, 1590, 890, 14, 19, 29);
        fill(renderer, 310, 115, 7, 890, 0, 168, 255);
        draw_text(renderer, 370, 175, "TITLE DETAILS", 3, 0, 168, 255);
        draw_text(renderer, 370, 275, selected_item_title(), 3, 245, 247, 252);
        draw_text(renderer, 370, 335, "ANIME INFORMATION", 2, 0, 168, 255);
        draw_text(renderer, 370, 365, "TITLE DATA WILL LOAD HERE", 2, 165, 177, 195);
        draw_text(renderer, 370, 470, "SYNOPSIS", 2, 0, 168, 255);
        draw_text(renderer, 370, 530, "DESCRIPTION NOT CONNECTED YET", 2, 165, 177, 195);
        fill(renderer, 370, 680, 330, 72, 0, 105, 175);
        draw_text(renderer, 395, 707,
                  selected_item_saved() ? "REMOVE FROM LIST" : "ADD TO WATCHLIST",
                  2, 245, 249, 255);
        draw_text(renderer, 370, 920, "CIRCLE BACK", 2, 0, 168, 255);
    } else if (content_focus) {
        draw_text(renderer, 350, 995, "CONTENT SELECTED - CROSS OPEN DETAILS", 1, 0, 168, 255);
    }
    fill(renderer, 350, 1020, 1510, 2, 36, 45, 59);
    draw_text(renderer, 350, 1040, "ARROWS NAVIGATE    CROSS SELECT    OPTIONS EXIT",
              1, 125, 141, 161);
}

static void move_nav(int direction) {
    Uint32 now = SDL_GetTicks();
    if (now - last_move < 180) return;
    last_move = now;
    selected_nav = (selected_nav + direction + NAV_COUNT) % NAV_COUNT;
    content_focus = 0;
    detail_open = 0;
    selected_item = 0;
}

static void initialize_dualshock4(void) {
    OrbisUserServiceInitializeParams params = { ORBIS_KERNEL_PRIO_FIFO_LOWEST };
    int32_t user_id = ORBIS_USER_SERVICE_USER_ID_INVALID;

    /* Controller support is optional: keep keyboard navigation available if
       the user service or controller cannot be opened. */
    if (sceUserServiceInitialize(&params) < 0) {
        SDL_Log("LunaPulse: user service unavailable; using keyboard input");
        return;
    }
    if (sceUserServiceGetInitialUser(&user_id) < 0 || user_id < 0) {
        SDL_Log("LunaPulse: no active PS4 user; using keyboard input");
        return;
    }
    if (scePadInit() < 0) {
        SDL_Log("LunaPulse: DualShock 4 service unavailable; using keyboard input");
        return;
    }

    pad_handle = scePadOpen(user_id, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);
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

    /* scePadRead returns the number of samples read; zero means no
       fresh sample is available, so do not use an uninitialized state. */
    if (pad_handle < 0 || scePadRead(pad_handle, &state, 1) <= 0)
        return;

    pressed = state.buttons & ~previous_pad_buttons;
    previous_pad_buttons = state.buttons;

    /* The sidebar is vertical: map D-pad up/down and the left stick's
       vertical axis only. Left/right must not change the selected row. */
    if (content_focus && !detail_open) {
        if (selected_nav == 0 || selected_nav == 1) {
            if (pressed & ORBIS_PAD_BUTTON_LEFT) direction = -1;
            else if (pressed & ORBIS_PAD_BUTTON_RIGHT) direction = 1;
        } else {
            if (pressed & ORBIS_PAD_BUTTON_UP) direction = -1;
            else if (pressed & ORBIS_PAD_BUTTON_DOWN) direction = 1;
        }
        if (direction != 0) move_content(direction);
    } else {
        if (pressed & ORBIS_PAD_BUTTON_UP) direction = -1;
        else if (pressed & ORBIS_PAD_BUTTON_DOWN) direction = 1;
        else if (state.leftStick.y < 72) direction = -1;
        else if (state.leftStick.y > 184) direction = 1;
        if (direction != 0) move_nav(direction);
    }

    if (pressed & ORBIS_PAD_BUTTON_TRIANGLE) request_anilist_refresh();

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
    if (pressed & ORBIS_PAD_BUTTON_CIRCLE) {
        if (detail_open) detail_open = 0;
        else if (content_focus) content_focus = 0;
        else { selected_nav = 0; selected_item = 0; }
    }
    if (pressed & ORBIS_PAD_BUTTON_OPTIONS)
        running = 0;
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
                    if (content_focus && selected_nav >= 2)
                        move_content(event.key.keysym.sym == SDLK_UP ? -1 : 1);
                    else if (!content_focus)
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
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("LunaPulse: SDL video initialization failed: %s", SDL_GetError());
        return 1;
    }

    /* Match the OpenOrbis SDL2 sample: use a window surface rather than
       relying on fullscreen renderer presentation behavior. */
    SDL_Window *window = SDL_CreateWindow(
        "LunaPulse", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        SCREEN_W, SCREEN_H, 0
    );
    if (!window) {
        SDL_Log("LunaPulse: window creation failed: %s", SDL_GetError());
        SDL_Quit();
        return 2;
    }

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

    load_watchlist();
    anilist_mutex = SDL_CreateMutex();
    if (!anilist_mutex) SDL_Log("LunaPulse: AniList mutex unavailable: %s", SDL_GetError());
    initialize_dualshock4();

    while (running) {
        handle_events();
        handle_dualshock4();
        draw_ui(renderer);
        /* OpenOrbis SDL2 sample presents surface-renderer output this way. */
        if (SDL_UpdateWindowSurface(window) != 0) {
            SDL_Log("LunaPulse: window surface update failed: %s", SDL_GetError());
            running = 0;
        }
        SDL_Delay(33);
    }

    if (pad_handle >= 0)
        scePadClose(pad_handle);
    /* The detached fetch worker may still be completing a network read.
       Leave its small mutex alive until process exit rather than destroying
       synchronization state underneath a worker that may still use it. */
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
