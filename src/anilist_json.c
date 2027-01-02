#include "anilist_json.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

typedef enum { J_OBJECT, J_ARRAY, J_STRING, J_PRIMITIVE } JType;
typedef struct { JType type; size_t start, end, next; } JToken;
typedef struct { const char *s; size_t len, pos, count; JToken *t; size_t cap; } JParser;

static int is_json_whitespace(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static void ws(JParser *p) {
    while (p->pos < p->len &&
           is_json_whitespace((unsigned char)p->s[p->pos]))
        p->pos++;
}
static int token(JParser *p, JType type, size_t *idx) {
    if (p->count >= p->cap) return -1;
    *idx = p->count++;
    p->t[*idx] = (JToken){type, p->pos, p->pos, *idx + 1};
    return 0;
}
static int parse_value(JParser *p, unsigned depth, size_t *out);
static int parse_string(JParser *p, size_t *out) {
    size_t i;
    if (p->pos >= p->len || p->s[p->pos] != '"' || token(p, J_STRING, &i)) return -1;
    p->t[i].start = ++p->pos;
    while (p->pos < p->len) {
        unsigned char c = (unsigned char)p->s[p->pos++];
        if (c == '"') { p->t[i].end = p->pos - 1; p->t[i].next = p->count; *out = i; return 0; }
        if (c < 0x20) return -1;
        if (c == '\\') {
            if (p->pos >= p->len) return -1;
            c = (unsigned char)p->s[p->pos++];
            if (c == 'u') {
                for (int n=0;n<4;n++) if (p->pos >= p->len || !isxdigit((unsigned char)p->s[p->pos++])) return -1;
            } else if (c == 0 || !strchr("\"\\/bfnrt", c)) return -1;
        }
    }
    return -1;
}
static int parse_value(JParser *p, unsigned depth, size_t *out) {
    size_t i;
    ws(p);
    if (depth > 32 || p->pos >= p->len) return -1;
    char c = p->s[p->pos];
    if (c == '"') return parse_string(p, out);
    if (c == '{' || c == '[') {
        JType type = c == '{' ? J_OBJECT : J_ARRAY;
        if (token(p, type, &i)) return -1;
        p->pos++; ws(p);
        while (p->pos < p->len && p->s[p->pos] != (type == J_OBJECT ? '}' : ']')) {
            size_t child;
            if (type == J_OBJECT) {
                if (parse_string(p, &child)) return -1;
                ws(p);
                if (p->pos >= p->len || p->s[p->pos++] != ':') return -1;
            }
            if (parse_value(p, depth + 1, &child)) return -1;
            ws(p);
            if (p->pos < p->len && p->s[p->pos] == ',') {
                p->pos++;
                ws(p);
                /* JSON does not allow trailing commas in objects or arrays. */
                if (p->pos < p->len &&
                    p->s[p->pos] == (type == J_OBJECT ? '}' : ']')) return -1;
                continue;
            }
            break;
        }
        if (p->pos >= p->len || p->s[p->pos++] != (type == J_OBJECT ? '}' : ']')) return -1;
        p->t[i].end = p->pos; p->t[i].next = p->count; *out = i; return 0;
    }
    /* Validate JSON literals and number grammar instead of accepting any
       non-delimiter text as a primitive (e.g. "truegarbage"). */
    {
        size_t start = p->pos;
        if (c == 't' || c == 'f' || c == 'n') {
            const char *literal = c == 't' ? "true" : (c == 'f' ? "false" : "null");
            size_t literal_len = strlen(literal);
            if (p->len - p->pos < literal_len ||
                memcmp(p->s + p->pos, literal, literal_len) != 0) return -1;
            p->pos += literal_len;
        } else {
            if (c == '-') p->pos++;
            if (p->pos >= p->len) return -1;
            if (p->s[p->pos] == '0') {
                p->pos++;
                if (p->pos < p->len && isdigit((unsigned char)p->s[p->pos])) return -1;
            } else {
                if (p->s[p->pos] < '1' || p->s[p->pos] > '9') return -1;
                while (p->pos < p->len && isdigit((unsigned char)p->s[p->pos])) p->pos++;
            }
            if (p->pos < p->len && p->s[p->pos] == '.') {
                p->pos++;
                if (p->pos >= p->len || !isdigit((unsigned char)p->s[p->pos])) return -1;
                while (p->pos < p->len && isdigit((unsigned char)p->s[p->pos])) p->pos++;
            }
            if (p->pos < p->len && (p->s[p->pos] == 'e' || p->s[p->pos] == 'E')) {
                p->pos++;
                if (p->pos < p->len && (p->s[p->pos] == '+' || p->s[p->pos] == '-')) p->pos++;
                if (p->pos >= p->len || !isdigit((unsigned char)p->s[p->pos])) return -1;
                while (p->pos < p->len && isdigit((unsigned char)p->s[p->pos])) p->pos++;
            }
        }
        if (p->pos < p->len && !is_json_whitespace((unsigned char)p->s[p->pos]) &&
            p->s[p->pos] != ',' && p->s[p->pos] != ']' && p->s[p->pos] != '}') return -1;
        if (token(p, J_PRIMITIVE, &i)) return -1;
        p->t[i].start = start;
        p->t[i].end = p->pos;
        p->t[i].next = p->count;
        *out = i;
        return 0;
    }
}
static int equal_string(const char *s, const JToken *t, const char *key) {
    size_t n = strlen(key);
    return t->type == J_STRING && t->end - t->start == n &&
           memcmp(s + t->start, key, n) == 0;
}
static size_t object_get(const char *s, const JToken *t, size_t obj, const char *key) {
    size_t i;
    if (obj == (size_t)-1 || t[obj].type != J_OBJECT) return (size_t)-1;
    i = obj + 1;
    while (i < t[obj].next) {
        size_t value = i + 1;
        if (equal_string(s, &t[i], key)) return value;
        i = t[value].next;
    }
    return (size_t)-1;
}
static int hex_value(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int decode_hex4(const char *s, size_t *position, size_t end,
                       unsigned *value) {
    unsigned result = 0;
    if (*position + 4 > end) return -1;
    for (int i = 0; i < 4; ++i) {
        int digit = hex_value((unsigned char)s[(*position)++]);
        if (digit < 0) return -1;
        result = (result << 4) | (unsigned)digit;
    }
    *value = result;
    return 0;
}

static int append_utf8(char *dst, size_t capacity, size_t *used,
                       unsigned codepoint) {
    unsigned char bytes[4];
    size_t count;
    if (codepoint == 0) codepoint = ' ';
    if (codepoint <= 0x7f) {
        bytes[0] = (unsigned char)codepoint;
        count = 1;
    } else if (codepoint <= 0x7ff) {
        bytes[0] = (unsigned char)(0xc0 | (codepoint >> 6));
        bytes[1] = (unsigned char)(0x80 | (codepoint & 0x3f));
        count = 2;
    } else if (codepoint <= 0xffff) {
        bytes[0] = (unsigned char)(0xe0 | (codepoint >> 12));
        bytes[1] = (unsigned char)(0x80 | ((codepoint >> 6) & 0x3f));
        bytes[2] = (unsigned char)(0x80 | (codepoint & 0x3f));
        count = 3;
    } else {
        bytes[0] = (unsigned char)(0xf0 | (codepoint >> 18));
        bytes[1] = (unsigned char)(0x80 | ((codepoint >> 12) & 0x3f));
        bytes[2] = (unsigned char)(0x80 | ((codepoint >> 6) & 0x3f));
        bytes[3] = (unsigned char)(0x80 | (codepoint & 0x3f));
        count = 4;
    }
    if (*used + count >= capacity) return -1;
    memcpy(dst + *used, bytes, count);
    *used += count;
    dst[*used] = '\0';
    return 0;
}

static int copy_string(const char *s, const JToken *t, size_t idx,
                       char *dst, size_t cap) {
    size_t a, b, used = 0;
    if (!cap) return -1;
    dst[0] = '\0';
    if (idx == (size_t)-1 || t[idx].type != J_STRING) return -1;
    a = t[idx].start;
    b = t[idx].end;
    while (a < b) {
        unsigned char c = (unsigned char)s[a++];
        if (c == '\\') {
            unsigned codepoint;
            if (a >= b) break;
            c = (unsigned char)s[a++];
            if (c == 'u') {
                if (decode_hex4(s, &a, b, &codepoint) != 0) return -1;
                if (codepoint >= 0xd800 && codepoint <= 0xdbff) {
                    if (a + 6 <= b && s[a] == '\\' && s[a + 1] == 'u') {
                        unsigned low;
                        size_t low_position = a + 2;
                        if (decode_hex4(s, &low_position, b, &low) == 0 &&
                            low >= 0xdc00 && low <= 0xdfff) {
                            codepoint = 0x10000 +
                                ((codepoint - 0xd800) << 10) + (low - 0xdc00);
                            a = low_position;
                        } else {
                            codepoint = 0xfffd;
                        }
                    } else {
                        codepoint = 0xfffd;
                    }
                } else if (codepoint >= 0xdc00 && codepoint <= 0xdfff) {
                    codepoint = 0xfffd;
                }
                if (append_utf8(dst, cap, &used, codepoint) != 0) break;
                continue;
            }
            if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'b' || c == 'f') c = ' ';
        }
        if (used + 1 >= cap) break;
        dst[used++] = (char)c;
        dst[used] = '\0';
    }
    return used ? 0 : -1;
}

static int number_value(const char *s, const JToken *t, size_t idx, int *out) {
    char buf[32], *end;
    size_t n;
    long value;
    if (idx == (size_t)-1 || t[idx].type != J_PRIMITIVE) return -1;
    n = t[idx].end - t[idx].start;
    if (!n || n >= sizeof(buf)) return -1;
    memcpy(buf, s + t[idx].start, n);
    buf[n] = '\0';
    if (!strcmp(buf, "null")) return -1;
    errno = 0;
    value = strtol(buf, &end, 10);
    if (errno || *end || value < 0 || value > INT_MAX) return -1;
    *out = (int)value;
    return 0;
}

static int timestamp_value(const char *s, const JToken *t, size_t idx,
                           int *out) {
    char buf[32], *end;
    size_t n;
    long value;
    if (idx == (size_t)-1 || t[idx].type != J_PRIMITIVE) return -1;
    n = t[idx].end - t[idx].start;
    if (!n || n >= sizeof(buf)) return -1;
    memcpy(buf, s + t[idx].start, n);
    buf[n] = '\0';
    errno = 0;
    value = strtol(buf, &end, 10);
    if (errno || *end || value < 0 || value > INT_MAX) return -1;
    *out = (int)value;
    return 0;
}

static void get_text(const char *s,const JToken *t,size_t obj,const char *key,char *dst,size_t cap) {
    size_t v=object_get(s,t,obj,key); if(copy_string(s,t,v,dst,cap)) dst[0]='\0';
}
/* Copy a description while removing markup that may still appear in API
   responses. The GraphQL query requests asHtml:false, but this keeps the UI
   safe if AniList returns legacy <br>/<i> tags or other simple markup. */
static void copy_plain_description(const char *json, const JToken *tokens,
                                   size_t idx, char *dst, size_t cap)
{
    size_t a, b, out = 0;
    int in_tag = 0;
    if (!cap) return;
    dst[0] = '\0';
    if (idx == (size_t)-1 || tokens[idx].type != J_STRING) return;

    a = tokens[idx].start;
    b = tokens[idx].end;
    while (a < b && out + 1 < cap) {
        unsigned char ch = (unsigned char)json[a++];

        if (ch == '<') {
            in_tag = 1;
            continue;
        }
        if (in_tag) {
            if (ch == '>') {
                in_tag = 0;
                if (out && dst[out - 1] != ' ' && out + 1 < cap)
                    dst[out++] = ' ';
            }
            continue;
        }

        if (ch == '&') {
            if (b - a >= 4 && !memcmp(json + a, "amp;", 4)) {
                ch = '&'; a += 4;
            } else if (b - a >= 3 && !memcmp(json + a, "lt;", 3)) {
                ch = '<'; a += 3;
            } else if (b - a >= 3 && !memcmp(json + a, "gt;", 3)) {
                ch = '>'; a += 3;
            } else if (b - a >= 5 && !memcmp(json + a, "quot;", 5)) {
                ch = '"'; a += 5;
            } else if (b - a >= 5 && !memcmp(json + a, "apos;", 5)) {
                ch = '\''; a += 5;
            }
        }

        if (ch == '\\' && a < b) {
            ch = (unsigned char)json[a++];
            if (ch == 'n' || ch == 'r' || ch == 't') ch = ' ';
            else if (ch == 'b' || ch == 'f') ch = ' ';
            else if (ch == 'u' && a + 4 <= b) {
                unsigned value;
                if (decode_hex4(json, &a, b, &value) != 0) break;
                if (value >= 0xd800 && value <= 0xdbff) {
                    if (a + 6 <= b && json[a] == '\\' && json[a + 1] == 'u') {
                        unsigned low;
                        size_t low_position = a + 2;
                        if (decode_hex4(json, &low_position, b, &low) == 0 &&
                            low >= 0xdc00 && low <= 0xdfff) {
                            value = 0x10000 +
                                ((value - 0xd800) << 10) + (low - 0xdc00);
                            a = low_position;
                        } else {
                            value = 0xfffd;
                        }
                    } else {
                        value = 0xfffd;
                    }
                } else if (value >= 0xdc00 && value <= 0xdfff) {
                    value = 0xfffd;
                }
                if (value > 0x7f) {
                    if (append_utf8(dst, cap, &out, value) != 0) break;
                    continue;
                }
                ch = value == 0 ? ' ' : (unsigned char)value;
            }
        }

        if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
        if (ch == ' ' && (!out || dst[out - 1] == ' ')) continue;
        dst[out++] = (char)ch;
    }
    while (out && dst[out - 1] == ' ') --out;
    dst[out] = '\0';
}

static void parse_genres(const char *json, const JToken *tokens,
                         size_t array, char *dst, size_t cap)
{
    size_t i, used = 0;
    if (!cap) return;
    dst[0] = '\0';
    if (array == (size_t)-1 || tokens[array].type != J_ARRAY) return;

    for (i = array + 1; i < tokens[array].next; i = tokens[i].next) {
        size_t n;
        if (tokens[i].type != J_STRING) continue;
        n = tokens[i].end - tokens[i].start;
        if (used && used + 2 < cap) {
            dst[used++] = ',';
            dst[used++] = ' ';
        }
        if (n > cap - used - 1) n = cap - used - 1;
        if (!n) break;
        memcpy(dst + used, json + tokens[i].start, n);
        used += n;
        dst[used] = '\0';
        if (used + 2 >= cap) break;
    }
}

static void parse_media(const char *json, const JToken *tokens, size_t token,
                        AnilistMedia *item) {
    size_t title, cover, value, next_airing, genres;
    memset(item, 0, sizeof(*item));

    value = object_get(json, tokens, token, "id");
    (void)number_value(json, tokens, value, &item->id);

    title = object_get(json, tokens, token, "title");
    get_text(json, tokens, title, "romaji", item->romaji, sizeof(item->romaji));
    get_text(json, tokens, title, "english", item->english, sizeof(item->english));

    cover = object_get(json, tokens, token, "coverImage");
    /* Prefer AniList's highest-resolution poster. Keep "large" as the
       fallback for older entries or failed extraLarge requests. */
    get_text(json, tokens, cover, "extraLarge", item->extra_large_cover_url,
             sizeof(item->extra_large_cover_url));
    get_text(json, tokens, cover, "large", item->cover_url,
             sizeof(item->cover_url));
    if (item->extra_large_cover_url[0]) {
        char fallback[ANILIST_COVER_CAP];
        (void)snprintf(fallback, sizeof(fallback), "%s", item->cover_url);
        (void)snprintf(item->cover_url, sizeof(item->cover_url), "%s",
                       item->extra_large_cover_url);
        (void)snprintf(item->extra_large_cover_url,
                       sizeof(item->extra_large_cover_url), "%s", fallback);
    }

    cover = object_get(json, tokens, token, "bannerImage");
    if (cover != (size_t)-1 && tokens[cover].type == J_STRING)
        (void)copy_string(json, tokens, cover, item->banner_url,
                          sizeof(item->banner_url));

    value = object_get(json, tokens, token, "episodes");
    (void)number_value(json, tokens, value, &item->episodes);

    next_airing = object_get(json, tokens, token, "nextAiringEpisode");
    value = object_get(json, tokens, next_airing, "episode");
    (void)number_value(json, tokens, value, &item->next_airing_episode);

    /* Only estimate an omitted total when a next-airing episode is known.
       Otherwise leave zero to represent an unknown episode count. */
    if (item->episodes <= 0 && item->next_airing_episode > 1)
        item->episodes = item->next_airing_episode - 1;

    value = object_get(json, tokens, token, "averageScore");
    (void)number_value(json, tokens, value, &item->average_score);

    value = object_get(json, tokens, token, "description");
    copy_plain_description(json, tokens, value, item->description,
                           sizeof(item->description));

    genres = object_get(json, tokens, token, "genres");
    parse_genres(json, tokens, genres, item->genres, sizeof(item->genres));

    get_text(json, tokens, token, "format", item->format, sizeof(item->format));
    value = object_get(json, tokens, token, "seasonYear");
    (void)number_value(json, tokens, value, &item->season_year);
}

static void parse_media_array(const char *json, const JToken *tokens,
                              size_t array, AnilistMedia *items,
                              size_t capacity, size_t *count) {
    size_t i;
    *count=0;
    if (array==(size_t)-1 || tokens[array].type!=J_ARRAY) return;
    for (i=array+1;i<tokens[array].next && *count<capacity;i=tokens[i].next) {
        AnilistMedia item;
        if (tokens[i].type!=J_OBJECT) continue;
        parse_media(json,tokens,i,&item);
        if(item.id>0 && (item.romaji[0] || item.english[0]))
            items[(*count)++]=item;
    }
}

int anilist_parse_catalog(const char *json, size_t length,
                          AnilistMedia *trending, size_t trending_capacity,
                          size_t *trending_count, AnilistMedia *seasonal,
                          size_t seasonal_capacity, size_t *seasonal_count,
                          AnilistSchedule *schedule, size_t schedule_capacity,
                          size_t *schedule_count) {
    JToken *tokens;
    JParser parser;
    size_t root, data, trending_page, seasonal_page, schedule_page;
    size_t trending_array, seasonal_array, schedule_array, i;

    if (trending_count) *trending_count=0;
    if (seasonal_count) *seasonal_count=0;
    if (schedule_count) *schedule_count=0;
    if (!json || !trending || !trending_capacity || !trending_count ||
        !seasonal || !seasonal_capacity || !seasonal_count ||
        !schedule || !schedule_capacity || !schedule_count ||
        length>1024*1024) return -1;
    tokens=calloc(8192,sizeof(*tokens));
    if (!tokens) return -2;
    parser=(JParser){json,length,0,0,tokens,8192};
    if (parse_value(&parser,0,&root)) { free(tokens); return -3; }
    ws(&parser);
    if (parser.pos!=length || tokens[root].type!=J_OBJECT) {
        free(tokens);
        return -3;
    }
    data=object_get(json,tokens,root,"data");
    trending_page=object_get(json,tokens,data,"trending");
    if (trending_page==(size_t)-1)
        trending_page=object_get(json,tokens,data,"Page");
    seasonal_page=object_get(json,tokens,data,"seasonal");
    schedule_page=object_get(json,tokens,data,"schedule");
    trending_array=object_get(json,tokens,trending_page,"media");
    seasonal_array=object_get(json,tokens,seasonal_page,"media");
    schedule_array=object_get(json,tokens,schedule_page,"airingSchedules");
    if (trending_array==(size_t)-1 || tokens[trending_array].type!=J_ARRAY) {
        free(tokens);
        return -4;
    }
    parse_media_array(json,tokens,trending_array,trending,trending_capacity,
                      trending_count);
    parse_media_array(json,tokens,seasonal_array,seasonal,seasonal_capacity,
                      seasonal_count);
    if (schedule_array!=(size_t)-1 && tokens[schedule_array].type==J_ARRAY) {
        for (i=schedule_array+1;
             i<tokens[schedule_array].next && *schedule_count<schedule_capacity;
             i=tokens[i].next) {
            size_t value, media;
            AnilistSchedule item;
            if (tokens[i].type!=J_OBJECT) continue;
            memset(&item,0,sizeof(item));
            value=object_get(json,tokens,i,"airingAt");
            if (timestamp_value(json,tokens,value,&item.airing_at)!=0) continue;
            value=object_get(json,tokens,i,"episode");
            (void)number_value(json,tokens,value,&item.episode);
            media=object_get(json,tokens,i,"media");
            if (media==(size_t)-1 || tokens[media].type!=J_OBJECT) continue;
            parse_media(json,tokens,media,&item.media);
            if (item.media.id>0 &&
                (item.media.romaji[0] || item.media.english[0]))
                schedule[(*schedule_count)++]=item;
        }
    }
    free(tokens);
    return 0;
}

int anilist_parse_trending(const char *json, size_t length, AnilistMedia *items,
                           size_t capacity, size_t *count) {
    AnilistMedia seasonal[1];
    AnilistSchedule schedule[1];
    size_t seasonal_count, schedule_count;
    if (!items || !capacity || !count) {
        if (count) *count=0;
        return -1;
    }
    return anilist_parse_catalog(json,length,items,capacity,count,
                                 seasonal,1,&seasonal_count,
                                 schedule,1,&schedule_count);
}
