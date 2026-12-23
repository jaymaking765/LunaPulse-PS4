#include <SDL.h>
#include <stdint.h>
#include <stdio.h>

#define SCREEN_W 1920
#define SCREEN_H 1080
#define NAV_COUNT 5

static const char *nav_labels[NAV_COUNT] = {
    "HOME", "BROWSE", "SCHEDULE", "COMMUNITY", "PROFILE"
};
static int selected_nav = 0;
static int running = 1;
static Uint32 last_move = 0;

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

    draw_text(renderer, 350, 65, "YOUR UNIVERSE  /  HOME", 2, 151, 164, 182);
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
    }
    fill(renderer, 350, 1020, 1510, 2, 36, 45, 59);
    draw_text(renderer, 350, 1040, "ARROWS NAVIGATE    ENTER SELECT    ESC EXIT",
              1, 125, 141, 161);
}

static void move_nav(int direction) {
    Uint32 now = SDL_GetTicks();
    if (now - last_move < 180) return;
    last_move = now;
    selected_nav = (selected_nav + direction + NAV_COUNT) % NAV_COUNT;
}

static void handle_events(void) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_QUIT) running = 0;
        if (event.type == SDL_KEYDOWN && !event.key.repeat) {
            switch (event.key.keysym.sym) {
                case SDLK_ESCAPE: running = 0; break;
                case SDLK_LEFT:
                case SDLK_UP: move_nav(-1); break;
                case SDLK_RIGHT:
                case SDLK_DOWN: move_nav(1); break;
                case SDLK_RETURN:
                case SDLK_SPACE:
                    SDL_Log("Selected section: %s", nav_labels[selected_nav]);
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

    while (running) {
        handle_events();
        draw_ui(renderer);
        /* OpenOrbis SDL2 sample presents surface-renderer output this way. */
        if (SDL_UpdateWindowSurface(window) != 0) {
            SDL_Log("LunaPulse: window surface update failed: %s", SDL_GetError());
            running = 0;
        }
        SDL_Delay(33);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
