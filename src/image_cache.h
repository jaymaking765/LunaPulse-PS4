#ifndef LUNAPULSE_IMAGE_CACHE_H
#define LUNAPULSE_IMAGE_CACHE_H

#include <SDL.h>
#include <stddef.h>

/* Decode a bounded JPEG/PNG memory buffer into a renderer-owned texture.
   This function performs no network or filesystem access. The caller owns
   the returned texture and must destroy it with SDL_DestroyTexture(). */
int lp_image_cache_init(void);
SDL_Texture *lp_image_texture_from_memory(SDL_Renderer *renderer,
                                          const void *bytes, size_t length,
                                          int max_width, int max_height);

/* Release SDL2_image codec state after all image work has stopped. */
void lp_image_cache_shutdown(void);

#endif
