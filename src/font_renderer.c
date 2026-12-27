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
#define LP_FONT_LAST 126
#define LP_FONT_COUNT (LP_FONT_LAST - LP_FONT_FIRST + 1)
#define LP_FONT_FILE_MAX (4u * 1024u * 1024u)
#define LP_TEXT_CACHE_CAPACITY 384
#define LP_TEXT_CACHE_TEXT_MAX 256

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
        unsigned char ch = *cursor++;
        if (ch < LP_FONT_FIRST || ch > LP_FONT_LAST) ch = '?';
        width += (int)(font_glyphs[ch - LP_FONT_FIRST].advance * factor + 0.5f);
    }
    if (width < 1) width = 1;
    height = (int)(font_line_height * factor + 0.5f);
    if (height < 1) height = 1;

    surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32,
                                              SDL_PIXELFORMAT_RGBA32);
    if (!surface) return -1;
    SDL_FillRect(surface, NULL, SDL_MapRGBA(surface->format, 255, 255, 255, 0));

    {
        int x = 0;
        cursor = (const unsigned char *)text;
        while (*cursor) {
            unsigned char ch = *cursor++;
            LpGlyph *glyph;
            SDL_Rect destination;
            if (ch < LP_FONT_FIRST || ch > LP_FONT_LAST) ch = '?';
            glyph = &font_glyphs[ch - LP_FONT_FIRST];
            if (glyph->width > 0 && glyph->height > 0) {
                destination.x = x + (int)((float)glyph->x_offset * factor);
                destination.y = (int)((font_ascent +
                                       (float)glyph->y_offset) * factor);
                destination.w = (int)((float)glyph->width * factor + 0.5f);
                destination.h = (int)((float)glyph->height * factor + 0.5f);
                if (SDL_BlitScaled(font_atlas_surface, &glyph->source,
                                   surface, &destination) != 0) {
                    SDL_FreeSurface(surface);
                    return -1;
                }
            }
            x += (int)(glyph->advance * factor + 0.5f);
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
    if (!font_atlas || !renderer || !text || pixel_size <= 0) return -1;

    text_length = strlen(text);
    if (renderer == font_renderer && text_length < LP_TEXT_CACHE_TEXT_MAX) {
        LpTextTexture *entry = NULL;
        LpTextTexture *oldest = &text_cache[0];
        SDL_Rect destination;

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
        return SDL_RenderCopy(renderer, entry->texture, NULL, &destination);
    }

    factor = (float)pixel_size / LP_FONT_BASE_PX;
    SDL_SetTextureColorMod(font_atlas, red, green, blue);

    while (*text) {
        unsigned char ch = (unsigned char)*text++;
        LpGlyph *glyph;
        SDL_Rect destination;
        if (ch < LP_FONT_FIRST || ch > LP_FONT_LAST) ch = '?';
        glyph = &font_glyphs[ch - LP_FONT_FIRST];
        if (glyph->width > 0 && glyph->height > 0) {
            destination.x = x + (int)((float)glyph->x_offset * factor);
            destination.y = y + (int)((font_ascent +
                                        (float)glyph->y_offset) * factor);
            destination.w = (int)((float)glyph->width * factor + 0.5f);
            destination.h = (int)((float)glyph->height * factor + 0.5f);
            SDL_RenderCopy(renderer, font_atlas, &glyph->source, &destination);
        }
        x += (int)(glyph->advance * factor + 0.5f);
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
