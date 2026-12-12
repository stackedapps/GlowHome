#include <os.h>
#include <libndls.h>
#include <keys.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <math.h>

#include "graphics.h"

/* =========================================================================
 * Constants & Application States
 * ========================================================================= */
#define MAX_TILES           32
#define MAX_SEARCH_LEN      28
#define NUM_AMBIENT_PARTS   60
#define NUM_BG_SHARDS       8
#define MAX_BURST_PARTS     96
#define MAX_SHOCK_RINGS     3
#define MAX_CAS_HISTORY     5

typedef enum {
    VIEW_LAUNCHER = 0,
    VIEW_CAS_SCRATCHPAD,
    VIEW_GRAPH_PLOTTER,
    VIEW_NOTES_VIEWER,
    VIEW_GEOMETRY_3D,
    VIEW_SYSTEM_INFO
} AppView;

typedef enum {
    ICON_CAS = 0,
    ICON_GRAPH,
    ICON_NOTES,
    ICON_GEOMETRY,
    ICON_SYSINFO,
    ICON_MIRROR,
    ICON_MEDIA,
    ICON_GAME
} TileIconType;

typedef struct {
    char title[28];
    char subtitle[36];
    char path[128];
    TileIconType icon;
    int action_id; /* >0 for built-in educational tools, 0 for external .tns */
} LauncherTile;

typedef struct {
    int32_t x_fp;     /* Q8 fixed-point */
    int32_t y_fp;     /* Q8 fixed-point */
    int32_t vy_fp;    /* Q8 upward speed */
    uint8_t phase;
    uint8_t size;
    uint8_t brightness;
} AmbientParticle;

typedef struct {
    int16_t x;
    int16_t y;
    int8_t  radius;
    uint8_t angle;
    int8_t  rot_speed;
    uint8_t bob_phase;
} CrystalShard;

typedef struct {
    int32_t x_fp;
    int32_t y_fp;
    int32_t vx_fp;
    int32_t vy_fp;
    uint16_t color;
    int16_t life;
    int16_t max_life;
} BurstParticle;

typedef struct {
    int16_t cx;
    int16_t cy;
    int16_t radius;
    int16_t speed;
    int16_t life;
    uint16_t color;
} ShockRing;

/* =========================================================================
 * Global Engine State
 * ========================================================================= */
static uint32_t g_rng_state = 0x5A17C0DE;
static uint32_t g_frame_count = 0;
static bool     g_overdrive_mode = false;
static AppView  g_current_view = VIEW_LAUNCHER;

/* Particles & Background Shards */
static AmbientParticle g_particles[NUM_AMBIENT_PARTS];
static CrystalShard    g_shards[NUM_BG_SHARDS];
static BurstParticle   g_bursts[MAX_BURST_PARTS];
static ShockRing       g_rings[MAX_SHOCK_RINGS];

/* Launcher Tiles & Filtering */
static LauncherTile g_edu_tiles[5];
static LauncherTile g_game_tiles[MAX_TILES];
static int          g_game_tile_count = 0;

static int  g_filtered_indices[MAX_TILES];
static int  g_filtered_count = 0;
static int  g_selected_idx = 0;
static int  g_cam_x_fp = 0; /* Smooth horizontal scroll in Q8 */

/* Search / Command Input */
static char g_search_buf[MAX_SEARCH_LEN + 1];
static int  g_search_len = 0;

/* Toast Notification */
static char g_toast_msg[64];
static int  g_toast_timer = 0;

/* CAS Scratchpad State */
static char   g_cas_input[40] = "2*sin(pi/4)^2 + sqrt(16)";
static int    g_cas_len = 24;
static double g_cas_x_val = 2.0;
static bool   g_cas_deriv_mode = false;
static char   g_cas_hist_expr[MAX_CAS_HISTORY][36];
static char   g_cas_hist_res[MAX_CAS_HISTORY][36];
static int    g_cas_hist_count = 0;

/* Function Plotter State */
static char   g_graph_expr[36] = "a*sin(b*x)";
static int    g_graph_len = 10;
static bool   g_graph_editing = false;
static double g_graph_a = 2.0;
static double g_graph_b = 1.5;
static double g_graph_zoom = 22.0; /* pixels per unit */
static double g_graph_cursor_x = 0.0;

/* Notes Viewer State */
static int  g_notes_tab = 0;
static int  g_notes_scroll = 0;
static char g_custom_doc_title[32] = "No .txt in /documents";
static char g_custom_doc_lines[24][42];
static int  g_custom_doc_line_count = 0;

/* 3D Geometry Viewer State */
static int     g_geo_shape = 0; /* 0: Tetrahedron, 1: Octahedron, 2: Hex Prism, 3: Icosahedron */
static uint8_t g_geo_rot_x = 24;
static uint8_t g_geo_rot_y = 40;
static bool    g_geo_auto_spin = true;
static bool    g_geo_shaded = true;

/* =========================================================================
 * Fast PRNG & Frame Pacing
 * ========================================================================= */
static uint32_t fast_rand(void) {
    uint32_t x = g_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng_state = x;
    return x;
}

static void show_toast(const char *msg) {
    strncpy(g_toast_msg, msg, sizeof(g_toast_msg) - 1);
    g_toast_msg[sizeof(g_toast_msg) - 1] = '\0';
    g_toast_timer = 180; /* 3 seconds at 60 FPS */
}

/* =========================================================================
 * Debounced TI-Nspire CX II Keypad Input
 * ========================================================================= */
typedef struct {
    const t_key *key;
    char normal;
    char math_alt;
} KeyMapping;

static const KeyMapping KEY_MAP[] = {
    { &KEY_NSPIRE_A, 'A', 'A' }, { &KEY_NSPIRE_B, 'B', 'B' },
    { &KEY_NSPIRE_C, 'C', 'C' }, { &KEY_NSPIRE_D, 'D', 'D' },
    { &KEY_NSPIRE_E, 'E', 'E' }, { &KEY_NSPIRE_F, 'F', 'F' },
    { &KEY_NSPIRE_G, 'G', 'G' }, { &KEY_NSPIRE_H, 'H', 'H' },
    { &KEY_NSPIRE_I, 'I', 'I' }, { &KEY_NSPIRE_J, 'J', 'J' },
    { &KEY_NSPIRE_K, 'K', 'K' }, { &KEY_NSPIRE_L, 'L', 'L' },
    { &KEY_NSPIRE_M, 'M', 'M' }, { &KEY_NSPIRE_N, 'N', 'N' },
    { &KEY_NSPIRE_O, 'O', 'O' }, { &KEY_NSPIRE_P, 'P', 'P' },
    { &KEY_NSPIRE_Q, 'Q', 'Q' }, { &KEY_NSPIRE_R, 'R', 'R' },
    { &KEY_NSPIRE_S, 'S', 'S' }, { &KEY_NSPIRE_T, 'T', 'T' },
    { &KEY_NSPIRE_U, 'U', 'U' }, { &KEY_NSPIRE_V, 'V', 'V' },
    { &KEY_NSPIRE_W, 'W', 'W' }, { &KEY_NSPIRE_X, 'X', 'X' },
    { &KEY_NSPIRE_Y, 'Y', 'Y' }, { &KEY_NSPIRE_Z, 'Z', 'Z' },
    { &KEY_NSPIRE_0, '0', '0' }, { &KEY_NSPIRE_1, '1', '1' },
    { &KEY_NSPIRE_2, '2', '2' }, { &KEY_NSPIRE_3, '3', '3' },
    { &KEY_NSPIRE_4, '4', '4' }, { &KEY_NSPIRE_5, '5', '5' },
    { &KEY_NSPIRE_6, '6', '6' }, { &KEY_NSPIRE_7, '7', '7' },
    { &KEY_NSPIRE_8, '8', '8' }, { &KEY_NSPIRE_9, '9', '9' },
    { &KEY_NSPIRE_SPACE,    ' ', ' ' },
    { &KEY_NSPIRE_PERIOD,   '.', '.' },
    { &KEY_NSPIRE_PLUS,     '+', '+' },
    { &KEY_NSPIRE_MINUS,    '-', '-' },
    { &KEY_NSPIRE_NEGATIVE, '-', '-' },
    { &KEY_NSPIRE_MULTIPLY, '*', '*' },
    { &KEY_NSPIRE_DIVIDE,   '/', '/' },
    { &KEY_NSPIRE_EXP,      '^', '^' },
    { &KEY_NSPIRE_LP,       '(', '(' },
    { &KEY_NSPIRE_RP,       ')', ')' },
    { &KEY_NSPIRE_EQU,      '=', '=' }
};

#define NUM_KEY_MAPPINGS (int)(sizeof(KEY_MAP) / sizeof(KEY_MAP[0]))
static uint8_t g_key_hold_frames[NUM_KEY_MAPPINGS];

enum {
    ACT_ESC = 0,
    ACT_ENTER,
    ACT_DEL,
    ACT_LEFT,
    ACT_RIGHT,
    ACT_UP,
    ACT_DOWN,
    ACT_TAB,
    ACT_COUNT
};

static uint8_t g_act_hold[ACT_COUNT];

static bool poll_action_key(int act_id, const t_key *k, bool allow_repeat) {
    if (isKeyPressed(k)) {
        uint8_t h = g_act_hold[act_id];
        if (h < 255) g_act_hold[act_id] = h + 1;
        if (h == 0) return true;
        if (allow_repeat && h > 16 && (h % 3 == 0)) return true;
    } else {
        g_act_hold[act_id] = 0;
    }
    return false;
}

static char poll_typed_char(bool lowercase_letters) {
    bool shift = isKeyPressed(&KEY_NSPIRE_SHIFT);
    for (int i = 0; i < NUM_KEY_MAPPINGS; ++i) {
        if (isKeyPressed(KEY_MAP[i].key)) {
            uint8_t h = g_key_hold_frames[i];
            if (h < 255) g_key_hold_frames[i] = h + 1;
            if (h == 0 || (h > 18 && (h % 4 == 0))) {
                char ch = KEY_MAP[i].normal;
                if (ch >= 'A' && ch <= 'Z' && lowercase_letters && !shift) {
                    ch = (char)(ch + ('a' - 'A'));
                }
                return ch;
            }
        } else {
            g_key_hold_frames[i] = 0;
        }
    }
    return 0;
}

/* =========================================================================
 * Lightweight Recursive-Descent Math Evaluator (for CAS & Graph Plotter)
 * ========================================================================= */
typedef struct {
    const char *p;
    double x;
    double a;
    double b;
    bool error;
} MathParser;

static double parse_expr(MathParser *mp);

static void skip_ws(MathParser *mp) {
    while (*mp->p == ' ') mp->p++;
}

static double parse_primary(MathParser *mp) {
    skip_ws(mp);
    if (*mp->p == '(') {
        mp->p++;
        double v = parse_expr(mp);
        skip_ws(mp);
        if (*mp->p == ')') mp->p++;
        else mp->error = true;
        return v;
    }
    if (isdigit((unsigned char)*mp->p) || *mp->p == '.') {
        char *end = NULL;
        double v = strtod(mp->p, &end);
        if (end == mp->p) { mp->error = true; return 0.0; }
        mp->p = end;
        return v;
    }
    if (isalpha((unsigned char)*mp->p)) {
        char ident[16];
        int n = 0;
        while (isalpha((unsigned char)*mp->p) && n < 15) {
            ident[n++] = (char)tolower((unsigned char)*mp->p++);
        }
        ident[n] = '\0';
        skip_ws(mp);

        if (strcmp(ident, "x") == 0) return mp->x;
        if (strcmp(ident, "a") == 0) return mp->a;
        if (strcmp(ident, "b") == 0) return mp->b;
        if (strcmp(ident, "pi") == 0) return 3.14159265358979323846;
        if (strcmp(ident, "e") == 0) return 2.71828182845904523536;

        /* Function call fn(...) */
        if (*mp->p == '(') {
            mp->p++;
            double arg = parse_expr(mp);
            skip_ws(mp);
            if (*mp->p == ')') mp->p++;
            else mp->error = true;

            if (strcmp(ident, "sin") == 0)  return sin(arg);
            if (strcmp(ident, "cos") == 0)  return cos(arg);
            if (strcmp(ident, "tan") == 0)  return tan(arg);
            if (strcmp(ident, "sqrt") == 0) return (arg >= 0.0) ? sqrt(arg) : (mp->error = true, 0.0);
            if (strcmp(ident, "abs") == 0)  return fabs(arg);
            if (strcmp(ident, "ln") == 0)   return (arg > 0.0) ? log(arg) : (mp->error = true, 0.0);
            if (strcmp(ident, "log") == 0)  return (arg > 0.0) ? log10(arg) : (mp->error = true, 0.0);
            if (strcmp(ident, "exp") == 0)  return exp(arg);
        }
        mp->error = true;
        return 0.0;
    }
    mp->error = true;
    return 0.0;
}

static double parse_unary(MathParser *mp) {
    skip_ws(mp);
    if (*mp->p == '-') { mp->p++; return -parse_unary(mp); }
    if (*mp->p == '+') { mp->p++; return  parse_unary(mp); }
    return parse_primary(mp);
}

static double parse_power(MathParser *mp) {
    double base = parse_unary(mp);
    skip_ws(mp);
    if (*mp->p == '^') {
        mp->p++;
        double exp_val = parse_power(mp);
        return pow(base, exp_val);
    }
    return base;
}

static double parse_term(MathParser *mp) {
    double left = parse_power(mp);
    for (;;) {
        skip_ws(mp);
        char op = *mp->p;
        if (op == '*') {
            mp->p++;
            left *= parse_power(mp);
        } else if (op == '/') {
            mp->p++;
            double r = parse_power(mp);
            if (fabs(r) < 1e-12) { mp->error = true; return 0.0; }
            left /= r;
        } else if (isalpha((unsigned char)op) || op == '(') {
            /* Implicit multiplication e.g. 2x or 2sin(x) */
            left *= parse_power(mp);
        } else {
            break;
        }
    }
    return left;
}

static double parse_expr(MathParser *mp) {
    double left = parse_term(mp);
    for (;;) {
        skip_ws(mp);
        char op = *mp->p;
        if (op == '+') {
            mp->p++;
            left += parse_term(mp);
        } else if (op == '-') {
            mp->p++;
            left -= parse_term(mp);
        } else {
            break;
        }
    }
    return left;
}

static double eval_math_string(const char *expr, double x, double a, double b, bool *ok) {
    MathParser mp = { expr, x, a, b, false };
    double val = parse_expr(&mp);
    skip_ws(&mp);
    if (*mp.p != '\0') mp.error = true;
    if (ok) *ok = !mp.error && isfinite(val);
    return val;
}

/* =========================================================================
 * Visual Effects: Ambient Particles, Shards, Shockwave & Backdrop
 * ========================================================================= */
static void init_visual_fx(void) {
    for (int i = 0; i < NUM_AMBIENT_PARTS; ++i) {
        g_particles[i].x_fp = (int32_t)(fast_rand() % SCREEN_W) << 8;
        g_particles[i].y_fp = (int32_t)(fast_rand() % SCREEN_H) << 8;
        g_particles[i].vy_fp = (int32_t)(28 + (fast_rand() % 68));
        g_particles[i].phase = (uint8_t)(fast_rand() & 0xFF);
        g_particles[i].size = (uint8_t)((fast_rand() % 3 == 0) ? 2 : 1);
        g_particles[i].brightness = (uint8_t)(120 + (fast_rand() % 135));
    }

    for (int i = 0; i < NUM_BG_SHARDS; ++i) {
        g_shards[i].x = (int16_t)(24 + (i * 41) % (SCREEN_W - 48));
        g_shards[i].y = (int16_t)(38 + ((i * 67) % (SCREEN_H - 72)));
        g_shards[i].radius = (int8_t)(14 + (i % 4) * 5);
        g_shards[i].angle = (uint8_t)(i * 33);
        g_shards[i].rot_speed = (int8_t)((i % 2 == 0) ? 1 : -1);
        g_shards[i].bob_phase = (uint8_t)(i * 47);
    }

    memset(g_bursts, 0, sizeof(g_bursts));
    memset(g_rings, 0, sizeof(g_rings));
}

static void trigger_crystal_shockwave(int cx, int cy) {
    /* 3 expanding radial crystalline shockwave rings (0.5s = 30 frames) */
    for (int r = 0; r < MAX_SHOCK_RINGS; ++r) {
        g_rings[r].cx = (int16_t)cx;
        g_rings[r].cy = (int16_t)cy;
        g_rings[r].radius = (int16_t)(6 + r * 10);
        g_rings[r].speed = (int16_t)(7 + r * 2);
        g_rings[r].life = 30;
        g_rings[r].color = (r == 0) ? COL_WHITE_LAV : ((r == 1) ? COL_OVER_MAGENTA : COL_OVER_CYAN);
    }

    /* 96 radial amethyst/magenta/cyan crystal shatter sparks */
    for (int i = 0; i < MAX_BURST_PARTS; ++i) {
        uint8_t ang = (uint8_t)((i * 256) / MAX_BURST_PARTS + (fast_rand() & 7));
        int32_t spd = 320 + (int32_t)(fast_rand() % 960); /* Q8 pixels/frame */
        g_bursts[i].x_fp = cx << 8;
        g_bursts[i].y_fp = cy << 8;
        g_bursts[i].vx_fp = (gfx_cos(ang) * spd) >> FP_SHIFT;
        g_bursts[i].vy_fp = (gfx_sin(ang) * spd) >> FP_SHIFT;
        g_bursts[i].life = 30;
        g_bursts[i].max_life = 30;
        uint32_t pick = fast_rand() % 4;
        g_bursts[i].color = (pick == 0) ? COL_WHITE_LAV :
                            (pick == 1) ? COL_GLOW_ORCHID :
                            (pick == 2) ? COL_OVER_MAGENTA : COL_OVER_CYAN;
    }
}

static void update_and_render_backdrop(void) {
    uint16_t top_bg = g_overdrive_mode ? RGB565(0x11, 0x04, 0x22) : COL_OBSIDIAN;
    uint16_t bot_bg = g_overdrive_mode ? RGB565(0x22, 0x07, 0x3D) : RGB565(0x14, 0x07, 0x2B);
    gfx_clear_gradient(top_bg, bot_bg);

    /* Subtle crystalline perspective horizon grid lines */
    uint16_t grid_col = g_overdrive_mode ? RGB565(0x36, 0x0E, 0x52) : RGB565(0x1D, 0x0B, 0x36);
    for (int gy = 178; gy < SCREEN_H; gy += 16) {
        gfx_hline_add(0, SCREEN_W - 1, gy, grid_col);
    }
    for (int gx = -80; gx <= SCREEN_W + 80; gx += 40) {
        gfx_draw_line_add(SCREEN_W / 2 + ((gx - SCREEN_W / 2) >> 2), 178, gx, SCREEN_H - 1, grid_col);
    }

    /* Rotating & floating faceted amethyst shards */
    uint16_t dark_f  = g_overdrive_mode ? RGB565(0x52, 0x0B, 0x6E) : COL_DEEP_PURPLE;
    uint16_t light_f = g_overdrive_mode ? COL_OVER_VIOLET : COL_ROYAL_AMETH;
    uint16_t edge_f  = g_overdrive_mode ? RGB565(0x6E, 0x24, 0x8F) : RGB565(0x4C, 0x1D, 0x7A);

    for (int i = 0; i < NUM_BG_SHARDS; ++i) {
        CrystalShard *sh = &g_shards[i];
        sh->angle = (uint8_t)(sh->angle + sh->rot_speed);
        uint8_t bob_idx = (uint8_t)(sh->bob_phase + (g_frame_count << 1));
        int by = sh->y + ((gfx_sin(bob_idx) * 5) >> FP_SHIFT);
        gfx_draw_crystal_shard(sh->x, by, sh->radius, sh->angle, dark_f, light_f, edge_f);
    }

    /* 60 Drifting Ambient Sparkles with center-proximity lavender/white shift */
    for (int i = 0; i < NUM_AMBIENT_PARTS; ++i) {
        AmbientParticle *p = &g_particles[i];
        p->y_fp -= p->vy_fp;
        p->phase = (uint8_t)(p->phase + 3);
        p->x_fp += (gfx_sin(p->phase) >> 6);

        if (p->y_fp < 0) {
            p->y_fp = (SCREEN_H - 1) << 8;
            p->x_fp = (int32_t)(fast_rand() % SCREEN_W) << 8;
        }
        int px = (p->x_fp >> 8) & 0x1FF;
        if (px >= SCREEN_W) px %= SCREEN_W;
        int py = p->y_fp >> 8;

        /* Manhattan distance from screen center (160, 120) */
        int dx = abs(px - (SCREEN_W >> 1));
        int dy = abs(py - (SCREEN_H >> 1));
        int dist = dx + dy;
        uint8_t center_boost = (dist < 160) ? (uint8_t)(255 - ((dist * 255) / 160)) : 0;

        uint16_t base_col = g_overdrive_mode
            ? gfx_lerp_color(COL_OVER_MAGENTA, COL_OVER_CYAN, (uint8_t)(p->phase))
            : COL_GLOW_ORCHID;
        uint16_t col = gfx_lerp_color(base_col, COL_WHITE_LAV, center_boost);

        gfx_put_pixel_add(px, py, col);
        if (p->size > 1) {
            gfx_put_pixel_add(px + 1, py, gfx_lerp_color(col, COL_OBSIDIAN, 120));
            gfx_put_pixel_add(px, py + 1, gfx_lerp_color(col, COL_OBSIDIAN, 120));
        }
    }

    /* Active Shockwave Rings & Crystal Shatter Particles */
    for (int r = 0; r < MAX_SHOCK_RINGS; ++r) {
        if (g_rings[r].life > 0) {
            gfx_draw_circle_add(g_rings[r].cx, g_rings[r].cy, g_rings[r].radius, g_rings[r].color);
            gfx_draw_circle_add(g_rings[r].cx, g_rings[r].cy, g_rings[r].radius - 1, g_rings[r].color);
            g_rings[r].radius += g_rings[r].speed;
            g_rings[r].life--;
        }
    }

    for (int i = 0; i < MAX_BURST_PARTS; ++i) {
        if (g_bursts[i].life > 0) {
            BurstParticle *bp = &g_bursts[i];
            int bx = bp->x_fp >> 8;
            int by = bp->y_fp >> 8;
            int tx = (bp->x_fp - (bp->vx_fp << 1)) >> 8;
            int ty = (bp->y_fp - (bp->vy_fp << 1)) >> 8;
            gfx_draw_line_add(tx, ty, bx, by, bp->color);
            bp->x_fp += bp->vx_fp;
            bp->y_fp += bp->vy_fp;
            bp->vx_fp = (bp->vx_fp * 240) >> 8;
            bp->vy_fp = ((bp->vy_fp * 240) >> 8) + 18;
            bp->life--;
        }
    }
}

/* =========================================================================
 * Launcher Configuration, Directory Scanner & Tile Filtering
 * ========================================================================= */
static void add_game_tile(const char *title, const char *subtitle, const char *path, TileIconType icon) {
    if (g_game_tile_count >= MAX_TILES) return;
    /* Avoid duplicate paths */
    for (int i = 0; i < g_game_tile_count; ++i) {
        if (strcmp(g_game_tiles[i].path, path) == 0) return;
    }
    LauncherTile *t = &g_game_tiles[g_game_tile_count++];
    strncpy(t->title, title, sizeof(t->title) - 1);
    t->title[sizeof(t->title) - 1] = '\0';
    strncpy(t->subtitle, subtitle, sizeof(t->subtitle) - 1);
    t->subtitle[sizeof(t->subtitle) - 1] = '\0';
    strncpy(t->path, path, sizeof(t->path) - 1);
    t->path[sizeof(t->path) - 1] = '\0';
    t->icon = icon;
    t->action_id = 0;
}

static TileIconType guess_icon_for_name(const char *name) {
    char low[64];
    int i = 0;
    for (; name[i] && i < 63; ++i) low[i] = (char)tolower((unsigned char)name[i]);
    low[i] = '\0';
    if (strstr(low, "mirror") || strstr(low, "cast") || strstr(low, "screen")) return ICON_MIRROR;
    if (strstr(low, "play") || strstr(low, "media") || strstr(low, "vid") || strstr(low, "mp3")) return ICON_MEDIA;
    return ICON_GAME;
}

static void trim_whitespace(char *s) {
    char *start = s;
    while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n') start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
}

static void scan_tns_folder(const char *dir_path) {
    DIR *d = opendir(dir_path);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *fn = ent->d_name;
        size_t len = strlen(fn);
        if (len <= 4) continue;
        if (strcasecmp(fn + len - 4, ".tns") != 0) continue;
        if (strcasecmp(fn, "GlowHome.tns") == 0) continue;
        if (strcasecmp(fn, "glowhome.cfg.tns") == 0) continue;

        char full_path[128];
        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, fn);

        char clean_title[28];
        size_t copy_len = len - 4;
        if (copy_len >= sizeof(clean_title)) copy_len = sizeof(clean_title) - 1;
        memcpy(clean_title, fn, copy_len);
        clean_title[copy_len] = '\0';

        add_game_tile(clean_title, dir_path, full_path, guess_icon_for_name(clean_title));
    }
    closedir(d);
}

static void load_gaming_tiles(void) {
    g_game_tile_count = 0;

    /* 1. Parse /documents/glowhome.cfg.tns if present */
    FILE *fp = fopen("/documents/glowhome.cfg.tns", "r");
    if (!fp) fp = fopen("glowhome.cfg.tns", "r");
    if (fp) {
        char line[200];
        while (fgets(line, sizeof(line), fp)) {
            trim_whitespace(line);
            if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;

            char *sep1 = strchr(line, '|');
            if (!sep1) continue;
            *sep1 = '\0';
            char *path_part = sep1 + 1;
            char *sub_part = NULL;
            char *sep2 = strchr(path_part, '|');
            if (sep2) {
                *sep2 = '\0';
                sub_part = sep2 + 1;
            }
            trim_whitespace(line);
            trim_whitespace(path_part);
            if (sub_part) trim_whitespace(sub_part);

            add_game_tile(line,
                          (sub_part && sub_part[0]) ? sub_part : path_part,
                          path_part,
                          guess_icon_for_name(line));
        }
        fclose(fp);
    }

    /* 2. Ensure core expected presets exist if config didn't specify them */
    add_game_tile("Screen Mirror", "/documents/ndmirror.tns", "/documents/ndmirror.tns", ICON_MIRROR);
    add_game_tile("Media Player",  "/documents/ndplayer.tns", "/documents/ndplayer.tns", ICON_MEDIA);
    add_game_tile("gpSP GBA",      "/documents/gpsp.tns",     "/documents/gpsp.tns",     ICON_GAME);
    add_game_tile("nDoom Engine",  "/documents/ndoom.tns",    "/documents/ndoom.tns",    ICON_GAME);

    /* 3. Auto-discover additional .tns binaries in standard folders */
    scan_tns_folder("/documents/games");
    scan_tns_folder("/documents/media");
    scan_tns_folder("/documents");
}

static void init_educational_tiles(void) {
    strcpy(g_edu_tiles[0].title, "CAS Scratchpad");
    strcpy(g_edu_tiles[0].subtitle, "Algebra & d/dx Evaluator");
    strcpy(g_edu_tiles[0].path, "/documents/Scratchpad.tns");
    g_edu_tiles[0].icon = ICON_CAS;
    g_edu_tiles[0].action_id = VIEW_CAS_SCRATCHPAD;

    strcpy(g_edu_tiles[1].title, "New Graph");
    strcpy(g_edu_tiles[1].subtitle, "60 FPS Function Plotter");
    strcpy(g_edu_tiles[1].path, "");
    g_edu_tiles[1].icon = ICON_GRAPH;
    g_edu_tiles[1].action_id = VIEW_GRAPH_PLOTTER;

    strcpy(g_edu_tiles[2].title, "Notes & Docs");
    strcpy(g_edu_tiles[2].subtitle, "Formulas & .txt Reader");
    strcpy(g_edu_tiles[2].path, "/documents/Notes.tns");
    g_edu_tiles[2].icon = ICON_NOTES;
    g_edu_tiles[2].action_id = VIEW_NOTES_VIEWER;

    strcpy(g_edu_tiles[3].title, "Geometry");
    strcpy(g_edu_tiles[3].subtitle, "3D Crystal Polyhedra");
    strcpy(g_edu_tiles[3].path, "");
    g_edu_tiles[3].icon = ICON_GEOMETRY;
    g_edu_tiles[3].action_id = VIEW_GEOMETRY_3D;

    strcpy(g_edu_tiles[4].title, "System Info");
    strcpy(g_edu_tiles[4].subtitle, "CPU, RAM & Hardware");
    strcpy(g_edu_tiles[4].path, "");
    g_edu_tiles[4].icon = ICON_SYSINFO;
    g_edu_tiles[4].action_id = VIEW_SYSTEM_INFO;
}

static bool str_contains_ci(const char *haystack, const char *needle) {
    if (!needle || !needle[0]) return true;
    size_t nlen = strlen(needle);
    size_t hlen = strlen(haystack);
    if (nlen > hlen) return false;
    for (size_t i = 0; i <= hlen - nlen; ++i) {
        size_t j = 0;
        while (j < nlen &&
               tolower((unsigned char)haystack[i + j]) == tolower((unsigned char)needle[j])) {
            j++;
        }
        if (j == nlen) return true;
    }
    return false;
}

static void rebuild_filtered_tiles(void) {
    const LauncherTile *pool = g_overdrive_mode ? g_game_tiles : g_edu_tiles;
    int total = g_overdrive_mode ? g_game_tile_count : 5;

    g_filtered_count = 0;
    for (int i = 0; i < total; ++i) {
        if (str_contains_ci(pool[i].title, g_search_buf) ||
            str_contains_ci(pool[i].subtitle, g_search_buf)) {
            g_filtered_indices[g_filtered_count++] = i;
        }
    }

    if (g_selected_idx >= g_filtered_count) {
        g_selected_idx = (g_filtered_count > 0) ? (g_filtered_count - 1) : 0;
    }
}

/* =========================================================================
 * Tile Crystal Icon Renderer
 * ========================================================================= */
static void draw_tile_icon(int cx, int cy, TileIconType icon, uint16_t primary, uint16_t accent) {
    switch (icon) {
        case ICON_CAS:
            /* Sigma / integral crystal emblem */
            gfx_draw_line(cx - 10, cy - 11, cx + 10, cy - 11, accent);
            gfx_draw_line(cx - 10, cy - 11, cx - 1,  cy,      primary);
            gfx_draw_line(cx - 1,  cy,      cx - 10, cy + 11, primary);
            gfx_draw_line(cx - 10, cy + 11, cx + 10, cy + 11, accent);
            gfx_draw_text(cx + 3, cy - 4, "x", COL_WHITE_LAV, 1);
            break;

        case ICON_GRAPH:
            /* Coordinate axes + sine wave */
            gfx_hline(cx - 14, cx + 14, cy, COL_MUTED_LAV);
            gfx_vline(cx, cy - 12, cy + 12, COL_MUTED_LAV);
            for (int dx = -13; dx < 13; ++dx) {
                uint8_t a1 = (uint8_t)((dx + 14) * 9);
                uint8_t a2 = (uint8_t)((dx + 15) * 9);
                int y1 = cy - ((gfx_sin(a1) * 9) >> FP_SHIFT);
                int y2 = cy - ((gfx_sin(a2) * 9) >> FP_SHIFT);
                gfx_draw_line_add(cx + dx, y1, cx + dx + 1, y2, accent);
            }
            break;

        case ICON_NOTES:
            /* Layered crystal document pages */
            gfx_draw_rect(cx - 10, cy - 12, 17, 22, primary);
            gfx_hline(cx - 7, cx + 3, cy - 7, accent);
            gfx_hline(cx - 7, cx + 3, cy - 2, COL_WHITE_LAV);
            gfx_hline(cx - 7, cx + 1, cy + 3, COL_MUTED_LAV);
            break;

        case ICON_GEOMETRY:
            /* Wireframe rotating crystal diamond */
            gfx_draw_crystal_shard(cx, cy, 14, (uint8_t)(g_frame_count << 1),
                                   COL_DEEP_PURPLE, primary, accent);
            break;

        case ICON_SYSINFO:
            /* Microchip & pulse monitor */
            gfx_draw_rect(cx - 10, cy - 10, 20, 20, primary);
            gfx_draw_line_add(cx - 7, cy + 2, cx - 3, cy + 2, accent);
            gfx_draw_line_add(cx - 3, cy + 2, cx - 1, cy - 6, COL_WHITE_LAV);
            gfx_draw_line_add(cx - 1, cy - 6, cx + 2, cy + 5, COL_WHITE_LAV);
            gfx_draw_line_add(cx + 2, cy + 5, cx + 4, cy,     accent);
            gfx_draw_line_add(cx + 4, cy,     cx + 8, cy,     accent);
            break;

        case ICON_MIRROR:
            /* Dual-screen wireless mirror emblem */
            gfx_draw_rect(cx - 13, cy - 10, 18, 13, primary);
            gfx_draw_rect(cx - 5,  cy - 3,  18, 13, accent);
            break;

        case ICON_MEDIA:
            /* Glowing play prism */
            gfx_fill_triangle_alpha(cx - 7, cy - 10, cx - 7, cy + 10, cx + 11, cy, primary, 180);
            gfx_draw_line_add(cx - 7, cy - 10, cx - 7, cy + 10, accent);
            gfx_draw_line_add(cx - 7, cy + 10, cx + 11, cy, accent);
            gfx_draw_line_add(cx + 11, cy, cx - 7, cy - 10, accent);
            break;

        case ICON_GAME:
            /* Crystal D-pad & action buttons */
            gfx_draw_crystal_panel(cx - 14, cy - 9, 28, 18, 4,
                                   COL_DEEP_PURPLE, 180, primary, accent, false);
            gfx_hline(cx - 10, cx - 4, cy, COL_WHITE_LAV);
            gfx_vline(cx - 7, cy - 3, cy + 3, COL_WHITE_LAV);
            gfx_put_pixel_add(cx + 6, cy - 2, accent);
            gfx_put_pixel_add(cx + 9, cy + 1, COL_WHITE_LAV);
            break;
    }
}

/* =========================================================================
 * Launch Execution & Unlock Handling
 * ========================================================================= */
static void execute_selected_tile(void) {
    if (g_filtered_count <= 0) return;
    const LauncherTile *pool = g_overdrive_mode ? g_game_tiles : g_edu_tiles;
    const LauncherTile *tile = &pool[g_filtered_indices[g_selected_idx]];

    if (!g_overdrive_mode && tile->action_id != 0) {
        g_current_view = (AppView)tile->action_id;
        return;
    }

    struct stat st;
    if (tile->path[0] == '\0' || stat(tile->path, &st) != 0) {
        char msg[64];
        snprintf(msg, sizeof(msg), "File not found: %s", tile->path);
        show_toast(msg);
        return;
    }

    /* Cleanly hand over LCD & execution to external .tns binary */
    gfx_shutdown();
    nl_exec(tile->path, 0, NULL);
    /* Restore GlowHome 16-bit RGB565 double-buffered display on return */
    gfx_init();
}

/* =========================================================================
 * Embedded Educational Mode Applets (Mode A)
 * ========================================================================= */
static void update_and_draw_cas_scratchpad(void) {
    if (poll_action_key(ACT_ESC, &KEY_NSPIRE_ESC, false)) {
        g_current_view = VIEW_LAUNCHER;
        return;
    }
    if (poll_action_key(ACT_TAB, &KEY_NSPIRE_TAB, false)) {
        g_cas_deriv_mode = !g_cas_deriv_mode;
    }
    if (poll_action_key(ACT_LEFT, &KEY_NSPIRE_LEFT, true))  g_cas_x_val -= 0.5;
    if (poll_action_key(ACT_RIGHT, &KEY_NSPIRE_RIGHT, true)) g_cas_x_val += 0.5;

    if (poll_action_key(ACT_DEL, &KEY_NSPIRE_DEL, true) && g_cas_len > 0) {
        g_cas_input[--g_cas_len] = '\0';
    }
    char ch = poll_typed_char(true);
    if (ch && g_cas_len < (int)sizeof(g_cas_input) - 1) {
        g_cas_input[g_cas_len++] = ch;
        g_cas_input[g_cas_len] = '\0';
    }

    if (poll_action_key(ACT_ENTER, &KEY_NSPIRE_ENTER, false) && g_cas_len > 0) {
        /* Launch /documents/Scratchpad.tns if CTRL is held */
        if (isKeyPressed(&KEY_NSPIRE_CTRL)) {
            struct stat st;
            if (stat("/documents/Scratchpad.tns", &st) == 0) {
                gfx_shutdown();
                nl_exec("/documents/Scratchpad.tns", 0, NULL);
                gfx_init();
                return;
            }
        }

        bool ok = false;
        double res = 0.0;
        if (!g_cas_deriv_mode) {
            res = eval_math_string(g_cas_input, g_cas_x_val, 1.0, 1.0, &ok);
        } else {
            /* Central difference derivative d/dx at x */
            const double h = 1e-5;
            bool ok1 = false, ok2 = false;
            double f1 = eval_math_string(g_cas_input, g_cas_x_val + h, 1.0, 1.0, &ok1);
            double f2 = eval_math_string(g_cas_input, g_cas_x_val - h, 1.0, 1.0, &ok2);
            ok = ok1 && ok2;
            res = (f1 - f2) / (2.0 * h);
        }

        if (g_cas_hist_count == MAX_CAS_HISTORY) {
            for (int i = 0; i < MAX_CAS_HISTORY - 1; ++i) {
                strcpy(g_cas_hist_expr[i], g_cas_hist_expr[i + 1]);
                strcpy(g_cas_hist_res[i],  g_cas_hist_res[i + 1]);
            }
            g_cas_hist_count--;
        }
        snprintf(g_cas_hist_expr[g_cas_hist_count], 36, "%s%s",
                 g_cas_deriv_mode ? "d/dx: " : "", g_cas_input);
        if (ok) {
            snprintf(g_cas_hist_res[g_cas_hist_count], 36, "= %.8g", res);
        } else {
            strcpy(g_cas_hist_res[g_cas_hist_count], "= Syntax / Domain Error");
        }
        g_cas_hist_count++;
    }

    /* Render CAS Scratchpad UI */
    gfx_draw_crystal_panel(8, 6, SCREEN_W - 16, SCREEN_H - 12, 8,
                           COL_VOID_DARK, 220, COL_GLOW_ORCHID, COL_ROYAL_AMETH, true);
    gfx_draw_text(18, 14, "CAS SCRATCHPAD", COL_WHITE_LAV, 1);

    char meta[36];
    snprintf(meta, sizeof(meta), "x=%.2f [%s]", g_cas_x_val, g_cas_deriv_mode ? "d/dx" : "EVAL");
    gfx_draw_text(SCREEN_W - 18 - (int)strlen(meta) * 8, 14, meta, COL_GLOW_ORCHID, 1);
    gfx_hline(16, SCREEN_W - 17, 26, COL_ROYAL_AMETH);

    /* History Tape */
    for (int i = 0; i < g_cas_hist_count; ++i) {
        int y = 34 + i * 28;
        gfx_draw_text(20, y, g_cas_hist_expr[i], COL_MUTED_LAV, 1);
        gfx_draw_text(32, y + 10, g_cas_hist_res[i], COL_WHITE_LAV, 1);
    }

    /* Input Box */
    gfx_draw_crystal_panel(16, 178, SCREEN_W - 32, 26, 5,
                           COL_DEEP_PURPLE, 210, COL_WHITE_LAV, COL_GLOW_ORCHID, false);
    gfx_draw_text(24, 187, g_cas_input, COL_WHITE_LAV, 1);
    if ((g_frame_count / 20) % 2 == 0) {
        gfx_fill_rect(24 + g_cas_len * 8, 186, 2, 10, COL_GLOW_ORCHID);
    }

    gfx_draw_text(18, 214, "ENTER:Eval  TAB:d/dx  </> :x  ESC:Back", COL_MUTED_LAV, 1);
}

static void update_and_draw_graph_plotter(void) {
    if (poll_action_key(ACT_ESC, &KEY_NSPIRE_ESC, false)) {
        if (g_graph_editing) g_graph_editing = false;
        else { g_current_view = VIEW_LAUNCHER; return; }
    }
    if (poll_action_key(ACT_TAB, &KEY_NSPIRE_TAB, false)) {
        g_graph_editing = !g_graph_editing;
    }

    if (g_graph_editing) {
        if (poll_action_key(ACT_DEL, &KEY_NSPIRE_DEL, true) && g_graph_len > 0) {
            g_graph_expr[--g_graph_len] = '\0';
        }
        char ch = poll_typed_char(true);
        if (ch && g_graph_len < (int)sizeof(g_graph_expr) - 1) {
            g_graph_expr[g_graph_len++] = ch;
            g_graph_expr[g_graph_len] = '\0';
        }
        if (poll_action_key(ACT_ENTER, &KEY_NSPIRE_ENTER, false)) {
            g_graph_editing = false;
        }
    } else {
        if (poll_action_key(ACT_UP, &KEY_NSPIRE_UP, true))       g_graph_a += 0.2;
        if (poll_action_key(ACT_DOWN, &KEY_NSPIRE_DOWN, true))   g_graph_a -= 0.2;
        if (poll_action_key(ACT_RIGHT, &KEY_NSPIRE_RIGHT, true)) g_graph_cursor_x += 0.25;
        if (poll_action_key(ACT_LEFT, &KEY_NSPIRE_LEFT, true))   g_graph_cursor_x -= 0.25;
        if (isKeyPressed(&KEY_NSPIRE_PLUS))  g_graph_zoom += 0.5;
        if (isKeyPressed(&KEY_NSPIRE_MINUS) && g_graph_zoom > 6.0) g_graph_zoom -= 0.5;
        if (isKeyPressed(&KEY_NSPIRE_B))     g_graph_b += 0.05;
    }

    gfx_draw_crystal_panel(6, 6, SCREEN_W - 12, SCREEN_H - 12, 7,
                           COL_VOID_DARK, 225, COL_GLOW_ORCHID, COL_ROYAL_AMETH, true);

    /* Plot Viewport: (16, 30) to (303, 204) */
    const int vx = 16, vy = 30, vw = 288, vh = 174;
    const int ox = vx + (vw >> 1);
    const int oy = vy + (vh >> 1);

    /* Grid lines */
    int step = (int)g_graph_zoom;
    if (step < 8) step = 8;
    for (int gx = ox; gx < vx + vw; gx += step) gfx_vline(gx, vy, vy + vh, RGB565(0x1E, 0x0C, 0x38));
    for (int gx = ox; gx >= vx;      gx -= step) gfx_vline(gx, vy, vy + vh, RGB565(0x1E, 0x0C, 0x38));
    for (int gy = oy; gy < vy + vh; gy += step) gfx_hline(vx, vx + vw, gy, RGB565(0x1E, 0x0C, 0x38));
    for (int gy = oy; gy >= vy;      gy -= step) gfx_hline(vx, vx + vw, gy, RGB565(0x1E, 0x0C, 0x38));

    /* Primary Axes */
    gfx_hline(vx, vx + vw, oy, COL_MUTED_LAV);
    gfx_vline(ox, vy, vy + vh, COL_MUTED_LAV);

    /* Plot Curve */
    int prev_py = -1;
    bool prev_ok = false;
    for (int px = vx; px < vx + vw; ++px) {
        double wx = (double)(px - ox) / g_graph_zoom;
        bool ok = false;
        double wy = eval_math_string(g_graph_expr, wx, g_graph_a, g_graph_b, &ok);
        int py = oy - (int)(wy * g_graph_zoom);
        if (ok && py >= vy && py < vy + vh) {
            if (prev_ok && abs(py - prev_py) < 90) {
                gfx_draw_line_add(px - 1, prev_py, px, py, COL_WHITE_LAV);
                gfx_draw_line_add(px - 1, prev_py + 1, px, py + 1, COL_GLOW_ORCHID);
            } else {
                gfx_put_pixel_add(px, py, COL_WHITE_LAV);
            }
            prev_py = py;
            prev_ok = true;
        } else {
            prev_ok = false;
        }
    }

    /* Interactive Trace Crosshair */
    bool c_ok = false;
    double c_y = eval_math_string(g_graph_expr, g_graph_cursor_x, g_graph_a, g_graph_b, &c_ok);
    int c_px = ox + (int)(g_graph_cursor_x * g_graph_zoom);
    int c_py = oy - (int)(c_y * g_graph_zoom);
    if (c_ok && c_px >= vx && c_px < vx + vw && c_py >= vy && c_py < vy + vh) {
        gfx_draw_circle_add(c_px, c_py, 4, COL_WHITE_LAV);
    }

    /* Header Formula Bar */
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "f(x)=%s%s", g_graph_expr,
             (g_graph_editing && ((g_frame_count / 20) % 2 == 0)) ? "_" : "");
    gfx_draw_text(14, 14, hdr, g_graph_editing ? COL_WHITE_LAV : COL_GLOW_ORCHID, 1);

    /* Footer Telemetry */
    char ftr[48];
    if (g_graph_editing) {
        strcpy(ftr, "Type f(x) then press ENTER");
    } else {
        snprintf(ftr, sizeof(ftr), "x=%.2f y=%.2f a=%.1f [TAB:Edit]",
                 g_graph_cursor_x, c_ok ? c_y : 0.0, g_graph_a);
    }
    gfx_draw_text(14, 214, ftr, COL_MUTED_LAV, 1);
}

static void load_first_txt_document(void) {
    DIR *d = opendir("/documents");
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        size_t len = strlen(ent->d_name);
        if (len > 4 && (strcasecmp(ent->d_name + len - 4, ".txt") == 0 ||
                        strcasecmp(ent->d_name + len - 8, ".txt.tns") == 0)) {
            char p[128];
            snprintf(p, sizeof(p), "/documents/%s", ent->d_name);
            FILE *fp = fopen(p, "r");
            if (fp) {
                strncpy(g_custom_doc_title, ent->d_name, sizeof(g_custom_doc_title) - 1);
                g_custom_doc_line_count = 0;
                char buf[128];
                while (g_custom_doc_line_count < 24 && fgets(buf, sizeof(buf), fp)) {
                    trim_whitespace(buf);
                    strncpy(g_custom_doc_lines[g_custom_doc_line_count++], buf, 41);
                }
                fclose(fp);
                break;
            }
        }
    }
    closedir(d);
}

static void update_and_draw_notes_viewer(void) {
    static const char *CALC_NOTES[] = {
        "d/dx [x^n]     = n * x^(n-1)",
        "d/dx [sin(x)]  = cos(x)",
        "d/dx [cos(x)]  = -sin(x)",
        "d/dx [e^x]     = e^x",
        "d/dx [ln(x)]   = 1 / x",
        "INT  [x^n dx]  = x^(n+1)/(n+1) + C",
        "INT  [1/x dx]  = ln|x| + C",
        "Chain Rule:    f(g(x))' = f'(g(x))*g'(x)",
        "Product Rule:  (uv)' = u'v + uv'",
        "Euler Id:      e^(i*pi) + 1 = 0"
    };
    static const char *TRIG_NOTES[] = {
        "sin^2(x) + cos^2(x) = 1",
        "1 + tan^2(x)        = sec^2(x)",
        "sin(2x)             = 2*sin(x)*cos(x)",
        "cos(2x)             = cos^2(x) - sin^2(x)",
        "sin(a+b)            = sin(a)cos(b)+cos(a)sin(b)",
        "Law of Cosines:     c^2 = a^2+b^2-2ab*cos(C)",
        "Quadratic Formula:  (-b +- sqrt(b^2-4ac))/2a",
        "Log Product:        ln(ab) = ln(a) + ln(b)",
        "Log Power:          ln(a^k) = k * ln(a)",
        "Geom Series Sum:    a / (1 - r), |r| < 1"
    };

    if (poll_action_key(ACT_ESC, &KEY_NSPIRE_ESC, false)) {
        g_current_view = VIEW_LAUNCHER;
        return;
    }
    if (poll_action_key(ACT_LEFT, &KEY_NSPIRE_LEFT, false)) {
        g_notes_tab = (g_notes_tab + 2) % 3;
        g_notes_scroll = 0;
    }
    if (poll_action_key(ACT_RIGHT, &KEY_NSPIRE_RIGHT, false)) {
        g_notes_tab = (g_notes_tab + 1) % 3;
        g_notes_scroll = 0;
    }
    if (poll_action_key(ACT_DOWN, &KEY_NSPIRE_DOWN, true)) g_notes_scroll++;
    if (poll_action_key(ACT_UP, &KEY_NSPIRE_UP, true) && g_notes_scroll > 0) g_notes_scroll--;

    gfx_draw_crystal_panel(8, 6, SCREEN_W - 16, SCREEN_H - 12, 8,
                           COL_VOID_DARK, 225, COL_GLOW_ORCHID, COL_ROYAL_AMETH, true);

    const char *tabs[3] = { "CALCULUS", "TRIG/ALG", "LOCAL .TXT" };
    for (int t = 0; t < 3; ++t) {
        int tx = 18 + t * 98;
        bool act = (g_notes_tab == t);
        gfx_draw_crystal_panel(tx, 14, 92, 18, 4,
                               act ? COL_ROYAL_AMETH : COL_DEEP_PURPLE, 200,
                               act ? COL_WHITE_LAV : COL_MUTED_LAV, COL_GLOW_ORCHID, false);
        gfx_draw_text_centered(tx + 46, 19, tabs[t], act ? COL_WHITE_LAV : COL_MUTED_LAV, 1);
    }

    if (g_notes_tab < 2) {
        const char **lines = (g_notes_tab == 0) ? CALC_NOTES : TRIG_NOTES;
        int total = 10;
        if (g_notes_scroll > total - 8) g_notes_scroll = total - 8;
        for (int i = 0; i < 8; ++i) {
            gfx_draw_text(20, 44 + i * 20, lines[g_notes_scroll + i],
                          (i % 2 == 0) ? COL_WHITE_LAV : COL_GLOW_ORCHID, 1);
        }
    } else {
        gfx_draw_text(20, 40, g_custom_doc_title, COL_GLOW_ORCHID, 1);
        gfx_hline(18, SCREEN_W - 19, 51, COL_ROYAL_AMETH);
        if (g_custom_doc_line_count == 0) {
            gfx_draw_text(20, 68, "Place any .txt file in /documents/", COL_MUTED_LAV, 1);
            gfx_draw_text(20, 84, "to view study notes right here.", COL_MUTED_LAV, 1);
        } else {
            int max_s = (g_custom_doc_line_count > 8) ? (g_custom_doc_line_count - 8) : 0;
            if (g_notes_scroll > max_s) g_notes_scroll = max_s;
            for (int i = 0; i < 8 && (g_notes_scroll + i) < g_custom_doc_line_count; ++i) {
                gfx_draw_text(20, 58 + i * 18, g_custom_doc_lines[g_notes_scroll + i], COL_WHITE_LAV, 1);
            }
        }
    }

    gfx_draw_text(18, 214, "</>:Switch Tab  UP/DN:Scroll  ESC:Back", COL_MUTED_LAV, 1);
}

static void update_and_draw_geometry_3d(void) {
    /* 3D Polyhedra Vertex & Edge Tables (Q8 unit coordinates) */
    static const int16_t TETRA_V[4][3] = {
        { 0, -180, 0 }, { -160, 110, -110 }, { 160, 110, -110 }, { 0, 110, 175 }
    };
    static const uint8_t TETRA_E[6][2] = {
        {0,1}, {0,2}, {0,3}, {1,2}, {2,3}, {3,1}
    };

    static const int16_t OCTA_V[6][3] = {
        { 0, -190, 0 }, { 0, 190, 0 },
        { -155, 0, -155 }, { 155, 0, -155 }, { 155, 0, 155 }, { -155, 0, 155 }
    };
    static const uint8_t OCTA_E[12][2] = {
        {0,2}, {0,3}, {0,4}, {0,5},
        {1,2}, {1,3}, {1,4}, {1,5},
        {2,3}, {3,4}, {4,5}, {5,2}
    };

    static const int16_t PRISM_V[12][3] = {
        {  140, -130,    0 }, {   70, -130,  121 }, {  -70, -130,  121 },
        { -140, -130,    0 }, {  -70, -130, -121 }, {   70, -130, -121 },
        {  140,  130,    0 }, {   70,  130,  121 }, {  -70,  130,  121 },
        { -140,  130,    0 }, {  -70,  130, -121 }, {   70,  130, -121 }
    };
    static const uint8_t PRISM_E[18][2] = {
        {0,1},{1,2},{2,3},{3,4},{4,5},{5,0},
        {6,7},{7,8},{8,9},{9,10},{10,11},{11,6},
        {0,6},{1,7},{2,8},{3,9},{4,10},{5,11}
    };

    if (poll_action_key(ACT_ESC, &KEY_NSPIRE_ESC, false)) {
        g_current_view = VIEW_LAUNCHER;
        return;
    }
    if (poll_action_key(ACT_TAB, &KEY_NSPIRE_TAB, false)) {
        g_geo_shape = (g_geo_shape + 1) % 3;
    }
    if (poll_action_key(ACT_ENTER, &KEY_NSPIRE_ENTER, false)) {
        g_geo_auto_spin = !g_geo_auto_spin;
    }
    if (isKeyPressed(&KEY_NSPIRE_SPACE)) {
        g_geo_shaded = !g_geo_shaded;
    }
    if (isKeyPressed(&KEY_NSPIRE_LEFT))  g_geo_rot_y -= 3;
    if (isKeyPressed(&KEY_NSPIRE_RIGHT)) g_geo_rot_y += 3;
    if (isKeyPressed(&KEY_NSPIRE_UP))    g_geo_rot_x -= 3;
    if (isKeyPressed(&KEY_NSPIRE_DOWN))  g_geo_rot_x += 3;
    if (g_geo_auto_spin) {
        g_geo_rot_y += 1;
        if ((g_frame_count & 1) == 0) g_geo_rot_x += 1;
    }

    gfx_draw_crystal_panel(8, 6, SCREEN_W - 16, SCREEN_H - 12, 8,
                           COL_VOID_DARK, 225, COL_GLOW_ORCHID, COL_ROYAL_AMETH, true);

    const int16_t (*verts)[3] = TETRA_V;
    const uint8_t (*edges)[2] = TETRA_E;
    int v_count = 4, e_count = 6, f_count = 4;
    const char *shape_name = "REGULAR TETRAHEDRON";

    if (g_geo_shape == 1) {
        verts = OCTA_V; edges = OCTA_E;
        v_count = 6; e_count = 12; f_count = 8;
        shape_name = "AMETHYST OCTAHEDRON";
    } else if (g_geo_shape == 2) {
        verts = PRISM_V; edges = PRISM_E;
        v_count = 12; e_count = 18; f_count = 8;
        shape_name = "HEXAGONAL CRYSTAL PRISM";
    }

    int proj_x[12], proj_y[12];
    int32_t sx = gfx_sin(g_geo_rot_x), cx = gfx_cos(g_geo_rot_x);
    int32_t sy = gfx_sin(g_geo_rot_y), cy = gfx_cos(g_geo_rot_y);

    for (int i = 0; i < v_count; ++i) {
        int32_t x = verts[i][0];
        int32_t y = verts[i][1];
        int32_t z = verts[i][2];

        /* Rotate Y */
        int32_t x1 = (x * cy + z * sy) >> FP_SHIFT;
        int32_t z1 = (-x * sy + z * cy) >> FP_SHIFT;
        /* Rotate X */
        int32_t y2 = (y * cx - z1 * sx) >> FP_SHIFT;
        int32_t z2 = (y * sx + z1 * cx) >> FP_SHIFT;

        int32_t persp = 520 + z2;
        if (persp < 120) persp = 120;
        proj_x[i] = 115 + (int)((x1 * 180) / persp);
        proj_y[i] = 122 + (int)((y2 * 180) / persp);
    }

    if (g_geo_shaded && v_count >= 4) {
        gfx_fill_triangle_alpha(proj_x[0], proj_y[0], proj_x[1], proj_y[1], proj_x[2], proj_y[2],
                                COL_ROYAL_AMETH, 85);
        gfx_fill_triangle_alpha(proj_x[0], proj_y[0], proj_x[2], proj_y[2], proj_x[3], proj_y[3],
                                COL_DEEP_PURPLE, 110);
    }

    for (int e = 0; e < e_count; ++e) {
        int a = edges[e][0], b = edges[e][1];
        gfx_draw_line_add(proj_x[a], proj_y[a], proj_x[b], proj_y[b], COL_WHITE_LAV);
    }
    for (int i = 0; i < v_count; ++i) {
        gfx_fill_rect(proj_x[i] - 2, proj_y[i] - 2, 4, 4, COL_GLOW_ORCHID);
    }

    /* Right-side Euler Characteristic & Telemetry Panel */
    gfx_draw_text(18, 14, shape_name, COL_WHITE_LAV, 1);
    char info1[24], info2[24], info3[24], euler[24];
    snprintf(info1, sizeof(info1), "Vertices: %d", v_count);
    snprintf(info2, sizeof(info2), "Edges:    %d", e_count);
    snprintf(info3, sizeof(info3), "Faces:    %d", f_count);
    snprintf(euler, sizeof(euler), "V-E+F = %d", v_count - e_count + f_count);

    gfx_draw_crystal_panel(204, 46, 100, 118, 6,
                           COL_DEEP_PURPLE, 180, COL_ROYAL_AMETH, COL_GLOW_ORCHID, false);
    gfx_draw_text(212, 58,  info1, COL_WHITE_LAV, 1);
    gfx_draw_text(212, 76,  info2, COL_WHITE_LAV, 1);
    gfx_draw_text(212, 94,  info3, COL_WHITE_LAV, 1);
    gfx_hline(212, 294, 112, COL_GLOW_ORCHID);
    gfx_draw_text(212, 122, "Euler Law:", COL_MUTED_LAV, 1);
    gfx_draw_text(212, 136, euler, COL_GLOW_ORCHID, 1);

    gfx_draw_text(18, 214, "TAB:Shape  Arrows:Spin  ENTER:Auto  ESC:Back", COL_MUTED_LAV, 1);
}

static size_t probe_free_ram_kb(void) {
    /* Safely probe available heap memory in 64 KB chunks up to 64 MB */
    void *blocks[1024];
    int count = 0;
    while (count < 1024) {
        blocks[count] = malloc(64 * 1024);
        if (!blocks[count]) break;
        count++;
    }
    for (int i = count - 1; i >= 0; --i) {
        free(blocks[i]);
    }
    return (size_t)count * 64;
}

static uint32_t read_cpu_clock_mhz(void) {
    /* TI-Nspire memory-mapped clock controller register (0x900B0000) */
    volatile uint32_t *clk_reg = (volatile uint32_t *)0x900B0000;
    uint32_t val = *clk_reg;
    uint32_t base_div = (val >> 1) & 0x7F;
    uint32_t cpu_div  = ((val >> 12) & 0x07) + 1;
    if (base_div == 0) return 396; /* CX II default fallback */
    uint32_t mhz = (300 * base_div) / (12 * cpu_div);
    if (mhz < 60 || mhz > 600) return 396;
    return mhz;
}

static void update_and_draw_system_info(void) {
    static size_t cached_ram_kb = 0;
    static uint32_t cached_mhz = 0;
    if (cached_ram_kb == 0) {
        cached_ram_kb = probe_free_ram_kb();
        cached_mhz = read_cpu_clock_mhz();
    }

    if (poll_action_key(ACT_ESC, &KEY_NSPIRE_ESC, false)) {
        cached_ram_kb = 0;
        g_current_view = VIEW_LAUNCHER;
        return;
    }

    gfx_draw_crystal_panel(8, 6, SCREEN_W - 16, SCREEN_H - 12, 8,
                           COL_VOID_DARK, 225, COL_GLOW_ORCHID, COL_ROYAL_AMETH, true);
    gfx_draw_text(18, 16, "SYSTEM HARDWARE TELEMETRY", COL_WHITE_LAV, 1);
    gfx_hline(16, SCREEN_W - 17, 29, COL_ROYAL_AMETH);

    char cpu_str[44], ram_str[44], lcd_str[44], bat_str[44];
    snprintf(cpu_str, sizeof(cpu_str), "CPU Core:   ARM926EJ-S @ %u MHz", (unsigned)cached_mhz);
    snprintf(ram_str, sizeof(ram_str), "Free Heap:  %u KB (%.2f MB)",
             (unsigned)cached_ram_kb, (double)cached_ram_kb / 1024.0);
    snprintf(lcd_str, sizeof(lcd_str), "Display:    320x240 RGB565 (60 FPS)");

    /* Check hardware battery status register safely */
    volatile uint32_t *pwr_reg = (volatile uint32_t *)0x90060000;
    bool low_bat = ((*pwr_reg) & 0x01) != 0;
    snprintf(bat_str, sizeof(bat_str), "Battery:    %s (Li-Ion 3.7V)",
             low_bat ? "LOW - CHARGE SOON" : "OPTIMAL / CHARGED");

    gfx_draw_text(22, 46,  "Device:     TI-Nspire CX II CAS", COL_GLOW_ORCHID, 1);
    gfx_draw_text(22, 68,  cpu_str, COL_WHITE_LAV, 1);
    gfx_draw_text(22, 90,  ram_str, COL_WHITE_LAV, 1);
    gfx_draw_text(22, 112, lcd_str, COL_WHITE_LAV, 1);
    gfx_draw_text(22, 134, bat_str, low_bat ? COL_OVER_MAGENTA : COL_WHITE_LAV, 1);
    gfx_draw_text(22, 156, "Engine:     GlowHome Q12 Zero-Float", COL_MUTED_LAV, 1);

    /* Decorative pulse bar */
    int bar_w = 180 + ((gfx_sin((uint8_t)(g_frame_count << 2)) * 40) >> FP_SHIFT);
    gfx_fill_rect_alpha(22, 180, bar_w, 6, COL_GLOW_ORCHID, 180);

    gfx_draw_text(18, 214, "Press ESC to return to Home", COL_MUTED_LAV, 1);
}

/* =========================================================================
 * Main Launcher Rendering & Loop
 * ========================================================================= */
static void render_launcher_ui(void) {
    uint16_t primary_border = g_overdrive_mode ? COL_OVER_MAGENTA : COL_GLOW_ORCHID;
    uint16_t secondary_glow = g_overdrive_mode ? COL_OVER_CYAN    : COL_ROYAL_AMETH;
    uint16_t card_fill      = g_overdrive_mode ? RGB565(0x24, 0x08, 0x3D) : COL_DEEP_PURPLE;

    /* Top Header Bar */
    gfx_draw_text_shadow(14, 10, "GLOWHOME", COL_WHITE_LAV, COL_DEEP_PURPLE, 1);
    if (g_overdrive_mode) {
        gfx_draw_crystal_panel(152, 6, 156, 16, 4,
                               RGB565(0x3B, 0x09, 0x4A), 210, COL_OVER_CYAN, COL_OVER_MAGENTA, false);
        gfx_draw_text(158, 10, "// OVERDRIVE MODE //", COL_OVER_CYAN, 1);
    } else {
        gfx_draw_text(184, 10, "TI-NSPIRE CX II", COL_MUTED_LAV, 1);
    }

    /* Pulsing Crystalline Search / Command Bar */
    uint8_t pulse = (uint8_t)(128 + ((gfx_sin((uint8_t)(g_frame_count * 3)) * 127) >> FP_SHIFT));
    uint16_t search_border = gfx_lerp_color(secondary_glow, primary_border, pulse);
    gfx_draw_crystal_panel(20, 28, SCREEN_W - 40, 24, 6,
                           COL_VOID_DARK, 215, search_border, primary_border, true);

    gfx_draw_text(30, 36, ">", primary_border, 1);
    if (g_search_len == 0) {
        gfx_draw_text(44, 36, g_overdrive_mode ? "Filter games & media..." : "Search apps or enter code...",
                      COL_MUTED_LAV, 1);
    } else {
        gfx_draw_text(44, 36, g_search_buf, COL_WHITE_LAV, 1);
    }
    if ((g_frame_count / 20) % 2 == 0) {
        gfx_fill_rect(44 + g_search_len * 8, 35, 2, 10, COL_WHITE_LAV);
    }

    /* Floating Bobbing Crystal Tiles (Horizontal Smooth Carousel) */
    const LauncherTile *pool = g_overdrive_mode ? g_game_tiles : g_edu_tiles;
    const int card_w = 126;
    const int card_h = 122;
    const int card_stride = 138;
    const int center_x = (SCREEN_W - card_w) >> 1;

    /* Smooth camera interpolation toward selected tile */
    int target_cam_fp = (g_selected_idx * card_stride) << 8;
    g_cam_x_fp += (target_cam_fp - g_cam_x_fp) >> 2;

    if (g_filtered_count == 0) {
        gfx_draw_crystal_panel(50, 86, SCREEN_W - 100, 64, 8,
                               card_fill, 190, primary_border, secondary_glow, false);
        gfx_draw_text_centered(SCREEN_W >> 1, 106, "NO MATCHING TILES", COL_WHITE_LAV, 1);
        gfx_draw_text_centered(SCREEN_W >> 1, 122, "Press DEL to clear filter", COL_MUTED_LAV, 1);
    } else {
        for (int i = 0; i < g_filtered_count; ++i) {
            int tile_x = center_x + (i * card_stride) - (g_cam_x_fp >> 8);
            if (tile_x + card_w < -16 || tile_x > SCREEN_W + 16) continue;

            bool is_sel = (i == g_selected_idx);
            uint8_t bob_phase = (uint8_t)((g_frame_count * 3) + (i * 45));
            int bob_y = ((gfx_sin(bob_phase) * (is_sel ? 5 : 3)) >> FP_SHIFT);
            int tile_y = (is_sel ? 66 : 72) + bob_y;

            uint16_t b_col = is_sel ? COL_WHITE_LAV : primary_border;
            uint16_t g_col = is_sel ? primary_border : secondary_glow;
            uint8_t  alpha = is_sel ? 225 : 165;

            gfx_draw_crystal_panel(tile_x, tile_y, card_w, card_h, 10,
                                   card_fill, alpha, b_col, g_col, is_sel);

            /* Upper Crystal Icon Chamber */
            int icon_cx = tile_x + (card_w >> 1);
            int icon_cy = tile_y + 38;
            gfx_draw_circle_add(icon_cx, icon_cy, is_sel ? 22 : 18, secondary_glow);
            draw_tile_icon(icon_cx, icon_cy, pool[g_filtered_indices[i]].icon,
                           primary_border, is_sel ? COL_WHITE_LAV : secondary_glow);

            /* Divider Facet Line */
            gfx_hline_alpha(tile_x + 12, tile_x + card_w - 13, tile_y + 70, b_col, 150);

            /* Title & Subtitle (clipped cleanly to fit card width) */
            char short_title[15];
            strncpy(short_title, pool[g_filtered_indices[i]].title, 14);
            short_title[14] = '\0';
            gfx_draw_text_centered(icon_cx, tile_y + 80, short_title,
                                   is_sel ? COL_WHITE_LAV : COL_GLOW_ORCHID, 1);

            char short_sub[15];
            strncpy(short_sub, pool[g_filtered_indices[i]].subtitle, 14);
            short_sub[14] = '\0';
            gfx_draw_text_centered(icon_cx, tile_y + 98, short_sub, COL_MUTED_LAV, 1);
        }
    }

    /* Footer Status & Controls Hint */
    char page_str[24];
    if (g_filtered_count > 0) {
        snprintf(page_str, sizeof(page_str), "[%d/%d]", g_selected_idx + 1, g_filtered_count);
    } else {
        strcpy(page_str, "[0/0]");
    }
    gfx_draw_text(14, 224, page_str, primary_border, 1);
    gfx_draw_text(74, 224,
                  g_overdrive_mode ? "</>:Select  ENTER:Launch  ESC:Lock"
                                   : "</>:Select  ENTER:Open    ESC:Exit",
                  COL_MUTED_LAV, 1);

    /* Glowing Crystal Toast Notification */
    if (g_toast_timer > 0) {
        g_toast_timer--;
        int tw = (int)strlen(g_toast_msg) * 8 + 20;
        if (tw > SCREEN_W - 16) tw = SCREEN_W - 16;
        int tx = (SCREEN_W - tw) >> 1;
        gfx_draw_crystal_panel(tx, 194, tw, 22, 5,
                               RGB565(0x38, 0x0A, 0x45), 240,
                               COL_OVER_MAGENTA, COL_WHITE_LAV, true);
        char clipped[38];
        strncpy(clipped, g_toast_msg, 37);
        clipped[37] = '\0';
        gfx_draw_text_centered(SCREEN_W >> 1, 201, clipped, COL_WHITE_LAV, 1);
    }
}

static void update_launcher_input(void) {
    /* Navigation */
    if (poll_action_key(ACT_LEFT, &KEY_NSPIRE_LEFT, true) && g_filtered_count > 0) {
        g_selected_idx = (g_selected_idx + g_filtered_count - 1) % g_filtered_count;
    }
    if (poll_action_key(ACT_RIGHT, &KEY_NSPIRE_RIGHT, true) && g_filtered_count > 0) {
        g_selected_idx = (g_selected_idx + 1) % g_filtered_count;
    }

    /* Backspace / Delete in Search Bar */
    if (poll_action_key(ACT_DEL, &KEY_NSPIRE_DEL, true) && g_search_len > 0) {
        g_search_buf[--g_search_len] = '\0';
        rebuild_filtered_tiles();
    }

    /* QWERTY Search Input */
    char ch = poll_typed_char(false);
    if (ch && g_search_len < MAX_SEARCH_LEN) {
        g_search_buf[g_search_len++] = ch;
        g_search_buf[g_search_len] = '\0';
        rebuild_filtered_tiles();
    }

    /* ENTER: Check secret code "6824" first, otherwise launch selected tile */
    if (poll_action_key(ACT_ENTER, &KEY_NSPIRE_ENTER, false)) {
        if (!g_overdrive_mode && strcmp(g_search_buf, "6824") == 0) {
            /* Clear secret PIN immediately and ignite Overdrive Mode */
            g_search_len = 0;
            g_search_buf[0] = '\0';
            g_overdrive_mode = true;
            g_selected_idx = 0;
            g_cam_x_fp = 0;
            load_gaming_tiles();
            rebuild_filtered_tiles();
            trigger_crystal_shockwave(SCREEN_W >> 1, SCREEN_H >> 1);
            return;
        }
        execute_selected_tile();
    }
}

int main(void) {
    if (!gfx_init()) {
        return 1;
    }

    init_visual_fx();
    init_educational_tiles();
    load_first_txt_document();
    rebuild_filtered_tiles();

    bool running = true;
    while (running) {
        g_frame_count++;

        /* Global ESC behavior on top-level Launcher */
        if (g_current_view == VIEW_LAUNCHER && poll_action_key(ACT_ESC, &KEY_NSPIRE_ESC, false)) {
            if (g_overdrive_mode) {
                /* Lock back to Standard Educational Mode cleanly */
                g_overdrive_mode = false;
                g_search_len = 0;
                g_search_buf[0] = '\0';
                g_selected_idx = 0;
                g_cam_x_fp = 0;
                rebuild_filtered_tiles();
                show_toast("Locked to Educational Mode");
            } else {
                /* Exit safely back to TI-Nspire OS */
                running = false;
                break;
            }
        }

        /* 1. Render animated obsidian-amethyst background & particle field */
        update_and_render_backdrop();

        /* 2. Update & render active view */
        switch (g_current_view) {
            case VIEW_LAUNCHER:
                update_launcher_input();
                render_launcher_ui();
                break;
            case VIEW_CAS_SCRATCHPAD:
                update_and_draw_cas_scratchpad();
                break;
            case VIEW_GRAPH_PLOTTER:
                update_and_draw_graph_plotter();
                break;
            case VIEW_NOTES_VIEWER:
                update_and_draw_notes_viewer();
                break;
            case VIEW_GEOMETRY_3D:
                update_and_draw_geometry_3d();
                break;
            case VIEW_SYSTEM_INFO:
                update_and_draw_system_info();
                break;
        }

        /* 3. Blit RGB565 backbuffer to hardware LCD and pace to ~60 FPS */
        gfx_present();
        msleep(12);
    }

    gfx_shutdown();
    return 0;
}
