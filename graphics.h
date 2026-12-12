#ifndef GLOWHOME_GRAPHICS_H
#define GLOWHOME_GRAPHICS_H

#include <stdint.h>
#include <stdbool.h>

#define SCREEN_W      320
#define SCREEN_H      240
#define SCREEN_PIXELS (SCREEN_W * SCREEN_H)

/* Pack 8-bit R, G, B into 16-bit RGB565 */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3)))

/* Core Amethyst & Obsidian Palette */
#define COL_OBSIDIAN      RGB565(0x09, 0x05, 0x14)
#define COL_VOID_DARK     RGB565(0x12, 0x08, 0x26)
#define COL_DEEP_PURPLE   RGB565(0x2A, 0x0E, 0x4A)
#define COL_ROYAL_AMETH   RGB565(0x7B, 0x2C, 0xBF)
#define COL_GLOW_ORCHID   RGB565(0xC7, 0x7D, 0xFF)
#define COL_WHITE_LAV     RGB565(0xF3, 0xD9, 0xFA)
#define COL_PURE_WHITE    RGB565(0xFF, 0xFF, 0xFF)
#define COL_MUTED_LAV     RGB565(0x8E, 0x6C, 0xA8)

/* Overdrive (Gaming Mode) Accents */
#define COL_OVER_MAGENTA  RGB565(0xFF, 0x2A, 0x85)
#define COL_OVER_CYAN     RGB565(0x00, 0xF5, 0xD4)
#define COL_OVER_VIOLET   RGB565(0xB5, 0x17, 0x9E)

/* Q12 Fixed-Point Trigonometry (4096 = 1.0, angle 0..255 = 0..2*PI) */
#define FP_SHIFT 12
#define FP_ONE   (1 << FP_SHIFT)

int32_t gfx_sin(uint8_t angle);
int32_t gfx_cos(uint8_t angle);

/* Framebuffer Lifecycle */
bool      gfx_init(void);
void      gfx_shutdown(void);
uint16_t* gfx_get_backbuffer(void);
void      gfx_present(void);

/* Color Math */
uint16_t gfx_blend_alpha(uint16_t dst, uint16_t src, uint8_t alpha);
uint16_t gfx_blend_add(uint16_t dst, uint16_t src);
uint16_t gfx_lerp_color(uint16_t c1, uint16_t c2, uint8_t t);

/* Fast Primitives */
void gfx_clear(uint16_t color);
void gfx_clear_gradient(uint16_t top_col, uint16_t bot_col);
void gfx_put_pixel(int x, int y, uint16_t color);
void gfx_put_pixel_alpha(int x, int y, uint16_t color, uint8_t alpha);
void gfx_put_pixel_add(int x, int y, uint16_t color);

void gfx_hline(int x1, int x2, int y, uint16_t color);
void gfx_hline_alpha(int x1, int x2, int y, uint16_t color, uint8_t alpha);
void gfx_hline_add(int x1, int x2, int y, uint16_t color);
void gfx_vline(int x, int y1, int y2, uint16_t color);
void gfx_vline_alpha(int x, int y1, int y2, uint16_t color, uint8_t alpha);

void gfx_draw_line(int x0, int y0, int x1, int y1, uint16_t color);
void gfx_draw_line_add(int x0, int y0, int x1, int y1, uint16_t color);
void gfx_draw_rect(int x, int y, int w, int h, uint16_t color);
void gfx_fill_rect(int x, int y, int w, int h, uint16_t color);
void gfx_fill_rect_alpha(int x, int y, int w, int h, uint16_t color, uint8_t alpha);
void gfx_fill_triangle_alpha(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color, uint8_t alpha);
void gfx_draw_circle_add(int cx, int cy, int r, uint16_t color);

/* Crystalline UI Components */
void gfx_draw_crystal_panel(int x, int y, int w, int h, int bevel,
                            uint16_t fill_col, uint8_t fill_alpha,
                            uint16_t border_col, uint16_t glow_col, bool selected);
void gfx_draw_crystal_shard(int cx, int cy, int radius, uint8_t angle,
                            uint16_t dark_facet, uint16_t light_facet, uint16_t edge_col);

/* Built-in 8x8 Bitmap Font */
void gfx_draw_char(int x, int y, char c, uint16_t color, int scale);
void gfx_draw_text(int x, int y, const char *str, uint16_t color, int scale);
void gfx_draw_text_shadow(int x, int y, const char *str, uint16_t color, uint16_t shadow, int scale);
void gfx_draw_text_centered(int cx, int y, const char *str, uint16_t color, int scale);

#endif /* GLOWHOME_GRAPHICS_H */
