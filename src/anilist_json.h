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
typedef struct {
    int airing_at;
    int episode;
    AnilistMedia media;
} AnilistSchedule;
/* Bounded parser for the public AniList catalog and airing schedule response. */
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
