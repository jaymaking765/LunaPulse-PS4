#ifndef LUNAPULSE_FONT_RENDERER_H
#define LUNAPULSE_FONT_RENDERER_H

#include <SDL.h>

int lp_font_init(SDL_Renderer *renderer);
int lp_font_draw(SDL_Renderer *renderer, int x, int y, const char *text,
                 int pixel_size, Uint8 red, Uint8 green, Uint8 blue);
void lp_font_shutdown(void);

#endif
