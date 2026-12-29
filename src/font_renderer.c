#include "font_renderer.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LP_FONT_ATLAS_W 2048
#define LP_FONT_ATLAS_H 1024
#define LP_FONT_BASE_PX 96.0f
#define LP_FONT_FIRST 32
#define LP_FONT_LAST 255
#define LP_FONT_COUNT (LP_FONT_LAST - LP_FONT_FIRST + 1)
#define LP_FONT_FILE_MAX (4u * 1024u * 1024u)
#define LP_TEXT_TEXTURE_MAX_WIDTH 2048
#define LP_TEXT_TEXTURE_MAX_HEIGHT 256
#define LP_TEXT_CACHE_CAPACITY 384
#define LP_TEXT_CACHE_TEXT_MAX 256

/* All layout decisions are rounded once to the nearest physical pixel. */
static int lp_pixel_round(float value)
{
    return value >= 0.0f ? (int)(value + 0.5f) : (int)(value - 0.5f);
}

typedef struct {
    SDL_Rect source;
    int width;
    int height;
    int x_offset;
    int y_offset;
    float advance;
} LpGlyph;

static SDL_Texture *font_atlas;
static SDL_Surface *font_atlas_surface;
static LpGlyph font_glyphs[LP_FONT_COUNT];
static float font_ascent;
static float font_line_height;
static SDL_Renderer *font_renderer;
static uint32_t text_cache_clock;

typedef struct {
    SDL_Texture *texture;
    char text[LP_TEXT_CACHE_TEXT_MAX];
    int pixel_size;
    Uint8 red, green, blue;
    uint32_t last_used;
} LpTextTexture;

static LpTextTexture text_cache[LP_TEXT_CACHE_CAPACITY];

/* Decode one UTF-8 scalar without reading beyond the terminating NUL.
   Invalid sequences become '?' and always advance by at least one byte. */
static uint32_t lp_utf8_next(const unsigned char **cursor)
{
    const unsigned char *p = *cursor;
    uint32_t cp;

    if (!p || !*p) return 0;
    if (p[0] < 0x80) {
        *cursor = p + 1;
        return p[0];
    }
    if (p[0] >= 0xC2 && p[0] <= 0xDF && p[1] != 0 &&
        p[1] >= 0x80 && p[1] <= 0xBF) {
        cp = ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
        *cursor = p + 2;
        return cp;
    }
    if (p[0] >= 0xE0 && p[0] <= 0xEF &&
        p[1] != 0 && p[1] >= 0x80 && p[1] <= 0xBF &&
        p[2] != 0 && p[2] >= 0x80 && p[2] <= 0xBF &&
        !(p[0] == 0xE0 && p[1] < 0xA0) &&
        !(p[0] == 0xED && p[1] >= 0xA0)) {
        cp = ((uint32_t)(p[0] & 0x0F) << 12) |
             ((uint32_t)(p[1] & 0x3F) << 6) | (uint32_t)(p[2] & 0x3F);
        *cursor = p + 3;
        return cp;
    }
    if (p[0] >= 0xF0 && p[0] <= 0xF4 &&
        p[1] != 0 && p[1] >= 0x80 && p[1] <= 0xBF &&
        p[2] != 0 && p[2] >= 0x80 && p[2] <= 0xBF &&
        p[3] != 0 && p[3] >= 0x80 && p[3] <= 0xBF &&
        !(p[0] == 0xF0 && p[1] < 0x90) &&
        !(p[0] == 0xF4 && p[1] >= 0x90)) {
        cp = ((uint32_t)(p[0] & 0x07) << 18) |
             ((uint32_t)(p[1] & 0x3F) << 12) |
             ((uint32_t)(p[2] & 0x3F) << 6) | (uint32_t)(p[3] & 0x3F);
        *cursor = p + 4;
        return cp;
    }

    *cursor = p + 1;
    return (uint32_t)'?';
}

/* InterVariable contains Latin-1 glyphs. Map common typographic punctuation
   to ASCII equivalents, retain supported accented Latin characters, and use
   a visible replacement for scripts not present in this bundled font. */
static uint32_t lp_supported_codepoint(uint32_t cp)
{
    switch (cp) {
    case 0x00A0: return (uint32_t)' ';
    case 0x2018: case 0x2019: return 39u;
    case 0x201C: case 0x201D: return (uint32_t)'"';
    case 0x2013: case 0x2014: return (uint32_t)'-';
    case 0x2022: return (uint32_t)'|';
    case 0x2026: return (uint32_t)'.';
    case 0x2605: case 0x2606: return (uint32_t)'*';
    default: break;
    }
    if (cp >= LP_FONT_FIRST && cp <= LP_FONT_LAST) return cp;
    return (uint32_t)'?';
}

static size_t lp_append_utf8(char *output, size_t used, size_t capacity,
                             uint32_t cp)
{
    size_t needed = cp < 0x80 ? 1u : (cp < 0x800 ? 2u : 3u);
    if (used + needed >= capacity) return used;
    if (needed == 1) {
        output[used++] = (char)cp;
    } else if (needed == 2) {
        output[used++] = (char)(0xC0 | (cp >> 6));
        output[used++] = (char)(0x80 | (cp & 0x3F));
    } else {
        output[used++] = (char)(0xE0 | (cp >> 12));
        output[used++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        output[used++] = (char)(0x80 | (cp & 0x3F));
    }
    return used;
}

static size_t lp_supported_text(const char *input, char *output, size_t capacity)
{
    size_t used = 0;
    const unsigned char *cursor = (const unsigned char *)input;
    if (!input || !output || capacity == 0) return 0;

    while (*cursor) {
        uint32_t cp = lp_utf8_next(&cursor);
        if (cp == 0x2665 || cp == 0x2661) {
            if (used + 2 >= capacity) break;
            output[used++] = '<';
            output[used++] = '3';
            continue;
        }
        cp = lp_supported_codepoint(cp);
        {
            size_t next = lp_append_utf8(output, used, capacity, cp);
            if (next == used) break;
            used = next;
        }
    }
    output[used] = '\0';
    return used;
}

static int render_copy_clipped(SDL_Renderer *renderer, SDL_Texture *texture,
                               const SDL_Rect *source,
                               const SDL_Rect *destination,
                               int output_width, int output_height)
{
    SDL_Rect original, clipped, source_rect;
    int texture_width, texture_height;

    if (!renderer || !texture || !destination ||
        destination->w <= 0 || destination->h <= 0 ||
        output_width <= 0 || output_height <= 0)
        return -1;
    if (SDL_QueryTexture(texture, NULL, NULL,
                         &texture_width, &texture_height) != 0 ||
        texture_width <= 0 || texture_height <= 0)
        return -1;

    original = *destination;
    clipped = original;
    if (clipped.x < 0) {
        clipped.w += clipped.x;
        clipped.x = 0;
    }
    if (clipped.y < 0) {
        clipped.h += clipped.y;
        clipped.y = 0;
    }
    if (clipped.x >= output_width || clipped.y >= output_height) return 0;
    if (clipped.x + clipped.w > output_width)
        clipped.w = output_width - clipped.x;
    if (clipped.y + clipped.h > output_height)
        clipped.h = output_height - clipped.y;
    if (clipped.w <= 0 || clipped.h <= 0) return 0;

    source_rect = source ? *source
                         : (SDL_Rect){0, 0, texture_width, texture_height};
    if (source_rect.x < 0 || source_rect.y < 0 ||
        source_rect.w <= 0 || source_rect.h <= 0 ||
        source_rect.x + source_rect.w > texture_width ||
        source_rect.y + source_rect.h > texture_height)
        return -1;
    {
        int left = clipped.x - original.x;
        int top = clipped.y - original.y;
        int right = original.x + original.w - clipped.x - clipped.w;
        int bottom = original.y + original.h - clipped.y - clipped.h;
        int source_left = (int)((double)left * source_rect.w / original.w);
        int source_top = (int)((double)top * source_rect.h / original.h);
        int source_right = (int)((double)right * source_rect.w / original.w);
        int source_bottom = (int)((double)bottom * source_rect.h / original.h);
        source_rect.x += source_left;
        source_rect.y += source_top;
        source_rect.w -= source_left + source_right;
        source_rect.h -= source_top + source_bottom;
    }
    if (source_rect.w <= 0 || source_rect.h <= 0) return 0;
    return SDL_RenderCopy(renderer, texture, &source_rect, &clipped);
}

static int load_font_bytes(unsigned char **bytes_out, size_t *size_out)
{
    char path[1024];
    char *base;
    SDL_RWops *file;
    Sint64 file_size;
    unsigned char *bytes;

    base = SDL_GetBasePath();
    path[0] = '\0';
    if (base) {
        if (snprintf(path, sizeof(path), "%sassets/fonts/InterVariable.ttf", base)
            >= (int)sizeof(path)) {
            SDL_free(base);
            return -1;
        }
        SDL_free(base);
    }

    /* SDL_GetBasePath is not implemented consistently by every OpenOrbis
       SDL build. Try the PS4 application mount explicitly, then the app's
       working directory, before giving up on the bundled font. */
    file = path[0] ? SDL_RWFromFile(path, "rb") : NULL;
    if (!file) {
        snprintf(path, sizeof(path), "/app0/assets/fonts/InterVariable.ttf");
        file = SDL_RWFromFile(path, "rb");
    }
    if (!file) {
        snprintf(path, sizeof(path), "assets/fonts/InterVariable.ttf");
        file = SDL_RWFromFile(path, "rb");
    }
    if (!file) {
        SDL_Log("LunaPulse: cannot open bundled Inter font (last path %s): %s",
                path, SDL_GetError());
        return -1;
    }
    file_size = SDL_RWsize(file);
    if (file_size <= 0 || (uint64_t)file_size > LP_FONT_FILE_MAX) {
        SDL_RWclose(file);
        return -1;
    }
    bytes = (unsigned char *)malloc((size_t)file_size);
    if (!bytes) {
        SDL_RWclose(file);
        return -1;
    }
    if (SDL_RWread(file, bytes, 1, (size_t)file_size) != (size_t)file_size) {
        free(bytes);
        SDL_RWclose(file);
        return -1;
    }
    SDL_RWclose(file);
    *bytes_out = bytes;
    *size_out = (size_t)file_size;
    return 0;
}

int lp_font_init(SDL_Renderer *renderer)
{
    unsigned char *font_bytes = NULL;
    size_t font_size = 0;
    stbtt_fontinfo info;
    SDL_Surface *atlas = NULL;
    float scale;
    int ascent, descent, line_gap;
    int pen_x = 2, pen_y = 2, row_height = 0;

    if (!renderer || font_atlas) return font_atlas ? 0 : -1;
    if (load_font_bytes(&font_bytes, &font_size) != 0) return -1;
    (void)font_size;

    if (!stbtt_InitFont(&info, font_bytes,
                        stbtt_GetFontOffsetForIndex(font_bytes, 0))) {
        free(font_bytes);
        return -1;
    }
    scale = stbtt_ScaleForPixelHeight(&info, LP_FONT_BASE_PX);
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &line_gap);
    font_ascent = (float)ascent * scale;
    font_line_height = (float)(ascent - descent + line_gap) * scale;

    atlas = SDL_CreateRGBSurfaceWithFormat(0, LP_FONT_ATLAS_W, LP_FONT_ATLAS_H,
                                           32, SDL_PIXELFORMAT_RGBA32);
    if (!atlas) {
        free(font_bytes);
        return -1;
    }
    SDL_FillRect(atlas, NULL, SDL_MapRGBA(atlas->format, 255, 255, 255, 0));

    for (int codepoint = LP_FONT_FIRST; codepoint <= LP_FONT_LAST; ++codepoint) {
        int width = 0, height = 0, xoff = 0, yoff = 0;
        int advance = 0, left_bearing = 0;
        unsigned char *bitmap = stbtt_GetCodepointBitmap(
            &info, scale, scale, codepoint, &width, &height, &xoff, &yoff);
        LpGlyph *glyph = &font_glyphs[codepoint - LP_FONT_FIRST];

        stbtt_GetCodepointHMetrics(&info, codepoint, &advance, &left_bearing);
        glyph->width = width;
        glyph->height = height;
        glyph->x_offset = xoff;
        glyph->y_offset = yoff;
        glyph->advance = (float)advance * scale;
        glyph->source = (SDL_Rect){0, 0, 0, 0};

        if (width > 0 && height > 0 && bitmap) {
            if (pen_x + width + 2 >= LP_FONT_ATLAS_W) {
                pen_x = 2;
                pen_y += row_height + 3;
                row_height = 0;
            }
            if (pen_y + height + 2 >= LP_FONT_ATLAS_H) {
                stbtt_FreeBitmap(bitmap, NULL);
                SDL_FreeSurface(atlas);
                free(font_bytes);
                return -1;
            }
            for (int row = 0; row < height; ++row) {
                Uint32 *pixels = (Uint32 *)((Uint8 *)atlas->pixels +
                                             (pen_y + row) * atlas->pitch);
                for (int col = 0; col < width; ++col) {
                    pixels[pen_x + col] = SDL_MapRGBA(
                        atlas->format, 255, 255, 255, bitmap[row * width + col]);
                }
            }
            glyph->source = (SDL_Rect){pen_x, pen_y, width, height};
            pen_x += width + 3;
            if (height > row_height) row_height = height;
        }
        if (bitmap) stbtt_FreeBitmap(bitmap, NULL);
    }

    font_atlas = SDL_CreateTextureFromSurface(renderer, atlas);
    if (!font_atlas) {
        SDL_FreeSurface(atlas);
        free(font_bytes);
        return -1;
    }
    font_atlas_surface = atlas;
    free(font_bytes);
    SDL_SetTextureBlendMode(font_atlas, SDL_BLENDMODE_BLEND);
    font_renderer = renderer;
    return 0;
}

static int build_text_texture(SDL_Renderer *renderer, const char *text,
                              int pixel_size, Uint8 red, Uint8 green, Uint8 blue,
                              LpTextTexture *entry)
{
    SDL_Surface *surface;
    int width = 0;
    int height;
    float factor = (float)pixel_size / LP_FONT_BASE_PX;
    const unsigned char *cursor = (const unsigned char *)text;

    while (*cursor) {
        uint32_t ch = lp_supported_codepoint(lp_utf8_next(&cursor));
        int advance = lp_pixel_round(
            font_glyphs[ch - LP_FONT_FIRST].advance * factor);
        if (advance > LP_TEXT_TEXTURE_MAX_WIDTH - width) {
            width = LP_TEXT_TEXTURE_MAX_WIDTH;
            break;
        }
        width += advance;
    }
    if (width < 1) width = 1;
    height = lp_pixel_round(font_line_height * factor);
    if (height < 1) height = 1;
    if (height > LP_TEXT_TEXTURE_MAX_HEIGHT)
        height = LP_TEXT_TEXTURE_MAX_HEIGHT;

    surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32,
                                              SDL_PIXELFORMAT_RGBA32);
    if (!surface) return -1;
    SDL_FillRect(surface, NULL, SDL_MapRGBA(surface->format, 255, 255, 255, 0));

    {
        int x = 0;
        cursor = (const unsigned char *)text;
        while (*cursor) {
            uint32_t ch = lp_supported_codepoint(lp_utf8_next(&cursor));
            LpGlyph *glyph;
            SDL_Rect destination;
            if (x >= width) break;
            glyph = &font_glyphs[ch - LP_FONT_FIRST];
            if (glyph->width > 0 && glyph->height > 0) {
                destination.x = x + lp_pixel_round((float)glyph->x_offset * factor);
                destination.y = lp_pixel_round((font_ascent +
                                                (float)glyph->y_offset) * factor);
                destination.w = lp_pixel_round((float)glyph->width * factor);
                destination.h = lp_pixel_round((float)glyph->height * factor);
                if (SDL_BlitScaled(font_atlas_surface, &glyph->source,
                                   surface, &destination) != 0) {
                    SDL_FreeSurface(surface);
                    return -1;
                }
            }
            x += lp_pixel_round(glyph->advance * factor);
        }
    }

    entry->texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (!entry->texture) return -1;
    SDL_SetTextureBlendMode(entry->texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(entry->texture, red, green, blue);
    snprintf(entry->text, sizeof(entry->text), "%s", text);
    entry->pixel_size = pixel_size;
    entry->red = red;
    entry->green = green;
    entry->blue = blue;
    return 0;
}

int lp_font_draw(SDL_Renderer *renderer, int x, int y, const char *text,
                 int pixel_size, Uint8 red, Uint8 green, Uint8 blue)
{
    float factor;
    size_t text_length;
    char supported_text[LP_TEXT_CACHE_TEXT_MAX];
    if (!font_atlas || !renderer || !text || pixel_size <= 0) return -1;
    lp_supported_text(text, supported_text, sizeof(supported_text));
    text = supported_text;

    text_length = strlen(text);
    if (renderer == font_renderer && text_length < LP_TEXT_CACHE_TEXT_MAX) {
        LpTextTexture *entry = NULL;
        LpTextTexture *oldest = &text_cache[0];
        SDL_Rect destination;
        int output_width = 0, output_height = 0;
        if (SDL_GetRendererOutputSize(renderer, &output_width,
                                      &output_height) != 0 ||
            output_width <= 0 || output_height <= 0)
            return -1;

        for (size_t i = 0; i < LP_TEXT_CACHE_CAPACITY; ++i) {
            if (text_cache[i].texture &&
                text_cache[i].pixel_size == pixel_size &&
                text_cache[i].red == red && text_cache[i].green == green &&
                text_cache[i].blue == blue &&
                strcmp(text_cache[i].text, text) == 0) {
                entry = &text_cache[i];
                break;
            }
            if (!text_cache[i].texture) oldest = &text_cache[i];
            else if (oldest->texture &&
                     (int32_t)(text_cache[i].last_used - oldest->last_used) < 0)
                oldest = &text_cache[i];
        }
        if (!entry) {
            entry = oldest;
            if (entry->texture) {
                SDL_DestroyTexture(entry->texture);
                memset(entry, 0, sizeof(*entry));
            }
            if (build_text_texture(renderer, text, pixel_size, red, green,
                                   blue, entry) != 0)
                return -1;
        }
        entry->last_used = ++text_cache_clock;
        destination = (SDL_Rect){x, y, 0, 0};
        if (SDL_QueryTexture(entry->texture, NULL, NULL,
                             &destination.w, &destination.h) != 0)
            return -1;
        return render_copy_clipped(renderer, entry->texture, NULL,
                                   &destination, output_width, output_height);
    }

    factor = (float)pixel_size / LP_FONT_BASE_PX;
    {
        int output_width = 0, output_height = 0;
        if (SDL_GetRendererOutputSize(renderer, &output_width,
                                      &output_height) != 0 ||
            output_width <= 0 || output_height <= 0)
            return -1;
    SDL_SetTextureColorMod(font_atlas, red, green, blue);

    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor) {
        uint32_t ch = lp_supported_codepoint(lp_utf8_next(&cursor));
        LpGlyph *glyph;
        SDL_Rect destination;
        glyph = &font_glyphs[ch - LP_FONT_FIRST];
        if (glyph->width > 0 && glyph->height > 0) {
            destination.x = x + lp_pixel_round((float)glyph->x_offset * factor);
            destination.y = y + lp_pixel_round((font_ascent +
                                                (float)glyph->y_offset) * factor);
            destination.w = lp_pixel_round((float)glyph->width * factor);
            destination.h = lp_pixel_round((float)glyph->height * factor);
            (void)render_copy_clipped(renderer, font_atlas, &glyph->source,
                                      &destination, output_width,
                                      output_height);
        }
        x += lp_pixel_round(glyph->advance * factor);
    }
    }
    return 0;
}

void lp_font_shutdown(void)
{
    for (size_t i = 0; i < LP_TEXT_CACHE_CAPACITY; ++i) {
        if (text_cache[i].texture) {
            SDL_DestroyTexture(text_cache[i].texture);
            text_cache[i].texture = NULL;
        }
    }
    if (font_atlas) {
        SDL_DestroyTexture(font_atlas);
        font_atlas = NULL;
    }
    if (font_atlas_surface) {
        SDL_FreeSurface(font_atlas_surface);
        font_atlas_surface = NULL;
    }
    font_renderer = NULL;
    text_cache_clock = 0;
    memset(font_glyphs, 0, sizeof(font_glyphs));
    font_ascent = 0.0f;
    font_line_height = 0.0f;
}
