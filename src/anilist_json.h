#ifndef LUNAPULSE_ANILIST_JSON_H
#define LUNAPULSE_ANILIST_JSON_H
#include <stddef.h>
#define ANILIST_TITLE_CAP 128
#define ANILIST_COVER_CAP 256
#define ANILIST_BANNER_CAP 256
typedef struct {
    int id;
    int episodes;
    int average_score;
    char romaji[ANILIST_TITLE_CAP];
    char english[ANILIST_TITLE_CAP];
    char cover_url[ANILIST_COVER_CAP];
    char banner_url[ANILIST_BANNER_CAP];
} AnilistMedia;
/* Bounded parser for the public AniList Page.media GraphQL response. */
int anilist_parse_trending(const char *json, size_t length, AnilistMedia *items,
                           size_t capacity, size_t *count);
#endif
