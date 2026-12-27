#include "image_cache.h"

#include <SDL_image.h>
#include <limits.h>

extern void lp_boot_log(const char *step);

#define LP_IMAGE_MAX_BYTES (8u * 1024u * 1024u)
#define LP_IMAGE_MAX_DIMENSION 2048
#define LP_IMAGE_MAX_PIXELS (3u * 512u * 1024u)
#define LP_IMAGE_REQUIRED_CODECS (IMG_INIT_JPG | IMG_INIT_PNG)

static int codecs_initialized;

static int ensure_codecs(void)
{
    int available;
    if (codecs_initialized) return 0;

    available = IMG_Init(LP_IMAGE_REQUIRED_CODECS);
    if ((available & LP_IMAGE_REQUIRED_CODECS) != LP_IMAGE_REQUIRED_CODECS) {
        SDL_SetError("LunaPulse: SDL2_image JPEG/PNG codecs unavailable: %s",
                     IMG_GetError());
        if (available) IMG_Quit();
        return -1;
    }

    codecs_initialized = 1;
    return 0;
}

int lp_image_cache_init(void)
{
    return ensure_codecs();
}

SDL_Texture *lp_image_texture_from_memory(SDL_Renderer *renderer,
                                          const void *bytes, size_t length,
                                          int max_width, int max_height)
{
    SDL_RWops *stream;
    SDL_Surface *surface;
    SDL_Surface *scaled = NULL;
    SDL_Texture *texture;

    if (!renderer || !bytes || length == 0 || length > LP_IMAGE_MAX_BYTES ||
        length > (size_t)INT_MAX || max_width <= 0 || max_height <= 0) {
        SDL_SetError("LunaPulse: invalid or oversized image buffer");
        return NULL;
    }

    if (ensure_codecs() != 0) return NULL;

    lp_boot_log("IMAGE: SDL_RWFromConstMem begin");
    stream = SDL_RWFromConstMem(bytes, (int)length);
    lp_boot_log(stream ? "IMAGE: memory stream ready" : "IMAGE: memory stream failed");
    if (!stream) {
        SDL_SetError("LunaPulse: could not open image memory stream: %s",
                     SDL_GetError());
        return NULL;
    }

    /* IMG_Load_RW owns and closes stream because the final argument is 1. */
    lp_boot_log("IMAGE: IMG_Load_RW decode begin");
    surface = IMG_Load_RW(stream, 1);
    lp_boot_log(surface ? "IMAGE: IMG_Load_RW decode ok" : "IMAGE: IMG_Load_RW decode failed");
    if (!surface) {
        SDL_SetError("LunaPulse: image decode failed: %s", IMG_GetError());
        return NULL;
    }

    if (surface->w <= 0 || surface->h <= 0 ||
        surface->w > LP_IMAGE_MAX_DIMENSION ||
        surface->h > LP_IMAGE_MAX_DIMENSION ||
        (size_t)surface->w * (size_t)surface->h > LP_IMAGE_MAX_PIXELS) {
        SDL_FreeSurface(surface);
        SDL_SetError("LunaPulse: decoded image dimensions are outside limits");
        return NULL;
    }

    lp_boot_log("IMAGE: decoded dimensions validated");

    /* Keep decoded artwork small enough for a console UI texture cache.
       Preserve aspect ratio and never upscale small source images. */
    if (surface->w > max_width || surface->h > max_height) {
        float scale_x = (float)max_width / (float)surface->w;
        float scale_y = (float)max_height / (float)surface->h;
        float scale = scale_x < scale_y ? scale_x : scale_y;
        int scaled_w = (int)((float)surface->w * scale + 0.5f);
        int scaled_h = (int)((float)surface->h * scale + 0.5f);
        if (scaled_w < 1) scaled_w = 1;
        if (scaled_h < 1) scaled_h = 1;
        lp_boot_log("IMAGE: downscale surface allocation begin");
        scaled = SDL_CreateRGBSurfaceWithFormat(
            0, scaled_w, scaled_h, 32, SDL_PIXELFORMAT_RGBA32);
        lp_boot_log(scaled ? "IMAGE: downscale surface allocated" : "IMAGE: downscale surface allocation failed");
        if (!scaled || SDL_BlitScaled(surface, NULL, scaled, NULL) != 0) {
            if (scaled) SDL_FreeSurface(scaled);
            SDL_FreeSurface(surface);
            SDL_SetError("LunaPulse: artwork downscale failed: %s", SDL_GetError());
            return NULL;
        }
    }

    lp_boot_log("IMAGE: SDL_CreateTextureFromSurface begin");
    texture = SDL_CreateTextureFromSurface(renderer, scaled ? scaled : surface);
    lp_boot_log(texture ? "IMAGE: SDL_CreateTextureFromSurface ok" : "IMAGE: SDL_CreateTextureFromSurface failed");
    if (scaled) SDL_FreeSurface(scaled);
    SDL_FreeSurface(surface);
    if (!texture) {
        SDL_SetError("LunaPulse: texture creation failed: %s", SDL_GetError());
        return NULL;
    }

    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    return texture;
}

void lp_image_cache_shutdown(void)
{
    if (!codecs_initialized) return;
    IMG_Quit();
    codecs_initialized = 0;
}
