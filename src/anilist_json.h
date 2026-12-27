#ifndef LUNAPULSE_ANILIST_JSON_H
#define LUNAPULSE_ANILIST_JSON_H

#include <stddef.h>

#define ANILIST_TITLE_CAP 128
#define ANILIST_COVER_CAP 256
#define ANILIST_BANNER_CAP 256
#define ANILIST_DESCRIPTION_CAP 1024
#define ANILIST_GENRES_CAP 256
#define ANILIST_FORMAT_CAP 32

typedef struct {
    int id;
    int episodes;
    int next_airing_episode;
    int average_score;
    int season_year;

    char romaji[ANILIST_TITLE_CAP];
    char english[ANILIST_TITLE_CAP];

    /* AniList's large image is preferred for poster cards. The extraLarge
       URL is retained as a fallback if large is absent. */
    char cover_url[ANILIST_COVER_CAP];
    char extra_large_cover_url[ANILIST_COVER_CAP];
    char banner_url[ANILIST_BANNER_CAP];

    char description[ANILIST_DESCRIPTION_CAP];
    char genres[ANILIST_GENRES_CAP];
    char format[ANILIST_FORMAT_CAP];
} AnilistMedia;

typedef struct {
    int airing_at;
    int episode;
    AnilistMedia media;
} AnilistSchedule;

/* Bounded parser for the public AniList catalog and airing schedule response.
   The media structure includes poster/banner URLs and the metadata required
   by Home, Browse, and the native Title Details screen. */
int anilist_parse_catalog(const char *json, size_t length,
                          AnilistMedia *trending, size_t trending_capacity,
                          size_t *trending_count, AnilistMedia *seasonal,
                          size_t seasonal_capacity, size_t *seasonal_count,
                          AnilistSchedule *schedule, size_t schedule_capacity,
                          size_t *schedule_count);

/* Compatibility wrapper for a Page.media-only response. */
int anilist_parse_trending(const char *json, size_t length, AnilistMedia *items,
                           size_t capacity, size_t *count);

#endif
