#include "image_cache.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Keep the decoder self-contained: the PS4 artwork path uses memory buffers
   only, and supports the JPEG/PNG formats returned by AniList's CDN. */
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 2048
#define STB_IMAGE_IMPLEMENTATION
#include "third_party/stb_image.h"

extern void lp_boot_log(const char *step);

/* Hard cap for transient in-memory image payloads; no disk cache exists. */
#define LP_IMAGE_MAX_BYTES (8u * 1024u * 1024u)
#define LP_IMAGE_MAX_DIMENSION 2048
#define LP_IMAGE_MAX_PIXELS (3u * 1024u * 1024u)


int lp_image_cache_init(void)
{
    /* stb_image has no global codec initialization requirement. */
    return 0;
}

/* Bilinear resampling in straight RGBA space. The output dimensions never
   exceed max_width/max_height and the source is already dimension-bounded. */
static stbi_uc *lp_image_resize_rgba(const stbi_uc *source,
                                     int source_width, int source_height,
                                     int target_width, int target_height)
{
    size_t pixel_count;
    size_t byte_count;
    stbi_uc *output;
    int y;

    if (!source || source_width <= 0 || source_height <= 0 ||
        target_width <= 0 || target_height <= 0)
        return NULL;

    if ((size_t)target_width > SIZE_MAX / (size_t)target_height)
        return NULL;
    pixel_count = (size_t)target_width * (size_t)target_height;
    if (pixel_count > SIZE_MAX / 4u)
        return NULL;
    byte_count = pixel_count * 4u;

    output = (stbi_uc *)malloc(byte_count);
    if (!output) return NULL;

    for (y = 0; y < target_height; ++y) {
        double source_y = ((double)y + 0.5) *
                          (double)source_height / (double)target_height - 0.5;
        int y0 = (int)source_y;
        int y1;
        double fy;
        int x;

        if (y0 < 0) y0 = 0;
        y1 = y0 + 1;
        if (y1 >= source_height) y1 = source_height - 1;
        fy = source_y - (double)y0;
        if (fy < 0.0) fy = 0.0;
        if (fy > 1.0) fy = 1.0;

        for (x = 0; x < target_width; ++x) {
            double source_x = ((double)x + 0.5) *
                              (double)source_width / (double)target_width - 0.5;
            int x0 = (int)source_x;
            int x1;
            double fx;
            int channel;

            if (x0 < 0) x0 = 0;
            x1 = x0 + 1;
            if (x1 >= source_width) x1 = source_width - 1;
            fx = source_x - (double)x0;
            if (fx < 0.0) fx = 0.0;
            if (fx > 1.0) fx = 1.0;

            for (channel = 0; channel < 4; ++channel) {
                size_t p00 = ((size_t)y0 * (size_t)source_width +
                              (size_t)x0) * 4u + (size_t)channel;
                size_t p10 = ((size_t)y0 * (size_t)source_width +
                              (size_t)x1) * 4u + (size_t)channel;
                size_t p01 = ((size_t)y1 * (size_t)source_width +
                              (size_t)x0) * 4u + (size_t)channel;
                size_t p11 = ((size_t)y1 * (size_t)source_width +
                              (size_t)x1) * 4u + (size_t)channel;
                double top = (double)source[p00] * (1.0 - fx) +
                             (double)source[p10] * fx;
                double bottom = (double)source[p01] * (1.0 - fx) +
                                (double)source[p11] * fx;
                double value = top * (1.0 - fy) + bottom * fy;
                if (value < 0.0) value = 0.0;
                if (value > 255.0) value = 255.0;
                output[((size_t)y * (size_t)target_width +
                        (size_t)x) * 4u + (size_t)channel] =
                    (stbi_uc)(value + 0.5);
            }
        }
    }

    return output;
}

SDL_Texture *lp_image_texture_from_memory(SDL_Renderer *renderer,
                                          const void *bytes, size_t length,
                                          int max_width, int max_height)
{
    int source_width = 0;
    int source_height = 0;
    int source_channels = 0;
    int target_width;
    int target_height;
    int pitch;
    size_t source_pixels;
    stbi_uc *decoded = NULL;
    stbi_uc *resized = NULL;
    stbi_uc *texture_pixels;
    SDL_Surface *surface = NULL;
    SDL_Texture *texture = NULL;

    if (!renderer || !bytes || length == 0 ||
        length > LP_IMAGE_MAX_BYTES || length > (size_t)INT_MAX ||
        max_width <= 0 || max_height <= 0) {
        SDL_SetError("LunaPulse: invalid or oversized image buffer");
        return NULL;
    }

    if (max_width > LP_IMAGE_MAX_DIMENSION)
        max_width = LP_IMAGE_MAX_DIMENSION;
    if (max_height > LP_IMAGE_MAX_DIMENSION)
        max_height = LP_IMAGE_MAX_DIMENSION;

    lp_boot_log("IMAGE: stb_image memory decode begin");
    decoded = stbi_load_from_memory((const stbi_uc *)bytes, (int)length,
                                    &source_width, &source_height,
                                    &source_channels, STBI_rgb_alpha);
    if (!decoded) {
        const char *reason = stbi_failure_reason();
        SDL_SetError("LunaPulse: stb_image decode failed: %s",
                     reason ? reason : "unknown decoder error");
        lp_boot_log("IMAGE: stb_image memory decode failed");
        return NULL;
    }
    lp_boot_log("IMAGE: stb_image memory decode ok");

    if (source_width <= 0 || source_height <= 0 ||
        source_width > LP_IMAGE_MAX_DIMENSION ||
        source_height > LP_IMAGE_MAX_DIMENSION ||
        (size_t)source_width > SIZE_MAX / (size_t)source_height) {
        SDL_SetError("LunaPulse: decoded image dimensions are outside limits");
        goto cleanup;
    }

    source_pixels = (size_t)source_width * (size_t)source_height;
    if (source_pixels > LP_IMAGE_MAX_PIXELS ||
        (size_t)source_width > (size_t)INT_MAX / 4u) {
        SDL_SetError("LunaPulse: decoded image pixel count is outside limits");
        goto cleanup;
    }

    /* Fit within the requested box without cropping or upscaling. */
    target_width = source_width;
    target_height = source_height;
    if (target_width > max_width || target_height > max_height) {
        double scale_x = (double)max_width / (double)source_width;
        double scale_y = (double)max_height / (double)source_height;
        double scale = scale_x < scale_y ? scale_x : scale_y;
        target_width = (int)((double)source_width * scale + 0.5);
        target_height = (int)((double)source_height * scale + 0.5);
        if (target_width < 1) target_width = 1;
        if (target_height < 1) target_height = 1;
    }

    texture_pixels = decoded;
    if (target_width != source_width || target_height != source_height) {
        lp_boot_log("IMAGE: RGBA bilinear resize begin");
        resized = lp_image_resize_rgba(decoded, source_width, source_height,
                                       target_width, target_height);
        if (!resized) {
            SDL_SetError("LunaPulse: RGBA image resize allocation failed");
            goto cleanup;
        }
        texture_pixels = resized;
        lp_boot_log("IMAGE: RGBA bilinear resize ok");
    }

    if (target_width > INT_MAX / 4) {
        SDL_SetError("LunaPulse: image row pitch overflow");
        goto cleanup;
    }
    pitch = target_width * 4;

    lp_boot_log("IMAGE: SDL_CreateRGBSurfaceWithFormatFrom begin");
    surface = SDL_CreateRGBSurfaceWithFormatFrom(
        texture_pixels, target_width, target_height, 32, pitch,
        SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        SDL_SetError("LunaPulse: RGBA surface creation failed: %s",
                     SDL_GetError());
        lp_boot_log("IMAGE: RGBA surface creation failed");
        goto cleanup;
    }
    lp_boot_log("IMAGE: RGBA surface created");

    lp_boot_log("IMAGE: SDL_CreateTextureFromSurface begin");
    texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (!texture) {
        SDL_SetError("LunaPulse: texture creation failed: %s", SDL_GetError());
        lp_boot_log("IMAGE: SDL_CreateTextureFromSurface failed");
        goto cleanup;
    }
    lp_boot_log("IMAGE: SDL_CreateTextureFromSurface ok");
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);

cleanup:
    if (surface) SDL_FreeSurface(surface);
    if (resized) free(resized);
    if (decoded) stbi_image_free(decoded);
    return texture;
}

void lp_image_cache_shutdown(void)
{
    /* No decoder shutdown is needed for stb_image. */
}
