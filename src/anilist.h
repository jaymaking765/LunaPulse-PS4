#ifndef LUNAPULSE_ANILIST_H
#define LUNAPULSE_ANILIST_H

#include <stddef.h>

/* Fetches a small public AniList trending-anime result as raw GraphQL JSON.
   Returns 0 on HTTP 200, negative on setup/transport/HTTP/buffer errors.
   TLS certificate verification remains enabled; no account token is needed. */
int anilist_fetch_trending(char *response, size_t response_capacity,
                           size_t *response_size);

#endif
