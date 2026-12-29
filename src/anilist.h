#ifndef LUNAPULSE_ANILIST_H
#define LUNAPULSE_ANILIST_H

#include <stddef.h>
#include <stdint.h>

/* Public AniList GraphQL catalog limits. The catalog query returns trending,
   seasonal, and airing media with the metadata required by the native UI:
   titles, episodes, average score, description, genres, format, season year,
   next-airing episode, cover images, and banner images. */
#define ANILIST_COVER_MAX_BYTES (8u * 1024u * 1024u)
#define ANILIST_BANNER_MAX_BYTES (8u * 1024u * 1024u)

/* Initializes the platform HTTP/network stack once from the AniList worker.
   Returns 0 on success or a negative platform/setup error. */
int anilist_network_init(void);

/* Fetches the public AniList GraphQL catalog as raw JSON.
   The response includes trending, seasonal, and airing media metadata.
   Returns 0 on HTTP 200, negative on setup/transport/HTTP/buffer errors. */
int anilist_fetch_catalog(char *response, size_t response_capacity,
                          size_t *response_size);

/* Fetch the latest LunaPulse GitHub Release metadata over the existing
   OpenOrbis HTTP context. The caller owns the bounded response buffer. */
int anilist_fetch_latest_release(char *response, size_t response_capacity,
                                 size_t *response_size);

/* Fetch one additional trending page (page 2 or later) into a caller-owned
   bounded JSON buffer. Intended for on-demand Browse pagination. */
int anilist_fetch_trending_page(int page, char *response,
                                size_t response_capacity,
                                size_t *response_size);

/* Download one AniList CDN artwork image into a caller-owned bounded buffer.
   Only HTTPS URLs on the official AniList image CDN are accepted. The bytes
   are temporary RAM data only; callers must not persist artwork to storage. */
int anilist_fetch_cover(const char *url, uint8_t *image, size_t image_capacity,
                        size_t *image_size);

#endif
