#include "anilist_json.h"

#include <assert.h>
#include <string.h>

static void test_valid_response(void)
{
    const char *json =
        "{\"data\":{\"Page\":{\"media\":["
        "{\"id\":101,\"title\":{\"romaji\":\"A \\u0026 B\",\"english\":\"A & B\"},"
        "\"coverImage\":{\"large\":\"https://img.test/a-large.jpg\",\"extraLarge\":\"https://img.test/a-extra.jpg\"},\"bannerImage\":\"https://img.test/banner.jpg\",\"episodes\":12,\"averageScore\":87},"
        "{\"id\":102,\"title\":{\"romaji\":\"Second\",\"english\":null},"
        "\"coverImage\":{\"large\":null,\"extraLarge\":\"https://img.test/second-extra.jpg\"},\"episodes\":null,\"averageScore\":null}]}}}";
    AnilistMedia out[6];
    size_t count = 0;

    assert(anilist_parse_trending(json, strlen(json), out, 6, &count) == 0);
    assert(count == 2);
    assert(out[0].id == 101 && out[0].episodes == 12 && out[0].average_score == 87);
    assert(strcmp(out[0].romaji, "A & B") == 0);
    assert(strcmp(out[0].cover_url, "https://img.test/a-extra.jpg") == 0);
    assert(strcmp(out[0].extra_large_cover_url, "https://img.test/a-large.jpg") == 0);
    assert(strcmp(out[0].banner_url, "https://img.test/banner.jpg") == 0);
    assert(out[1].id == 102 && out[1].episodes == 0 && out[1].english[0] == '\0');
    assert(strcmp(out[1].cover_url, "https://img.test/second-extra.jpg") == 0);
    assert(out[1].extra_large_cover_url[0] == '\0');
}


/* Ongoing anime commonly reports episodes:null. Verify the parser derives
   the already-aired count from nextAiringEpisode.episode - 1 and preserves
   the description and genres used by Title Details. */
static void test_ongoing_media_metadata(void)
{
    const char *json =
        "{\"data\":{\"Page\":{\"media\":["
        "{\"id\":999,\"title\":{\"romaji\":\"One Piece\"},"
        "\"episodes\":null,\"nextAiringEpisode\":{\"episode\":1150},"
        "\"description\":\"A long-running <i>adventure</i> &amp; mystery.\","
        "\"genres\":[\"Action\",\"Adventure\"]}]}}}";
    AnilistMedia out[2];
    size_t count = 0;

    assert(anilist_parse_trending(json, strlen(json), out, 2, &count) == 0);
    assert(count == 1);
    assert(out[0].id == 999);
    assert(out[0].episodes == 1149);
    assert(out[0].next_airing_episode == 1150);
    assert(strcmp(out[0].description, "A long-running adventure & mystery.") == 0);
    assert(strcmp(out[0].genres, "Action, Adventure") == 0);
}

static void test_unknown_episode_count(void)
{
    const char *json =
        "{\"data\":{\"Page\":{\"media\":["
        "{\"id\":88,\"title\":{\"romaji\":\"Unknown total\"},\"episodes\":null},"
        "{\"id\":89,\"title\":{\"romaji\":\"Starts airing\"},\"episodes\":null,"
        "\"nextAiringEpisode\":{\"episode\":1}}]}}}";
    AnilistMedia out[2];
    size_t count = 0;
    assert(anilist_parse_trending(json, strlen(json), out, 2, &count) == 0);
    assert(count == 2);
    assert(out[0].episodes == 0);
    assert(out[1].episodes == 0);
}

static void test_unicode_escapes(void)
{
    const char *json =
        "{\"data\":{\"Page\":{\"media\":["
        "{\"id\":90,\"title\":{\"romaji\":\"\\u30a2\\u30cb\\u30e1\","
        "\"english\":\"\\uD83D\\uDE00\"},\"description\":\"\\u30a2\"}]}}}";
    AnilistMedia out[1];
    size_t count = 0;
    assert(anilist_parse_trending(json, strlen(json), out, 1, &count) == 0);
    assert(count == 1);
    assert(strcmp(out[0].romaji, "\xE3\x82\xA2\xE3\x83\x8B\xE3\x83\xA1") == 0);
    assert(strcmp(out[0].english, "\xF0\x9F\x98\x80") == 0);
    assert(strcmp(out[0].description, "\xE3\x82\xA2") == 0);
}

static void test_embedded_nul_text(void)
{
    const char *json =
        "{\"data\":{\"Page\":{\"media\":["
        "{\"id\":77,\"title\":{\"romaji\":\"One\\u0000Piece\"},"
        "\"description\":\"A\\u0000title\"}]}}}";
    AnilistMedia out[1];
    size_t count = 0;

    assert(anilist_parse_trending(json, strlen(json), out, 1, &count) == 0);
    assert(count == 1);
    assert(strcmp(out[0].romaji, "One Piece") == 0);
    assert(strcmp(out[0].description, "A title") == 0);
}

static void test_invalid_json(void)
{
    AnilistMedia out[4];
    size_t count = 99;
    static const char *invalid[] = {
        "{broken",
        "\v{\"data\":{\"Page\":{\"media\":[]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":1\f}]}}}",
        "{\"data\":{\"Page\":{\"media\":[,]}}}",
        "{\"data\":{\"Page\":{\"media\":[{} ,]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":truegarbage}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":01}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":1.}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":1e}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":1}]}}} trailing"
    };
    size_t i;
    /* An embedded NUL after a backslash is not a valid JSON escape. */
    static const char invalid_nul_escape[] = {
        '{', '"', 'x', '"', ':', '"', '\\', '\0', '"', '}'
    };

    assert(anilist_parse_trending(invalid_nul_escape,
                                  sizeof(invalid_nul_escape),
                                  out, 4, &count) < 0);
    assert(count == 0);

    for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        count = 99;
        assert(anilist_parse_trending(invalid[i], strlen(invalid[i]), out, 4, &count) < 0);
        assert(count == 0);
    }
}

static void test_bounds_and_missing_fields(void)
{
    AnilistMedia out[1];
    size_t count = 99;
    const char *missing = "{\"data\":{\"Page\":{\"media\":[]}}}";
    const char *valid = "{\"data\":{\"Page\":{\"media\":["
                        "{\"id\":7,\"title\":{\"romaji\":\"One\"}},"
                        "{\"id\":8,\"title\":{\"romaji\":\"Two\"}}]}}}";

    assert(anilist_parse_trending(missing, strlen(missing), out, 1, &count) == 0);
    assert(count == 0);
    assert(anilist_parse_trending(valid, strlen(valid), out, 1, &count) == 0);
    assert(count == 1 && out[0].id == 7);
    assert(anilist_parse_trending(valid, strlen(valid), out, 0, &count) < 0);
    assert(anilist_parse_trending(valid, 1024 * 1024 + 1, out, 1, &count) < 0);
}

static void test_catalog_sections(void)
{
    const char *json =
        "{\"data\":{\"trending\":{\"media\":["
        "{\"id\":1200001,\"title\":{\"romaji\":\"Trend\"}}]},"
        "\"seasonal\":{\"media\":["
        "{\"id\":1200002,\"title\":{\"english\":\"Season\"}}]},"
        "\"schedule\":{\"airingSchedules\":["
        "{\"airingAt\":1798150000,\"episode\":3,\"media\":{"
        "\"id\":1200003,\"title\":{\"romaji\":\"Weekly\"}}}]}}}";
    AnilistMedia trending[2], seasonal[2];
    AnilistSchedule schedule[2];
    size_t trending_count, seasonal_count, schedule_count;

    assert(anilist_parse_catalog(json, strlen(json), trending, 2,
                                 &trending_count, seasonal, 2,
                                 &seasonal_count, schedule, 2,
                                 &schedule_count) == 0);
    assert(trending_count == 1 && trending[0].id == 1200001);
    assert(seasonal_count == 1 && seasonal[0].id == 1200002);
    assert(schedule_count == 1 && schedule[0].airing_at == 1798150000);
    assert(schedule[0].episode == 3 && schedule[0].media.id == 1200003);
}

int main(void)
{
    test_valid_response();
    test_ongoing_media_metadata();
    test_unknown_episode_count();
    test_unicode_escapes();
    test_embedded_nul_text();
    test_invalid_json();
    test_bounds_and_missing_fields();
    test_catalog_sections();
    return 0;
}
