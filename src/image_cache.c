#include "image_cache.h"

#include <SDL_image.h>
#include <limits.h>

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
                                          const void *bytes, size_t length)
{
    SDL_RWops *stream;
    SDL_Surface *surface;
    SDL_Texture *texture;

    if (!renderer || !bytes || length == 0 || length > LP_IMAGE_MAX_BYTES ||
        length > (size_t)INT_MAX) {
        SDL_SetError("LunaPulse: invalid or oversized image buffer");
        return NULL;
    }

    if (ensure_codecs() != 0) return NULL;

    stream = SDL_RWFromConstMem(bytes, (int)length);
    if (!stream) {
        SDL_SetError("LunaPulse: could not open image memory stream: %s",
                     SDL_GetError());
        return NULL;
    }

    /* IMG_Load_RW owns and closes stream because the final argument is 1. */
    surface = IMG_Load_RW(stream, 1);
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

    texture = SDL_CreateTextureFromSurface(renderer, surface);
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
