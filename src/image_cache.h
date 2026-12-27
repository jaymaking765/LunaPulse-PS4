#ifndef LUNAPULSE_IMAGE_CACHE_H
#define LUNAPULSE_IMAGE_CACHE_H

#include <SDL.h>
#include <stddef.h>
#include <stdint.h>

/* Initialize the bounded in-memory image decoder. */
int lp_image_cache_init(void);

/* Read/write raw JPEG or PNG artwork using its positive AniList media ID.
   read_disk returns 1 for a hit, 0 for a miss, and -1 for an I/O error.
   The caller owns returned bytes and must release them with free().
   write_disk stores the bytes atomically and returns 0 on success. */
int lp_image_cache_read_disk(int media_id, uint8_t **bytes, size_t *length);
int lp_image_cache_write_disk(int media_id, const void *bytes, size_t length);

/* Decode a bounded JPEG/PNG memory buffer into a renderer-owned texture.
   This function performs no network or filesystem access. The caller owns
   the returned texture and must destroy it with SDL_DestroyTexture(). */
SDL_Texture *lp_image_texture_from_memory(SDL_Renderer *renderer,
                                          const void *bytes, size_t length,
                                          int max_width, int max_height);

/* No decoder shutdown is needed after image work has stopped. */
void lp_image_cache_shutdown(void);

#endif
