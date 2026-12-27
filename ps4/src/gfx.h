/* A small software canvas: anti-aliased rounded shapes, gradients, text. */
#pragma once
#include <stdint.h>

#define W 1920
#define H 1080
typedef uint32_t px; /* 0xAARRGGBB, straight alpha; the canvas itself is opaque */

typedef struct { float x, y, w, h; } rect;
#define R(x, y, w, h) ((rect){ x, y, w, h })
enum { F_REGULAR, F_SEMIBOLD, F_COUNT };

void gfx_target(px *canvas);
int gfx_font(int face, const uint8_t *ttf);
px gfx_mix(px a, px b, float t);

void gfx_mica(void);                                            /* whole-canvas backdrop */
void gfx_round(rect r, float rad, px a, px b);                  /* fill, left-to-right gradient */
void gfx_round_clip(rect r, float rad, rect clip, px a, px b);  /* same, cut to a rounded clip */
void gfx_stroke(rect r, float rad, float w, px top, px bottom);
void gfx_shadow(rect r, float rad, float blur, float alpha);
void gfx_arc(float cx, float cy, float rad, float w, float start, float sweep, px a, px b);
void gfx_line(float x0, float y0, float x1, float y1, float w, px a, px b);
void gfx_triangle(const float xy[6], px c);
void gfx_image(rect r, float rad, const uint8_t *rgba, int iw, int ih);

enum { LEFT, CENTER, RIGHT };
float gfx_text_width(int face, float size, const char *s);
/* y is the baseline. Text wider than max_w ends in an ellipsis (0 = no limit). */
void gfx_text(int face, float size, float x, float y, int align, px c, float max_w, const char *s);
int gfx_text_wrap(int face, float size, float x, float y, float w, float line, px c, const char *s);
