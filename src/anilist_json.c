#include "anilist_json.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef enum { J_OBJECT, J_ARRAY, J_STRING, J_PRIMITIVE } JType;
typedef struct { JType type; size_t start, end, next; } JToken;
typedef struct { const char *s; size_t len, pos, count; JToken *t; size_t cap; } JParser;

static void ws(JParser *p) { while (p->pos < p->len && isspace((unsigned char)p->s[p->pos])) p->pos++; }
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
            } else if (!strchr("\"\\/bfnrt", c)) return -1;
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
        if (p->pos < p->len && !isspace((unsigned char)p->s[p->pos]) &&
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
static int copy_string(const char *s, const JToken *t, size_t idx, char *dst, size_t cap) {
    size_t a, b, n, o=0;
    if (idx == (size_t)-1 || t[idx].type != J_STRING || cap == 0) return -1;
    a=t[idx].start; b=t[idx].end;
    while (a < b && o + 1 < cap) {
        unsigned char c=(unsigned char)s[a++];
        if (c=='\\' && a<b) {
            c=(unsigned char)s[a++];
            if (c=='u') {
                unsigned value=0;
                if (a+4>b) break;
                for (int k=0;k<4;k++) {
                    unsigned char h=(unsigned char)s[a++];
                    value=(value<<4)+(h>='0'&&h<='9'?h-'0':
                        h>='a'&&h<='f'?h-'a'+10:h-'A'+10);
                }
                c=value<=0x7f?(unsigned char)value:'?';
            }
            else if(c=='n') c='\n'; else if(c=='r') c='\r'; else if(c=='t') c='\t';
            else if(c=='b') c=' '; else if(c=='f') c=' ';
        }
        dst[o++]=(char)c;
    }
    dst[o]='\0'; n=o; return n ? 0 : -1;
}
static int number_value(const char *s, const JToken *t, size_t idx, int *out) {
    char buf[32], *end; size_t n;
    if (idx==(size_t)-1 || t[idx].type!=J_PRIMITIVE) return -1;
    n=t[idx].end-t[idx].start; if(!n || n>=sizeof(buf)) return -1;
    memcpy(buf,s+t[idx].start,n); buf[n]='\0';
    if (!strcmp(buf,"null")) return -1;
    errno=0; long v=strtol(buf,&end,10);
    if(errno || *end || v<0 || v>INT_MAX) return -1;
    *out=(int)v; return 0;
}
static int timestamp_value(const char *s, const JToken *t, size_t idx, int *out) {
    char buf[32], *end;
    size_t n;
    long value;
    if (idx==(size_t)-1 || t[idx].type!=J_PRIMITIVE) return -1;
    n=t[idx].end-t[idx].start;
    if (!n || n>=sizeof(buf)) return -1;
    memcpy(buf,s+t[idx].start,n);
    buf[n]='\0';
    errno=0;
    value=strtol(buf,&end,10);
    if (errno || *end || value<0 || value>INT_MAX) return -1;
    *out=(int)value;
    return 0;
}
static void get_text(const char *s,const JToken *t,size_t obj,const char *key,char *dst,size_t cap) {
    size_t v=object_get(s,t,obj,key); if(copy_string(s,t,v,dst,cap)) dst[0]='\0';
}
static void parse_media(const char *json, const JToken *tokens, size_t token,
                        AnilistMedia *item) {
    size_t title, cover, value;
    memset(item, 0, sizeof(*item));
    value=object_get(json,tokens,token,"id");
    (void)number_value(json,tokens,value,&item->id);
    title=object_get(json,tokens,token,"title");
    get_text(json,tokens,title,"romaji",item->romaji,sizeof(item->romaji));
    get_text(json,tokens,title,"english",item->english,sizeof(item->english));
    cover=object_get(json,tokens,token,"coverImage");
    get_text(json,tokens,cover,"large",item->cover_url,sizeof(item->cover_url));
    cover=object_get(json,tokens,token,"bannerImage");
    if (cover!=(size_t)-1 && tokens[cover].type==J_STRING)
        (void)copy_string(json,tokens,cover,item->banner_url,sizeof(item->banner_url));
    value=object_get(json,tokens,token,"episodes");
    (void)number_value(json,tokens,value,&item->episodes);
    value=object_get(json,tokens,token,"averageScore");
    (void)number_value(json,tokens,value,&item->average_score);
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
