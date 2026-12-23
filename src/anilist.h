#ifndef LUNAPULSE_ANILIST_H
#define LUNAPULSE_ANILIST_H

#include <stddef.h>
#include <stdint.h>

/* Fetches a small public AniList trending-anime result as raw GraphQL JSON.
   Returns 0 on HTTP 200, negative on setup/transport/HTTP/buffer errors.
   TLS certificate verification remains enabled; no account token is needed. */
int anilist_network_init(void);

int anilist_fetch_trending(char *response, size_t response_capacity,
                           size_t *response_size);

/* Download one AniList CDN cover into a caller-owned bounded buffer.
   Only HTTPS URLs on the AniList image CDN are accepted. */
int anilist_fetch_cover(const char *url, uint8_t *image, size_t image_capacity,
                        size_t *image_size);

#endif
