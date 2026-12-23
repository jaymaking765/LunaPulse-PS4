#include "anilist_json.h"

#include <assert.h>
#include <string.h>

static void test_valid_response(void)
{
    const char *json =
        "{\"data\":{\"Page\":{\"media\":["
        "{\"id\":101,\"title\":{\"romaji\":\"A \\u0026 B\",\"english\":\"A & B\"},"
        "\"coverImage\":{\"large\":\"https://img.test/a.jpg\"},\"bannerImage\":\"https://img.test/banner.jpg\",\"episodes\":12,\"averageScore\":87},"
        "{\"id\":102,\"title\":{\"romaji\":\"Second\",\"english\":null},"
        "\"coverImage\":{\"large\":null},\"episodes\":null,\"averageScore\":null}]}}}";
    AnilistMedia out[6];
    size_t count = 0;

    assert(anilist_parse_trending(json, strlen(json), out, 6, &count) == 0);
    assert(count == 2);
    assert(out[0].id == 101 && out[0].episodes == 12 && out[0].average_score == 87);
    assert(strcmp(out[0].romaji, "A & B") == 0);
    assert(strcmp(out[0].cover_url, "https://img.test/a.jpg") == 0);
    assert(strcmp(out[0].banner_url, "https://img.test/banner.jpg") == 0);
    assert(out[1].id == 102 && out[1].episodes == 0 && out[1].english[0] == '\0');
}

static void test_invalid_json(void)
{
    AnilistMedia out[4];
    size_t count = 99;
    static const char *invalid[] = {
        "{broken",
        "{\"data\":{\"Page\":{\"media\":[,]}}}",
        "{\"data\":{\"Page\":{\"media\":[{} ,]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":truegarbage}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":01}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":1.}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":1e}]}}}",
        "{\"data\":{\"Page\":{\"media\":[{\"id\":1}]}}} trailing"
    };
    size_t i;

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

int main(void)
{
    test_valid_response();
    test_invalid_json();
    test_bounds_and_missing_fields();
    return 0;
}
