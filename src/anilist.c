#include "anilist.h"

#include <SDL.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

extern void lp_boot_log(const char *step);

#include <orbis/Http.h>
#include <orbis/Net.h>
#include <orbis/Ssl.h>
#include <orbis/Sysmodule.h>

/* Follow the OpenOrbis samples/net_http initialization sequence. Network
   setup is owned by the AniList worker rather than the render thread. */
#define ANILIST_URL "https://graphql.anilist.co"
#define ANILIST_AGENT "LunaPulse-PS4/1.0"
#define NET_POOL_BYTES (4 * 1024)
#define SSL_POOL_BYTES (128 * 1024)
#define HTTP_POOL_BYTES (128 * 1024)
#define RESPONSE_CHUNK_BYTES 4096

static int net_pool_id = -1;
static int ssl_context_id = -1;
static int http_context_id = -1;
/* The PS4 HTTP subsystem/context is shared by catalog, artwork, and updater
   workers. Serialize complete requests so worker overlap cannot race the
   platform HTTP context or its request lifecycle. */
static SDL_mutex *http_request_mutex;

/* Keep the query compact enough for build_catalog_payload's fixed buffer.
   All three catalog groups return the same complete media metadata so Home,
   Browse, and Title Details can use one consistent parser/data model.
   Request both poster sizes: the parser prefers "extraLarge" and retains
   "large" as the fallback. bannerImage is returned at its original CDN size. */
static const char graphql_query[] =
    "query($season: MediaSeason!, $year: Int!, $from: Int!, $to: Int!) { "
    "trending: Page(page: 1, perPage: 24) { media(type: ANIME, sort: TRENDING_DESC) { "
    "id title { romaji english } coverImage { large extraLarge } bannerImage "
    "episodes nextAiringEpisode { episode } averageScore description(asHtml: false) "
    "genres format seasonYear } } "
    "seasonal: Page(page: 1, perPage: 24) { media(type: ANIME, season: $season, "
    "seasonYear: $year, sort: POPULARITY_DESC) { id title { romaji english } "
    "coverImage { large extraLarge } bannerImage episodes nextAiringEpisode { episode } "
    "averageScore description(asHtml: false) genres format seasonYear } } "
    "schedule: Page(page: 1, perPage: 24) { airingSchedules(airingAt_greater: $from, "
    "airingAt_lesser: $to, sort: TIME) { airingAt episode media { id "
    "title { romaji english } coverImage { large extraLarge } bannerImage episodes "
    "nextAiringEpisode { episode } averageScore description(asHtml: false) "
    "genres format seasonYear } } } }";

static int build_catalog_payload(char *payload, size_t capacity)
{
    static const char *seasons[] = {"WINTER", "SPRING", "SUMMER", "FALL"};
    time_t now = time(NULL);
    struct tm *utc = gmtime(&now);
    int month = utc ? utc->tm_mon + 1 : 1;
    int year = utc ? utc->tm_year + 1900 : 2026;
    int season = month >= 10 ? 3 : (month >= 7 ? 2 : (month >= 4 ? 1 : 0));
    long long from = (long long)now;
    long long to = from + 7LL * 24LL * 60LL * 60LL;
    int written = snprintf(payload, capacity,
        "{\"query\":\"%s\",\"variables\":{\"season\":\"%s\","
        "\"year\":%d,\"from\":%lld,\"to\":%lld}}",
        graphql_query, seasons[season], year, from, to);
    return written > 0 && (size_t)written < capacity ? 0 : -1;
}

static void close_request(int request_id, int connection_id, int template_id)
{
    if (request_id >= 0) sceHttpDeleteRequest(request_id);
    if (connection_id >= 0) sceHttpDeleteConnection(connection_id);
    if (template_id >= 0) sceHttpDeleteTemplate(template_id);
}

static int initialize_http(void)
{
    int result;

    if (http_context_id >= 0) return 0;

    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET) < 0)
        return -1;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP) < 0)
        return -2;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL) < 0)
        return -3;

    /* Do not continue with pool creation if the network subsystem itself
       failed to initialize. The previous code overwrote this result with the
       pool ID, masking a failed sceNetInit call. */
    result = sceNetInit();
    if (result < 0) return -4;

    net_pool_id = sceNetPoolCreate("LunaPulseNet", NET_POOL_BYTES, 0);
    if (net_pool_id < 0) {
        sceNetTerm();
        return -5;
    }

    ssl_context_id = sceSslInit(SSL_POOL_BYTES);
    if (ssl_context_id < 0) {
        sceNetPoolDestroy(net_pool_id);
        net_pool_id = -1;
        sceNetTerm();
        return -6;
    }

    http_context_id = sceHttpInit(net_pool_id, ssl_context_id, HTTP_POOL_BYTES);
    if (http_context_id < 0) {
        sceSslTerm(ssl_context_id);
        sceNetPoolDestroy(net_pool_id);
        ssl_context_id = -1;
        net_pool_id = -1;
        sceNetTerm();
        return -7;
    }
    return 0;
}

int anilist_network_init(void)
{
    int result;
    if (!http_request_mutex) {
        http_request_mutex = SDL_CreateMutex();
        if (!http_request_mutex) return -80;
    }
    if (SDL_LockMutex(http_request_mutex) != 0) return -81;
    result = initialize_http();
    SDL_UnlockMutex(http_request_mutex);
    return result;
}

static int fetch_catalog_impl(char *response, size_t response_capacity,
                          size_t *response_size)
{
    int result, template_id = -1, connection_id = -1, request_id = -1;
    int status_code = 0;
    char graphql_payload[2048];
    size_t payload_size;
    size_t used = 0;
    uint8_t chunk[RESPONSE_CHUNK_BYTES];

    if (response_size) *response_size = 0;
    if (!response || response_capacity < 2 || !response_size) return -20;
    response[0] = '\0';
    if (build_catalog_payload(graphql_payload, sizeof(graphql_payload)) != 0)
        return -21;
    payload_size = strlen(graphql_payload);

    result = initialize_http();
    if (result < 0) return result;

    template_id = sceHttpCreateTemplate(http_context_id, ANILIST_AGENT,
                                        ORBIS_HTTP_VERSION_1_1, 1);
    if (template_id < 0) return -8;

    /* Do not install a permissive SSL callback. The platform HTTP client
       keeps its normal certificate and hostname verification behavior. */
    connection_id = sceHttpCreateConnectionWithURL(template_id, ANILIST_URL, 1);
    if (connection_id < 0) {
        close_request(-1, -1, template_id);
        return -9;
    }

    request_id = sceHttpCreateRequestWithURL(
        connection_id, ORBIS_METHOD_POST, ANILIST_URL,
        (uint64_t)payload_size);
    if (request_id < 0) {
        close_request(-1, connection_id, template_id);
        return -10;
    }

    result = sceHttpAddRequestHeader(request_id, "Content-Type",
                                     "application/json", 0);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -11;
    }
    result = sceHttpAddRequestHeader(request_id, "Accept",
                                     "application/json", 0);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -12;
    }

    result = sceHttpSendRequest(request_id, graphql_payload, payload_size);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -13;
    }

    lp_boot_log("HTTP CATALOG: get status begin");
    result = sceHttpGetStatusCode(request_id, &status_code);
    lp_boot_log(result >= 0 ? "HTTP CATALOG: get status returned" : "HTTP CATALOG: get status failed");
    if (result < 0 || status_code != 200) {
        close_request(request_id, connection_id, template_id);
        return status_code > 0 ? -1000 - status_code : -14;
    }

    lp_boot_log("HTTP CATALOG: response read begin");
    for (;;) {
        int received = sceHttpReadData(request_id, chunk, sizeof(chunk));
        if (received < 0) {
            close_request(request_id, connection_id, template_id);
            response[0] = '\0';
            return -15;
        }
        if (received == 0) break;
        if ((size_t)received >= response_capacity - used) {
            close_request(request_id, connection_id, template_id);
            response[0] = '\0';
            return -16;
        }
        memcpy(response + used, chunk, (size_t)received);
        used += (size_t)received;
    }

    response[used] = '\0';
    *response_size = used;
    close_request(request_id, connection_id, template_id);
    return 0;
}

/* Fetch one additional trending page on demand. This deliberately uses the
   same checked OpenOrbis HTTP stack as the initial catalog request. The caller
   owns the response buffer; no catalog or artwork data is written to storage. */
static int fetch_trending_page_impl(int page, char *response,
                                size_t response_capacity,
                                size_t *response_size)
{
    static const char query[] =
        "query { Page(page: %d, perPage: 24) { media(type: ANIME, "
        "sort: TRENDING_DESC) { id title { romaji english } "
        "coverImage { large extraLarge } bannerImage episodes "
        "nextAiringEpisode { episode } averageScore "
        "description(asHtml: false) genres format seasonYear } } }";
    int result, template_id = -1, connection_id = -1, request_id = -1;
    int status_code = 0;
    char graphql_payload[2048];
    char query_text[1800];
    size_t payload_size, used = 0;
    uint8_t chunk[RESPONSE_CHUNK_BYTES];

    if (response_size) *response_size = 0;
    if (page < 2 || page > 100 || !response || response_capacity < 2 ||
        !response_size) return -50;
    response[0] = '\0';

    result = snprintf(query_text, sizeof(query_text), query, page);
    if (result <= 0 || (size_t)result >= sizeof(query_text)) return -51;
    result = snprintf(graphql_payload, sizeof(graphql_payload),
                      "{\"query\":\"%s\"}", query_text);
    if (result <= 0 || (size_t)result >= sizeof(graphql_payload)) return -51;
    payload_size = strlen(graphql_payload);

    result = initialize_http();
    if (result < 0) return result;
    template_id = sceHttpCreateTemplate(http_context_id, ANILIST_AGENT,
                                        ORBIS_HTTP_VERSION_1_1, 1);
    if (template_id < 0) return -52;
    connection_id = sceHttpCreateConnectionWithURL(template_id, ANILIST_URL, 1);
    if (connection_id < 0) {
        close_request(-1, -1, template_id);
        return -53;
    }
    request_id = sceHttpCreateRequestWithURL(
        connection_id, ORBIS_METHOD_POST, ANILIST_URL, (uint64_t)payload_size);
    if (request_id < 0) {
        close_request(-1, connection_id, template_id);
        return -54;
    }
    result = sceHttpAddRequestHeader(request_id, "Content-Type",
                                     "application/json", 0);
    if (result >= 0)
        result = sceHttpAddRequestHeader(request_id, "Accept",
                                         "application/json", 0);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -55;
    }
    result = sceHttpSendRequest(request_id, graphql_payload, payload_size);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -56;
    }
    result = sceHttpGetStatusCode(request_id, &status_code);
    if (result < 0 || status_code != 200) {
        close_request(request_id, connection_id, template_id);
        return status_code > 0 ? -3000 - status_code : -57;
    }
    for (;;) {
        int received = sceHttpReadData(request_id, chunk, sizeof(chunk));
        if (received < 0) {
            close_request(request_id, connection_id, template_id);
            response[0] = '\0';
            return -58;
        }
        if (received == 0) break;
        if ((size_t)received > response_capacity - used - 1) {
            close_request(request_id, connection_id, template_id);
            response[0] = '\0';
            return -59;
        }
        memcpy(response + used, chunk, (size_t)received);
        used += (size_t)received;
    }
    response[used] = '\0';
    *response_size = used;
    close_request(request_id, connection_id, template_id);
    return 0;
}



/* Read release metadata from the official LunaPulse GitHub repository. This
   uses the same checked HTTPS client as AniList and never writes metadata to
   the PS4 filesystem. */
static int fetch_latest_release_impl(char *response, size_t response_capacity,
                                 size_t *response_size)
{
    static const char url[] =
        "https://api.github.com/repos/jaymaking765/LunaPulse-PS4/releases/tags/latest";
    int result, template_id = -1, connection_id = -1, request_id = -1;
    int status_code = 0;
    size_t used = 0;
    uint8_t chunk[RESPONSE_CHUNK_BYTES];

    if (response_size) *response_size = 0;
    if (!response || response_capacity < 2 || !response_size) return -70;
    response[0] = '\0';
    result = initialize_http();
    if (result < 0) return result;

    template_id = sceHttpCreateTemplate(http_context_id, ANILIST_AGENT,
                                        ORBIS_HTTP_VERSION_1_1, 1);
    if (template_id < 0) return -71;
    connection_id = sceHttpCreateConnectionWithURL(template_id, url, 1);
    if (connection_id < 0) {
        close_request(-1, -1, template_id);
        return -72;
    }
    request_id = sceHttpCreateRequestWithURL(
        connection_id, ORBIS_METHOD_GET, url, 0);
    if (request_id < 0) {
        close_request(-1, connection_id, template_id);
        return -73;
    }
    result = sceHttpAddRequestHeader(request_id, "Accept",
                                     "application/vnd.github+json", 0);
    if (result >= 0)
        result = sceHttpAddRequestHeader(request_id, "X-GitHub-Api-Version",
                                         "2022-11-28", 0);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -74;
    }
    result = sceHttpSendRequest(request_id, NULL, 0);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -75;
    }
    result = sceHttpGetStatusCode(request_id, &status_code);
    if (result < 0 || status_code != 200) {
        close_request(request_id, connection_id, template_id);
        return status_code > 0 ? -4000 - status_code : -76;
    }
    for (;;) {
        int received = sceHttpReadData(request_id, chunk, sizeof(chunk));
        if (received < 0) {
            close_request(request_id, connection_id, template_id);
            response[0] = '\\0';
            return -77;
        }
        if (received == 0) break;
        if ((size_t)received > response_capacity - used - 1) {
            close_request(request_id, connection_id, template_id);
            response[0] = '\\0';
            return -78;
        }
        memcpy(response + used, chunk, (size_t)received);
        used += (size_t)received;
    }
    response[used] = '\\0';
    *response_size = used;
    close_request(request_id, connection_id, template_id);
    return 0;
}

/* AniList cover and banner artwork are served from this CDN host. Keep URL
   validation narrow: metadata from the API must not turn the image worker into
   an arbitrary-URL fetcher. Both image paths remain original-size byte streams;
   decoding/scaling belongs to the image-cache/rendering layer. */
static int valid_cover_url(const char *url)
{
    static const char prefix[] =
        "https://s4.anilist.co/file/anilistcdn/media/";
    size_t i;
    if (!url || strncmp(url, prefix, sizeof(prefix) - 1) != 0)
        return 0;
    for (i = sizeof(prefix) - 1; url[i]; ++i) {
        unsigned char c = (unsigned char)url[i];
        if (c <= 0x20 || c == '"' || c == '\\' || c == '#')
            return 0;
    }
    return i > sizeof(prefix) - 1 && i < 240;
}

static int fetch_cover_impl(const char *url, uint8_t *image,
                        size_t image_capacity, size_t *image_size)
{
    int result, template_id = -1, connection_id = -1, request_id = -1;
    int status_code = 0;
    size_t used = 0;
    uint8_t chunk[RESPONSE_CHUNK_BYTES];

    if (image_size) *image_size = 0;
    if (!image || image_capacity < 16 ||
        image_capacity > ANILIST_COVER_MAX_BYTES ||
        !image_size || !valid_cover_url(url))
        return -30;
    image[0] = 0;

    result = initialize_http();
    if (result < 0) return result;

    template_id = sceHttpCreateTemplate(http_context_id, ANILIST_AGENT,
                                        ORBIS_HTTP_VERSION_1_1, 1);
    if (template_id < 0) return -31;

    lp_boot_log("HTTP ARTWORK: create connection begin");
    connection_id = sceHttpCreateConnectionWithURL(template_id, url, 1);
    lp_boot_log(connection_id >= 0 ? "HTTP ARTWORK: create connection ok" : "HTTP ARTWORK: create connection failed");
    if (connection_id < 0) {
        close_request(-1, -1, template_id);
        return -32;
    }

    request_id = sceHttpCreateRequestWithURL(
        connection_id, ORBIS_METHOD_GET, url, 0);
    if (request_id < 0) {
        close_request(-1, connection_id, template_id);
        return -33;
    }

    result = sceHttpAddRequestHeader(request_id, "Accept",
                                     "image/jpeg,image/png", 0);
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -34;
    }

    lp_boot_log("HTTP ARTWORK: send request begin");
    result = sceHttpSendRequest(request_id, NULL, 0);
    lp_boot_log(result >= 0 ? "HTTP ARTWORK: send request returned" : "HTTP ARTWORK: send request failed");
    if (result < 0) {
        close_request(request_id, connection_id, template_id);
        return -35;
    }

    lp_boot_log("HTTP ARTWORK: get status begin");
    result = sceHttpGetStatusCode(request_id, &status_code);
    lp_boot_log(result >= 0 ? "HTTP ARTWORK: get status returned" : "HTTP ARTWORK: get status failed");
    if (result < 0 || status_code != 200) {
        close_request(request_id, connection_id, template_id);
        return status_code > 0 ? -2000 - status_code : -36;
    }

    lp_boot_log("HTTP ARTWORK: response read begin");
    for (;;) {
        int received = sceHttpReadData(request_id, chunk, sizeof(chunk));
        if (received < 0) {
            close_request(request_id, connection_id, template_id);
            image[0] = 0;
            return -37;
        }
        if (received == 0) break;
        if ((size_t)received > image_capacity - used) {
            close_request(request_id, connection_id, template_id);
            image[0] = 0;
            return -38;
        }
        memcpy(image + used, chunk, (size_t)received);
        used += (size_t)received;
    }

    lp_boot_log("HTTP ARTWORK: response read complete");
    close_request(request_id, connection_id, template_id);
    if (used < 4) {
        image[0] = 0;
        return -39;
    }

    /* Reject non-JPEG/non-PNG bodies before passing bytes to stb_image. */
    if (!((image[0] == 0xff && image[1] == 0xd8 &&
           image[2] == 0xff) ||
          (image[0] == 0x89 && image[1] == 'P' &&
           image[2] == 'N' && image[3] == 'G'))) {
        image[0] = 0;
        return -40;
    }

    *image_size = used;
    return 0;
}


/* Public network entry points all pass through one mutex. Each implementation
   owns its complete HTTP request lifecycle while holding this lock. */
static int lock_http_request(void)
{
    if (!http_request_mutex) return -80;
    return SDL_LockMutex(http_request_mutex) == 0 ? 0 : -81;
}

int anilist_fetch_catalog(char *response, size_t response_capacity,
                          size_t *response_size)
{
    int result = lock_http_request();
    if (result < 0) return result;
    result = fetch_catalog_impl(response, response_capacity, response_size);
    SDL_UnlockMutex(http_request_mutex);
    return result;
}

int anilist_fetch_trending_page(int page, char *response,
                                size_t response_capacity,
                                size_t *response_size)
{
    int result = lock_http_request();
    if (result < 0) return result;
    result = fetch_trending_page_impl(page, response, response_capacity,
                                      response_size);
    SDL_UnlockMutex(http_request_mutex);
    return result;
}

int anilist_fetch_latest_release(char *response, size_t response_capacity,
                                 size_t *response_size)
{
    int result = lock_http_request();
    if (result < 0) return result;
    result = fetch_latest_release_impl(response, response_capacity,
                                       response_size);
    SDL_UnlockMutex(http_request_mutex);
    return result;
}

int anilist_fetch_cover(const char *url, uint8_t *image,
                        size_t image_capacity, size_t *image_size)
{
    int result = lock_http_request();
    if (result < 0) return result;
    result = fetch_cover_impl(url, image, image_capacity, image_size);
    SDL_UnlockMutex(http_request_mutex);
    return result;
}
