/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Port settings and HUD adapted for the PS5 framebuffer from
 * https://github.com/CallMeBrado/Pokopia-PS5-Recomp, revision bd1a2b5,
 * gfx-bridge/{osk.c,port_settings.c,debug_overlay_pixels.h,osk_font.h}.
 * The original DejaVu Sans atlas includes its license in ui/osk_font.h.
 */
#include "ui.h"
#include "reports.h"
#include "ui/hud_font.h"
#include "ui/osk_font.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

enum {
    PAD_UP = 0x10, PAD_RIGHT = 0x20, PAD_DOWN = 0x40, PAD_LEFT = 0x80,
    PAD_L1 = 0x400, PAD_R1 = 0x800, PAD_CIRCLE = 0x2000,
    PAD_CROSS = 0x4000, PAD_SQUARE = 0x8000, PAD_TOUCH = 0x100000
};
enum { CAP, RESOLUTION, WIDESCREEN, INTERPOLATION, ANTI_ALIASING, SHARPNESS, TEXTURES, COUNTER, DEBUG_INFO,
       LOGS, NOTIFICATIONS, UPDATES, UPLOAD, ANISOTROPY, BRIGHTNESS, CONTRAST, SATURATION, VOLUME, DEAD_ZONE, RESPONSE,
       ACTION, ASSIGN, SWAP, RIGHT_DEAD, TRIGGER, RESTORE, CLOSE_MENU };
enum { GRAPHICS, PICTURE, GAMEPLAY, CONTROLS, SYSTEM };
static const int graphics_rows[] = {CAP, RESOLUTION,
#ifdef MELEE_WIDESCREEN
    WIDESCREEN,
#endif
#ifdef MELEE_INTERPOLATION
    INTERPOLATION,
#endif
    ANTI_ALIASING, SHARPNESS, TEXTURES, CLOSE_MENU};
static const int picture_rows[] = {ANISOTROPY, BRIGHTNESS, CONTRAST, SATURATION, CLOSE_MENU};
static const int gameplay_rows[] = {VOLUME, DEAD_ZONE, RESPONSE, CLOSE_MENU};
static const int control_rows[] = {ACTION, ASSIGN, SWAP, RIGHT_DEAD, TRIGGER, RESTORE, CLOSE_MENU};
static const int system_rows[] = {COUNTER, DEBUG_INFO, LOGS, NOTIFICATIONS, UPLOAD, UPDATES, CLOSE_MENU};
static const int *const rows[] = {graphics_rows,picture_rows,gameplay_rows,control_rows,system_rows};
static const char *const tabs[] = {"Graphics","Picture","Play","Controls","System"};
static const char *const actions[BIND_COUNT]={"A","B","X","Y","Z","L","R","Start",
                                             "D-pad up","D-pad right","D-pad down","D-pad left"};
static const char *const physical[]={"","L3","R3","Options","Up","Right","Down","Left","L2","R2",
                                    "L1","R1","Triangle","Circle","Cross","Square"};
static const char *const bindings[BIND_COUNT]={"bind_a","bind_b","bind_x","bind_y","bind_z",
    "bind_l","bind_r","bind_start","bind_up","bind_right","bind_down","bind_left"};
static const int factors[] = {1,2,4,8,16};
static const char *const levels[] = {"Off", "Low", "High"};
static const int rates[] = {30,60,120};
static const int heights[] = {480,720,900,1080,1296,1440,2160};
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
static const int row_counts[] = {COUNT(graphics_rows),COUNT(picture_rows),COUNT(gameplay_rows),
    COUNT(control_rows),COUNT(system_rows)};
_Static_assert(COUNT(rows)==COUNT(tabs) && COUNT(rows)==COUNT(row_counts),"Missing tab");

static int find_value(const int *values, int count, int n)
{
    for (int i = 0; i < count; ++i)
        if (values[i] == n) return i;
    return -1;
}

void ui_init(Ui *ui, const char *ini_path)
{
    *ui=(Ui){.ini_path=ini_path, .show_fps=1, .target_fps=60, .render_height=480,
             .anonymous_logs=1, .notifications=1, .hd_textures=1,
             .picture={100,100,100}, .anisotropy=1, .max_anisotropy=1,
             .volume=100, .dead_zone=15, .sensitivity=100, .tune={.right_dead=15,.trigger=234}};
#ifdef MELEE_WIDESCREEN
    ui->widescreen=1;
#ifdef MELEE_TEST_DEFAULT
    ui->interpolation=1;
    ui->target_fps=120;
#endif
#endif
    Tuning *t=&ui->tune;
    memcpy(t->keys,default_keys,BIND_COUNT);
    if (!ini_path) return;
    FILE *file = fopen(ini_path, "r");
    if (!file) {
        if (errno!=ENOENT) ui->anonymous_logs=0;
        return;
    }
    /* Existing settings must explicitly enable uploads. A missing, corrupt
       or duplicate preference cannot turn on reports or screenshots. */
    int logs_seen=0, bad_file=0;
    ui->anonymous_logs=0;
    for (;;) {
        char line[160];
        size_t length=0;
        int ch,bad_line=0;
        while ((ch=fgetc(file))!=EOF && ch!='\n') {
            if (!ch || length+1>=sizeof line) bad_line=1;
            else line[length++]=(char)ch;
        }
        if (bad_line) { bad_file=1; continue; }
        if (ch==EOF && !length) break;
        line[length]=0;
        char key[40]={0}, digits[5], trailing;
        int fields=sscanf(line, " %39[a-z_] = %4[0-9] %c", key, digits, &trailing);
        if (!strcmp(key,"anonymous_logs")) {
            ui->anonymous_logs=!logs_seen && fields==2 && !strcmp(digits,"1");
            logs_seen=1;
            continue;
        }
        if (fields!=2) continue;
        int n = 0;
        for (char *p = digits; *p; ++p) n = 10 * n + (*p - '0');
        if (!strcmp(key, "render_height") && find_value(heights, COUNT(heights), n) >= 0)
            ui->render_height = n;
        if (!strcmp(key, "frame_cap") && find_value(rates, COUNT(rates), n) >= 0)
            ui->target_fps = n;
        if (n < COUNT(levels)) {
            if (!strcmp(key, "anti_aliasing")) ui->anti_aliasing = n;
            if (!strcmp(key, "sharpness")) ui->sharpness = n;
        }
        if (!strcmp(key,"anisotropy") && find_value(factors,COUNT(factors),n)>=0) ui->anisotropy=n;
        if (!strcmp(key,"dead_zone") && n<=32) ui->dead_zone=n;
        if (!strcmp(key,"volume") && n<=100) ui->volume=n;
        if (!strcmp(key,"right_dead") && n<=32) t->right_dead=n;
        if (!strcmp(key,"trigger") && n>=10 && n<=255) t->trigger=n;
        if (!strcmp(key,"swap_sticks") && n<=1) t->swap_sticks=n;
        if (n>=1 && n<=15) for (int i=0;i<BIND_COUNT;i++) if (!strcmp(key,bindings[i])) t->keys[i]=n;
        if (n>=50 && n<=150) {
            if (!strcmp(key,"brightness")) ui->picture.brightness=n;
            if (!strcmp(key,"contrast")) ui->picture.contrast=n;
            if (!strcmp(key,"saturation")) ui->picture.saturation=n;
            if (!strcmp(key,"sensitivity")) ui->sensitivity=n;
        }
        if (n > 1) continue;
#ifdef MELEE_WIDESCREEN
        if (!strcmp(key, "widescreen")) ui->widescreen=n;
#ifdef MELEE_INTERPOLATION
        if (!strcmp(key,"frame_interpolation")) ui->interpolation=n;
#endif
#endif
        if (!strcmp(key, "hd_textures")) ui->hd_textures=n;
        if (!strcmp(key, "notifications")) ui->notifications=n;
        if (!strcmp(key, "fps_counter")) ui->show_fps=n;
        if (!strcmp(key, "debug_info")) ui->show_debug=n;
    }
    if (ferror(file)) bad_file=1;
    if (fclose(file) || bad_file) ui->anonymous_logs=0;
    if (ui->target_fps!=120) ui->interpolation=0;
    unsigned used=0;
    for (int i=0;i<BIND_COUNT;i++) {
        if (used&(1u<<t->keys[i])) {memcpy(t->keys,default_keys,BIND_COUNT); break;}
        used|=1u<<t->keys[i];
    }
}

static int save_settings(const Ui *ui)
{
    if (!ui->ini_path) return 1;
    char temp[512];
    int len = snprintf(temp, sizeof temp, "%s.tmp", ui->ini_path);
    if (len < 0 || len >= (int)sizeof temp) return 0;
    FILE *file = fopen(temp, "w");
    if (!file) return 0;
    const Tuning *t=&ui->tune;
    int written = fprintf(file,
        "# Hold the touchpad for one second to open port settings.\n"
        "frame_cap = %d\nrender_height = %d\n"
        "anti_aliasing = %d\nsharpness = %d\nfps_counter = %d\ndebug_info = %d\n"
        "anisotropy = %d\nbrightness = %d\ncontrast = %d\nsaturation = %d\n"
        "volume = %d\ndead_zone = %d\nsensitivity = %d\nhd_textures = %d\n"
        "right_dead = %d\ntrigger = %d\nswap_sticks = %d\n"
        "# anonymous_logs: 1 sends anonymous performance data, screenshots and Live View, 0 sends nothing.\n"
        "anonymous_logs = %d\n"
        "# notifications: 1 shows messages from the maintainer and new versions during the game.\n"
        "notifications = %d\n",
        ui->target_fps, ui->render_height, ui->anti_aliasing, ui->sharpness,
        ui->show_fps, ui->show_debug, ui->anisotropy,
        ui->picture.brightness, ui->picture.contrast, ui->picture.saturation,
        ui->volume, ui->dead_zone, ui->sensitivity, ui->hd_textures,
        t->right_dead, t->trigger, t->swap_sticks,
        ui->anonymous_logs, ui->notifications);
#ifdef MELEE_WIDESCREEN
    if (fprintf(file,"widescreen = %d\n",ui->widescreen)<0) written=-1;
#endif
#ifdef MELEE_INTERPOLATION
    if (fprintf(file,"frame_interpolation = %d\n",ui->interpolation)<0) written=-1;
#endif
    for (int i=0;i<BIND_COUNT;i++) if (fprintf(file,"%s = %u\n",bindings[i],t->keys[i])<0) written=-1;
    int ok = fclose(file) == 0 && written >= 0;
#if defined(_WIN32)
    if (ok) ok = MoveFileExA(temp, ui->ini_path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
    if (ok) ok = rename(temp, ui->ini_path) == 0;
#endif
    if (!ok) remove(temp);
    return ok;
}

void ui_pack_installed(Ui *ui)
{
    ui->pack_installed = ui->pack_changed = ui->hd_textures = 1;
    ui->save_failed = !save_settings(ui);
}

static int cycle(int value, int step, const int *values, int count)
{
    int i = find_value(values, count, value);
    return values[(i + step + count) % count];
}

static int adjust(int value,int step,int low,int high,int standard)
{
    if (!step) return standard;
    int next=value+step;
    return next<low ? low : next>high ? high : next;
}

static void change(Ui *ui, int row, int step)
{
    if (!step && row<ANISOTROPY) return;
    Tuning *t=&ui->tune;
    switch (row) {
    case ACTION: ui->binding=(ui->binding+BIND_COUNT+step)%BIND_COUNT; return;
    case SWAP: t->swap_sticks=step ? !t->swap_sticks : 0; break;
    case RIGHT_DEAD: t->right_dead=adjust(t->right_dead,step,0,32,15); break;
    case TRIGGER: t->trigger=adjust(t->trigger,5*step,10,255,234); break;
    case CAP:
        ui->target_fps=cycle(ui->target_fps, step, rates, COUNT(rates));
        if (ui->target_fps!=120) ui->interpolation=0;
        break;
    case INTERPOLATION:
        ui->interpolation=!ui->interpolation;
        if (ui->interpolation) ui->target_fps=120;
        break;
    case RESOLUTION: ui->render_height = cycle(ui->render_height, step, heights, COUNT(heights)); break;
    case WIDESCREEN: ui->widescreen=!ui->widescreen; break;
    case ANTI_ALIASING: ui->anti_aliasing = (ui->anti_aliasing + step + COUNT(levels)) % COUNT(levels); break;
    case SHARPNESS: ui->sharpness = (ui->sharpness + step + COUNT(levels)) % COUNT(levels); break;
    case TEXTURES: ui->hd_textures = !ui->hd_textures; break;
    case COUNTER: ui->show_fps = !ui->show_fps; break;
    case DEBUG_INFO: ui->show_debug = !ui->show_debug; break;
    case LOGS: ui->anonymous_logs = !ui->anonymous_logs; break;
    case NOTIFICATIONS: ui->notifications = !ui->notifications; break;
    case ANISOTROPY: {
        int limit=ui->max_anisotropy;
        if (limit<2) return;
        int last=find_value(factors,COUNT(factors),limit);
        if (last<1) return;
        int factor=ui->anisotropy>limit ? limit : ui->anisotropy;
        ui->anisotropy=step ? cycle(factor,step,factors,last+1) : 1;
        break;
    }
    case BRIGHTNESS: ui->picture.brightness=adjust(ui->picture.brightness,5*step,50,150,100); break;
    case CONTRAST: ui->picture.contrast=adjust(ui->picture.contrast,5*step,50,150,100); break;
    case SATURATION: ui->picture.saturation=adjust(ui->picture.saturation,5*step,50,150,100); break;
    case VOLUME: ui->volume=adjust(ui->volume,5*step,0,100,100); break;
    case DEAD_ZONE: ui->dead_zone=adjust(ui->dead_zone,step,0,32,15); break;
    case RESPONSE: ui->sensitivity=adjust(ui->sensitivity,5*step,50,150,100); break;
    default: return;
    }
    ui->save_failed = !save_settings(ui);
    if (ui->save_failed && row==LOGS) ui->anonymous_logs=0;
}

enum { LEFT = 480, TOP = 200, W = 960, H = 680, X = LEFT + 36, ROW_W = W - 72 };
enum { FONT_SIZE = 60, NOTE_SIZE = 20, NOTE_ROOM = ROW_W - 60, NOTE_ROWS = 10, NOTE_LINES = 160 };
static int span_width(int size, const char *text, int length)
{
    int units = 0;
    for (; length > 0; --length, ++text)
        if (*text >= 32 && *text < 127) units += osk_glyphs[*text - 32].advance;
    return units * size / FONT_SIZE;
}

/* Release notes wrapped at spaces. Drawing and scrolling use the same lines.
 * Later lines of a list item are indented past its "- ". */
typedef struct { const char *text; int length, indent; } NoteLine;
static int wrap_notes(const char *s, NoteLine *lines)
{
    const int hang = span_width(NOTE_SIZE, "- ", 2);
    int count = 0;
    while (*s && count < NOTE_LINES) {
        const char *end = s + strcspn(s, "\n");
        const int item = s[0] == '-' && s[1] == ' ';
        if (s == end) lines[count++] = (NoteLine){s, 0, 0};
        for (int first = 1; s < end && count < NOTE_LINES; first = 0) {
            const int indent = item && !first ? hang : 0;
            int fit = 1, word = 0, left = (int)(end - s);
            while (fit < left && span_width(NOTE_SIZE, s, fit + 1) <= NOTE_ROOM - indent) {
                if (s[fit] == ' ') word = fit;
                ++fit;
            }
            if (fit < left && s[fit] != ' ' && word) fit = word;
            lines[count++] = (NoteLine){s, fit, indent};
            s += fit;
            while (s < end && *s == ' ') ++s;
        }
        s = *end ? end + 1 : end;
    }
    return count;
}

static int update_state(const Ui *ui)
{
    return ui->update ? ui->update->state : UPDATE_OFF;
}

static int last_scroll(const Ui *ui)
{
    NoteLine lines[NOTE_LINES];
    if (update_state(ui) != UPDATE_AVAILABLE) return 0;
    int count = wrap_notes(ui->update->notes, lines);
    return count > NOTE_ROWS ? count - NOTE_ROWS : 0;
}

int ui_input(Ui *ui, uint32_t buttons, uint64_t now_us)
{
    uint32_t pressed = buttons & ~ui->previous;
    ui->previous = buttons;
    if (ui->wait_release) {
        if (buttons) return 1;
        ui->wait_release = 0;
    }
    if (ui->listen) {
        if (pressed&PAD_TOUCH) ui->listen=0;
        else for (int key=1;key<=15;key++) if (pressed&(1u<<key)) {
            unsigned char *map=ui->tune.keys;
            for (int i=0;i<BIND_COUNT;i++) if (map[i]==key) map[i]=map[ui->binding];
            map[ui->binding]=key;
            ui->listen=0;
            ui->wait_release=1;
            ui->save_failed=!save_settings(ui);
            break;
        }
        return 1;
    }
    if (!ui->open) {
        if (!(buttons & PAD_TOUCH)) return 0;
        if ((pressed & PAD_TOUCH) || now_us < ui->touch_start_us) ui->touch_start_us = now_us;
        if (now_us - ui->touch_start_us >= 1000000) {
            ui->open = 1;
            ui->tab = ui->row = 0;
            ui->wait_release = 1;
        }
        return 1;
    }
    if (ui->updates_page) {
        if (pressed & (PAD_CIRCLE | PAD_TOUCH)) ui->updates_page = 0;
        else if (pressed & PAD_CROSS) {
            ui->check_update = 1;
            ui->scroll = 0;
        } else if (buttons & (PAD_UP | PAD_DOWN)) {
            int fresh = (pressed & (PAD_UP | PAD_DOWN)) != 0;
            if (fresh || now_us >= ui->repeat_us) {
                int last = last_scroll(ui);
                ui->scroll += (buttons & PAD_UP) ? -1 : 1;
                ui->scroll = ui->scroll < 0 ? 0 : ui->scroll > last ? last : ui->scroll;
                ui->repeat_us = now_us + (fresh ? 380000 : 90000);
            }
        }
        return 1;
    }
    int row = rows[ui->tab][ui->row];
    if ((pressed & (PAD_CIRCLE | PAD_TOUCH)) || (row == CLOSE_MENU && (pressed & PAD_CROSS))) {
        ui->open = 0;
        ui->wait_release = 1;
    } else if (pressed & (PAD_L1 | PAD_R1)) {
        ui->tab = (ui->tab + COUNT(rows) + ((pressed & PAD_L1) ? -1 : 1)) % COUNT(rows);
        ui->row = 0;
    } else if (buttons & (PAD_UP | PAD_DOWN)) {
        int fresh = (pressed & (PAD_UP | PAD_DOWN)) != 0;
        if (fresh || now_us >= ui->repeat_us) {
            int count = row_counts[ui->tab];
            ui->row = (ui->row + count + ((buttons & PAD_UP) ? -1 : 1)) % count;
            ui->repeat_us = now_us + (fresh ? 380000 : 90000);
        }
    } else if (row==ASSIGN && (pressed&PAD_CROSS)) {
        ui->listen=ui->wait_release=1;
    } else if (row==UPDATES && (pressed&PAD_CROSS)) {
        ui->updates_page=ui->check_update=1;
        ui->scroll=0;
    } else if (row==RESTORE && (pressed&PAD_CROSS)) {
        memcpy(ui->tune.keys,default_keys,BIND_COUNT);
        ui->tune.swap_sticks=0;
        ui->tune.right_dead=ui->dead_zone=15;
        ui->tune.trigger=234;
        ui->sensitivity=100;
        ui->save_failed=!save_settings(ui);
    } else if (pressed & PAD_SQUARE) {
        change(ui,row,0);
    } else if (row == UPLOAD || (row == TEXTURES && !ui->pack_installed)) {
        if (pressed & PAD_CROSS) ui->upload_pack = 1;
    } else if (pressed & (PAD_LEFT | PAD_RIGHT | PAD_CROSS)) {
        /* A held direction can scroll through labels, but never flip a switch twice. */
        change(ui, row, (pressed & PAD_LEFT) ? -1 : 1);
    }
    return 1;
}

enum { WIDTH = 1920, HEIGHT = 1080 };
typedef struct {
    uint32_t *p;
    int stride;
} Canvas;

static void fill(Canvas c, int x, int y, int w, int h, uint32_t color)
{
    int right = x + w < WIDTH ? x + w : WIDTH;
    if (x < 0) x = 0;
    for (int j = y < 0 ? 0 : y; j < y + h && j < HEIGHT; ++j) {
        uint32_t *row = c.p + j * c.stride;
        for (int i = x; i < right; ++i) row[i] = color;
    }
}

static void blend(Canvas c, int x, int y, uint32_t color, unsigned a)
{
    if (!a || (unsigned)x >= WIDTH || (unsigned)y >= HEIGHT) return;
    uint32_t *p = &c.p[y * c.stride + x];
    if (a == 255) {
        *p = color;
        return;
    }
    uint32_t rgb = 0xff000000u;
    for (int shift = 0; shift <= 16; shift += 8) {
        unsigned f = (color >> shift) & 255u, b = (*p >> shift) & 255u;
        rgb |= ((a * f + (255 - a) * b + 127) / 255) << shift;
    }
    *p = rgb;
}

static void rounded(Canvas c, int x, int y, int w, int h, int r, uint32_t color)
{
    fill(c, x, y + r, w, h - 2 * r, color);
    fill(c, x + r, y, w - 2 * r, r, color);
    fill(c, x + r, y + h - r, w - 2 * r, r, color);
    for (int j = 0; j < r; ++j) {
        for (int i = 0; i < r; ++i) {
            int d = r * r + r - (r - i) * (r - i) - (r - j) * (r - j);
            if (d <= 0) continue;
            unsigned a = d >= 2 * r ? 255 : (unsigned)(255 * d / (2 * r));
            blend(c, x + i, y + j, color, a);
            blend(c, x + w - 1 - i, y + j, color, a);
            blend(c, x + i, y + h - 1 - j, color, a);
            blend(c, x + w - 1 - i, y + h - 1 - j, color, a);
        }
    }
}

void ui_text(uint32_t *pixels, int stride, int x, int y, int scale,
             uint32_t color, const char *text)
{
    _Static_assert(COUNT(alphabet) == COUNT(font) + 1, "HUD alphabet and font must match");
    Canvas c = {pixels, stride};
    for (; *text && x < WIDTH; ++text, x += 6 * scale) {
        int ch = *text;
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        const char *match = strchr(alphabet, ch);
        const uint8_t *glyph = font[(match ? match : strchr(alphabet, '?')) - alphabet];
        for (int j = 0; j < 7; ++j)
            for (int i = 0; i < 5; ++i)
                if (glyph[j] & (16 >> i))
                    fill(c, x + i * scale, y + j * scale, scale, scale, color);
    }
}

int ui_label_width(int size, const char *text)
{
    return span_width(size, text, (int)strlen(text));
}

// The standings and lap overlays draw the same glyphs at several sizes.
// Retain just the coverage, so colors, alignment and shadow passes still
// blend against the current background. Collisions only cause a redraw.
enum { MASK_ROWS=104, MASK_WIDTH=64, MASK_COUNT=192 };
typedef struct {
    int size, glyph;
    uint8_t first[MASK_ROWS], last[MASK_ROWS];
    uint8_t alpha[MASK_ROWS][MASK_WIDTH];
} GlyphMask;

static void glyph(Canvas c, int x, int y, int size, uint32_t color, int g)
{
    const int w = osk_glyphs[g].width * size / FONT_SIZE;
    const int h = OSK_FONT_CELL * size / FONT_SIZE;
    const uint8_t *atlas = osk_font_atlas + osk_glyphs[g].x;
    static _Thread_local GlyphMask masks[MASK_COUNT];
    GlyphMask *m = w<=MASK_WIDTH && h<=MASK_ROWS ? &masks[(101u*size+g)%MASK_COUNT] : NULL;
    if (!m || m->glyph!=g || m->size!=size) {
        // Average four subpixel samples to preserve thin strokes.
        for (int j = 0; j < h; ++j) {
            int top = ((j * FONT_SIZE + FONT_SIZE / 4) / size) * OSK_FONT_ATLAS_WIDTH;
            int low = ((j * FONT_SIZE + 3 * FONT_SIZE / 4) / size) * OSK_FONT_ATLAS_WIDTH;
            int first=w, last=0;
            for (int i = 0; i < w; ++i) {
                int a = (i * FONT_SIZE + FONT_SIZE / 4) / size;
                int b = (i * FONT_SIZE + 3 * FONT_SIZE / 4) / size;
                unsigned alpha = (atlas[top+a]+atlas[top+b]+atlas[low+a]+atlas[low+b]+2)/4;
                if (!m) blend(c,x+i,y+j,color,alpha);
                else {
                    m->alpha[j][i]=(uint8_t)alpha;
                    if (alpha) {
                        if (first==w) first=i;
                        last=i+1;
                    }
                }
            }
            if (m) { m->first[j]=first; m->last[j]=last; }
        }
        if (!m) return;
        m->size=size;
        m->glyph=g;
    }
    for (int j=0;j<h;++j)
        for (int i=m->first[j];i<m->last[j];++i)
            blend(c,x+i,y+j,color,m->alpha[j][i]);
}

static void label(Canvas c, int x, int y, int size, uint32_t color, const char *text)
{
    if (size <= 0) return;
    int advance = 0;
    int top = y - OSK_FONT_BASELINE * size / FONT_SIZE;
    for (; *text; ++text) {
        if (*text < 32 || *text >= 127) continue;
        int g = *text - 32;
        int left = x + (advance - osk_glyphs[g].origin) * size / FONT_SIZE;
        if (left >= WIDTH) break;
        advance += osk_glyphs[g].advance;
        glyph(c,left,top,size,color,g);
    }
}

void ui_label(uint32_t *pixels, int stride, int x, int baseline, int size,
              uint32_t color, const char *text)
{
    label((Canvas){pixels, stride}, x, baseline, size, color, text);
}

/* The largest size up to the given one at which the text fits. */
static int fit(int size, int room, const char *text)
{
    while (size > 8 && ui_label_width(size, text) > room) --size;
    return size;
}

static void center(Canvas c, int x, int y, int size, uint32_t color, const char *text)
{
    label(c, x - ui_label_width(size, text) / 2, y, size, color, text);
}

/* Same palette, tab strip and button legend as the Pokopia port. */
static const uint32_t white = 0xffffffff, band = 0xff263480, ink = 0xff343640,
                      action = 0xff3070e8, highlight = 0xff00a8ff,
                      value_bg = 0xffe4e7ee, key = 0xff3c3e48;

#include "ui/pad.inc"

static const char *value_text(const Ui *ui, int row, char *s, size_t len)
{
    const Tuning *t=&ui->tune;
    switch (row) {
    case ACTION:return actions[ui->binding];
    case ASSIGN:return ui->listen ? "Press a button" : physical[t->keys[ui->binding]];
    case SWAP:return t->swap_sticks ? "On" : "Off";
    case RIGHT_DEAD:snprintf(s,len,"%d / 127",t->right_dead);return s;
    case TRIGGER:snprintf(s,len,"%d / 255",t->trigger);return s;
    case RESTORE:return "Reset controls";
    case ANISOTROPY:
        if (ui->max_anisotropy<2) return "Unavailable";
        if (ui->anisotropy==1) return "Off";
        snprintf(s,len,"%dx",ui->anisotropy>ui->max_anisotropy ? ui->max_anisotropy : ui->anisotropy);
        return s;
    case BRIGHTNESS: snprintf(s,len,"%d%%",ui->picture.brightness); return s;
    case CONTRAST: snprintf(s,len,"%d%%",ui->picture.contrast); return s;
    case SATURATION: snprintf(s,len,"%d%%",ui->picture.saturation); return s;
    case VOLUME: snprintf(s,len,"%d%%",ui->volume); return ui->volume ? s : "Muted";
    case DEAD_ZONE: snprintf(s,len,"%d / 127",ui->dead_zone); return s;
    case RESPONSE: snprintf(s,len,"%d%%",ui->sensitivity); return s;
    case CAP: snprintf(s, len, "%d fps", ui->target_fps); return s;
    case RESOLUTION: snprintf(s, len, "%dp", ui->render_height); return s;
    case INTERPOLATION: return ui->interpolation ? "On" : "Off";
    case WIDESCREEN: return ui->widescreen ? "On  16:9" : "Off  4:3";
    case ANTI_ALIASING: return levels[ui->anti_aliasing];
    case SHARPNESS: return levels[ui->sharpness];
    case TEXTURES: return !ui->pack_installed ? "Install..." : ui->hd_textures ? "On" : "Off";
    case UPLOAD: return ui->pack_installed ? "Replace..." : "Install...";
    case COUNTER: return ui->show_fps ? "On" : "Off";
    case DEBUG_INFO: return ui->show_debug ? "On" : "Off";
    case LOGS: return ui->anonymous_logs ? "On" : "Off";
    case NOTIFICATIONS: return ui->notifications ? "On" : "Off";
    case UPDATES:
        switch (update_state(ui)) {
        case UPDATE_OFFLINE: return "Unavailable";
        case UPDATE_CHECKING: return "Checking...";
        case UPDATE_CURRENT: return "Up to date";
        case UPDATE_AVAILABLE: snprintf(s,len,"%.12s available",ui->update->latest); return s;
        case UPDATE_UNLISTED: return "No release yet";
        case UPDATE_FAILED: return "Couldn't check";
        default: return "Off";
        }
    default: return "";
    }
}

static const char *delivery(const Ui *ui)
{
    if (!ui->anonymous_logs) return "Off";
    switch (ui->report_status) {
    case REPORTS_OFFLINE: return "Unavailable in this build";
    case REPORTS_FAILED: return "Last delivery failed";
    case REPORTS_PENDING: return "Waiting for delivery";
    case REPORTS_DELIVERED: return "Last report delivered";
    case REPORTS_OFF: return "Off";
    default: return "Unknown";
    }
}

static void stick_meter(Canvas c,const Ui *ui,int x,int y)
{
    // Raw displacement is visible even inside the highlighted dead zone.
    const int dx=ui->stick_x,dy=ui->stick_y,dead=ui->dead_zone;
    label(c,x,y+14,20,ink,"Left stick");
    for (int i=0;i<2;i++) {
        int cx=x+348+350*i, pos=i ? -dy : dx;
        char reading[20];
        snprintf(reading,sizeof reading,"%c %+d",i ? 'Y' : 'X',pos);
        label(c,cx-202,y+14,18,ink,reading);
        rounded(c,cx-112,y-1,224,18,6,0xffb6bed0);
        int span=(dead*110+63)/127;
        fill(c,cx-span,y-1,span*2+1,18,band);
        fill(c,cx+pos*110/128-3,y-5,7,26,pos>dead || pos< -dead ? action : highlight);
    }
}

static void window(Canvas c, const char *title, const char *hint, uint32_t color)
{
    fill(c, LEFT, TOP, W, H, 0xff182050);
    fill(c, LEFT + 4, TOP + 4, W - 8, 90, band);
    fill(c, LEFT + 4, TOP + 94, W - 8, H - 98, 0xffd6d9e0);
    label(c, X, TOP + 60, 32, white, title);
    label(c, X + ROW_W - ui_label_width(17, hint), TOP + 59, 17, color, hint);
}

static void check_mark(Canvas c, int x, int y)
{
    for (int j = -46; j <= 46; ++j)
        for (int i = -46; i <= 46; ++i) {
            int d = i * i + j * j;
            if (d <= 46 * 46) blend(c, x + i, y + j, 0xff26a65b, d < 45 * 45 ? 255 : 128);
        }
    for (int i = 0; i <= 16; ++i) fill(c, x - 24 + i, y - 4 + i, 8, 8, white);
    for (int i = 0; i <= 30; ++i) fill(c, x - 8 + i, y + 12 - i, 8, 8, white);
}

static UiRect updates(Canvas c, const Ui *ui)
{
    static const uint32_t muted = 0xff6e727e;
    const int state = update_state(ui);
    char line[96];
    window(c, "Updates", "You have version " GCF_REPORT_VERSION, 0xffbec8f0);
    if (state == UPDATE_AVAILABLE) {
        snprintf(line, sizeof line, "Version %s is available", ui->update->latest);
        label(c, X, TOP + 146, 30, band, line);
        label(c, X, TOP + 180, 19, ink, "Install the new version of this game to update. Your saves and settings stay.");
        rounded(c, X, TOP + 202, ROW_W, 392, 12, 0xfff7f8fa);
        label(c, X + 30, TOP + 240, 22, action, "What's new");
        NoteLine lines[NOTE_LINES];
        const int count = wrap_notes(ui->update->notes, lines);
        const int last = count > NOTE_ROWS ? count - NOTE_ROWS : 0;
        const int first = ui->scroll < last ? ui->scroll : last;
        for (int i = first; i < count && i < first + NOTE_ROWS; ++i) {
            char text[256];
            snprintf(text, sizeof text, "%.*s", lines[i].length, lines[i].text);
            label(c, X + 30 + lines[i].indent, TOP + 276 + 33 * (i - first), NOTE_SIZE, ink, text);
        }
        if (!count) label(c, X + 30, TOP + 276, NOTE_SIZE, muted, "No notes for this version.");
        const char *more = first && first < last ? "More above and below" : first ? "More above" :
                           last ? "More below" : "";
        label(c, X + ROW_W - 30 - ui_label_width(17, more), TOP + 239, 17, muted, more);
    } else {
        const char *title = "Update checks are off", *detail = "Turn on Send anonymous logs to check for updates.";
        switch (state) {
        case UPDATE_OFFLINE:
            title = "Update checks are unavailable";
            detail = "This build has no network connection.";
            break;
        case UPDATE_CHECKING:
            title = "Checking for updates...";
            detail = "This takes a few seconds.";
            break;
        case UPDATE_CURRENT:
            check_mark(c, WIDTH / 2, TOP + 270);
            title = "You're up to date";
            detail = "The game checks again every 30 minutes.";
            break;
        case UPDATE_UNLISTED:
            title = "No release yet";
            detail = "The update server has no release of this game.";
            break;
        case UPDATE_FAILED:
            title = "Couldn't check for updates";
            detail = "Check the network connection. The game tries again in two minutes.";
            break;
        }
        center(c, WIDTH / 2, TOP + 370, 30, ink, title);
        center(c, WIDTH / 2, TOP + 406, 20, muted, detail);
    }
    const int base = TOP + 638;
    ps_icon(c, X + 16, base, 17, PS_X);
    label(c, X + 41, base + 7, 20, ink, "Check again");
    ps_icon(c, X + 216, base, 17, PS_CIRCLE);
    label(c, X + 241, base + 7, 20, ink, "Back");
    if (last_scroll(ui)) {
        ps_icon(c, X + 340, base, 18, PS_DPAD);
        label(c, X + 370, base + 7, 20, ink, "Scroll");
    }
    return (UiRect){LEFT, TOP, W, H};
}

static UiRect menu(Canvas c, const Ui *ui, const UiStats *stats)
{
    static const char *const names[] = {
        "Display cap", "Render resolution", "Widescreen", "Frame interpolation", "Anti-aliasing", "Sharpness", "HD textures",
        "FPS counter", "Debug info", "Send anonymous logs", "Notifications", "Updates", "Upload texture pack",
        "Anisotropic filtering", "Brightness", "Contrast", "Saturation",
        "Master volume", "Left stick dead zone", "Stick sensitivity",
        "GameCube button", "Assigned button", "Swap sticks", "Right stick dead zone", "Trigger threshold", "Default layout"
    };
    _Static_assert(COUNT(names)==CLOSE_MENU,"Missing settings label");
    int resolution=stats->active_height && stats->active_height!=ui->render_height;
    int textures=ui->pack_changed || (ui->pack_installed && ui->hd_textures!=ui->pack_active);
    int refresh=stats->display_hz<120 && ui->target_fps==120;
    const char *hint = ui->save_failed ? "Settings could not be saved"
                     : textures || resolution ? "Restart the game to apply your changes"
                     : refresh ? "Restart to request 120 Hz output"
                     : "Changes save automatically";
    window(c, "Port settings", hint,
           resolution || refresh || textures || ui->save_failed ? 0xffffd678 : 0xffbec8f0);

    for (int i = 0; i < 2; ++i) {
        int kx = X + i * (ROW_W - 54);
        ps_shoulder(c,kx+27,TOP+137,i?"R1":"L1");
    }
    for (int i=0;i<COUNT(tabs);++i) {
        int tx=X+65+i*154;
        rounded(c,tx,TOP+112,142,50,8,ui->tab==i ? action : value_bg);
        center(c,tx+71,TOP+145,19,ui->tab==i ? white : ink,tabs[i]);
    }
    int dense=row_counts[ui->tab]>6;
    int compact=row_counts[ui->tab]>7;
    int row_h=compact ? 32 : dense ? 37 : 46;
    int inset=compact ? 3 : dense ? 5 : 8;
    for (int i = 0; rows[ui->tab][i] != CLOSE_MENU; ++i) {
        int row = rows[ui->tab][i], y = TOP + 184 + (row_h + (compact ? 7 : 9)) * i;
        int mid = y + row_h / 2;
        if (ui->row == i) rounded(c, X - 5, y - 5, ROW_W + 10, row_h + 10, 15, highlight);
        rounded(c, X, y, ROW_W, row_h, 10, 0xfff7f8fa);
        label(c, X + 22, mid + 9, 25, ink, names[row]);
        int vx = X + ROW_W - 266;
        rounded(c, vx, y + inset, 252, row_h - 2 * inset, 8, value_bg);
        char value[24];
        int assigned=row==ASSIGN ? ui->tune.keys[ui->binding]:0;
        if (!ui->listen && assigned>=3 && assigned<=15) {
            int r=ps_min(18,row_h/2-inset);
            if (assigned>=8 && assigned<=11) ps_shoulder(c,vx+126,mid,physical[assigned]);
            else ps_icon(c,vx+126,mid,r,assigned);
        } else center(c, vx + 126, mid + 8, 23, ink, value_text(ui, row, value, sizeof value));
        if (ui->row == i && row != UPLOAD && row!=UPDATES && row!=ASSIGN && row!=RESTORE && (row != TEXTURES || ui->pack_installed) &&
            (row!=ANISOTROPY || ui->max_anisotropy>1)) {
            center(c, vx + 20, mid + 8, 23, ink, "<");
            center(c, vx + 232, mid + 8, 23, ink, ">");
        }
    }

    char status[96];
    int selected=rows[ui->tab][ui->row];
    if (ui->tab==GRAPHICS) {
        snprintf(status, sizeof status, "Current render size    %dp        Display    %u Hz",
                 stats->active_height,stats->display_hz);
        center(c, WIDTH / 2, TOP + 481, 21, band, status);
        const char *help = selected==ANTI_ALIASING ? "Smooths jagged edges. Changes apply immediately."
                         : selected==SHARPNESS ? "Makes fine details stand out. Changes apply immediately."
                         : selected==TEXTURES && !ui->pack_installed ? "Select to upload a Dolphin texture ZIP from your browser."
                         : selected==TEXTURES ? "Restart to apply. To replace the pack, open the System tab."
                         : selected==INTERPOLATION && ui->interpolation && refresh ? "Restart with a 120 Hz display to enable extra frames in fights."
                         : selected==INTERPOLATION ? "Adds frames between game updates in fights. On sets the cap to 120."
                         : selected==WIDESCREEN ? "Shows more of the stage on both sides. Menus and movies stay 4:3."
                         : selected==RESOLUTION ? "Restart the game to apply a new render resolution."
                         : selected==CLOSE_MENU ? "Return to the game."
                         : "Limits display updates. Game speed and simulation timing stay unchanged.";
        center(c, WIDTH / 2, TOP + 509, 19, ink, help);
    } else if (ui->tab==PICTURE) {
        const char *help=selected==ANISOTROPY && ui->max_anisotropy<2 ? "Anisotropic filtering is unavailable."
            : selected==ANISOTROPY ? "Improves distant textures at an angle. Higher levels use more GPU time."
            : selected==BRIGHTNESS ? "Adjusts midtones while preserving black and white."
            : selected==CONTRAST ? "Adjusts the difference between light and dark areas."
            : selected==SATURATION ? "Adjusts color intensity. 100% keeps the original colors." : "Return to the game.";
        center(c,WIDTH/2,TOP+487,20,ink,help);
    } else if (ui->tab==CONTROLS) {
        const char *help=ui->listen ? "Press a button to assign it. Touchpad cancels. Used buttons swap automatically." :
            selected==ASSIGN ? "Select to rebind the highlighted button. Menu controls stay the same." :
            selected==RESTORE ? "Restore all buttons, stick settings and trigger sensitivity." :
            selected==TRIGGER ? "Lower values activate a trigger earlier." :
            selected==ACTION ? "Choose the GameCube button, then move down to assign a DualSense button." :
            "Controller changes apply to all local players.";
        center(c,WIDTH/2,TOP+486,19,ink,help);
    } else if (ui->tab==GAMEPLAY) {
        const char *help=selected==DEAD_ZONE ? "Raise this if your stick drifts at rest. The dark bands show the dead zone."
            : selected==RESPONSE ? "Higher values increase the initial stick response without changing full travel."
            : selected==VOLUME ? "Adjusts all game audio. Set to 0% to mute." : "Return to the game.";
        stick_meter(c,ui,X+28,TOP+385);
        center(c,WIDTH/2,TOP+459,20,ink,help);
        center(c,WIDTH/2,TOP+492,18,band,"Controller adjustments apply to all players on this console.");
    } else {
        const char *help=selected==UPLOAD ? "Select to upload a texture ZIP. Restart to apply."
            : selected==COUNTER ? "Counts game and interpolated frames. Repeated frames are excluded."
            : selected==DEBUG_INFO ? "Displays frame rates, render size, audio level and connected controllers."
            : selected==NOTIFICATIONS && !ui->anonymous_logs ? "Messages arrive with reports. Turn on Send anonymous logs to get them."
            : selected==NOTIFICATIONS ? "Shows new versions and messages from the maintainer outside Online Play."
            : selected==UPDATES ? "Select to check for a new version and read what changed."
            : selected!=LOGS ? "Return to the game."
            : ui->anonymous_logs ? "Shares performance data, screenshots and live game pictures. Off stops all."
            : "Reporting is off. No performance data or pictures are sent.";
        snprintf(status,sizeof status,"%s     Reports     %s",GCF_DISC_ID,delivery(ui));
        center(c,WIDTH/2,TOP+481,21,band,status);
        center(c,WIDTH/2,TOP+509,19,ink,help);
    }

    if (rows[ui->tab][ui->row] == CLOSE_MENU)
        rounded(c, WIDTH / 2 - 113, TOP + 525, 226, 70, 15, highlight);
    rounded(c, WIDTH / 2 - 108, TOP + 530, 216, 60, 10, action);
    center(c, WIDTH / 2, TOP + 569, 25, white, "Close");
    int base=TOP+638;
    ps_icon(c,X+16,base,17,PS_X);
    label(c,X+41,base+7,20,ink,"Change");
    ps_icon(c,X+166,base,17,PS_CIRCLE);
    label(c,X+191,base+7,20,ink,"Close");
    if (ui->tab!=GRAPHICS && ui->tab!=SYSTEM) {
        ps_icon(c,X+303,base,17,PS_SQUARE);
        label(c,X+328,base+7,20,ink,"Reset value");
    }
    ps_icon(c,X+505,base,18,PS_DPAD);
    label(c,X+535,base+7,20,ink,"Adjust");
    ps_shoulder(c,X+708,base,"L1");
    ps_shoulder(c,X+765,base,"R1");
    label(c,X+802,base+7,20,ink,"Tabs");
    return (UiRect){LEFT, TOP, W, H};
}

static void hud_panel(Canvas c, UiRect r)
{
    fill(c, r.x, r.y, r.w, r.h, 0xff585858);
    fill(c, r.x + 1, r.y + 1, r.w - 2, r.h - 2, 0xff101010);
}

#ifdef MELEE_ONLINE
#include "arena/view.inc"
#endif

UiPanels ui_draw(const Ui *ui, uint32_t *pixels, int stride, const UiStats *stats)
{
    enum { EDGE=12, TOP=6, BAR=30 };
    UiPanels panels={0};
    Canvas c={pixels,stride};
    if (ui->open) panels.rects[panels.count++]=ui->updates_page ? updates(c,ui) : menu(c,ui,stats);
#ifdef MELEE_ONLINE
    else {
        ArenaView arena;
        arena_snapshot(&arena);
        UiRect box=arena_draw(c,&arena);
        // Give the winning animation the full screen until the native
        // scoreboard arrives. The game can briefly be wide during loading.
        static uint64_t records_at;
        if (arena.native==2 && !stats->wide_frame) {
            struct timespec t;
            clock_gettime(CLOCK_MONOTONIC,&t);
            uint64_t now=(uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
            if (!records_at) records_at=now+2500;
            if (now>=records_at) victory_records(c,&arena,&panels);
        } else records_at=0;
        panels.cutout=box.w && box.w<WIDTH;
        if (box.w) panels.rects[panels.count++]=box;
        // Full-screen online pages pause the guest. Its last FPS reading
        // is stale until live gameplay resumes.
        if (box.w==WIDTH) return panels;
    }
#endif
    if (ui->notice[0]) {
        UiRect r={360,48,1200,84};
        panels.rects[panels.count++]=r;
        fill(c,r.x,r.y,r.w,r.h,0xff182050);
        fill(c,r.x+3,r.y+3,r.w-6,r.h-6,band);
        fill(c,r.x+3,r.y+3,9,r.h-6,highlight);
        label(c,r.x+32,r.y+30,fit(17,r.w-64,GCF_TITLE),0xffbec8f0,GCF_TITLE);
        label(c,r.x+32,r.y+64,fit(28,r.w-64,ui->notice),white,ui->notice);
    }
    if (ui->show_fps && stats->gx_fps+stats->generated_fps>0.f) {
        char fps[16];
        snprintf(fps,sizeof fps,"FPS %.1f",stats->gx_fps+stats->generated_fps);
        UiRect r={WIDTH-EDGE-140,TOP,140,BAR};
        panels.rects[panels.count++]=r;
        hud_panel(c,r);
        ui_text(pixels,stride,r.x+8,r.y+8,2,white,fps);
    }
    if (ui->show_debug) {
        UiRect r={EDGE,TOP,682,BAR};
        panels.rects[panels.count++]=r;
        hud_panel(c,r);
        char line[72];
        snprintf(line,sizeof line,"%s   GAME %.1f   INTERP %.1f   VI %.1f Hz   OUT %.1f Hz",GCF_DISC_ID,
                 stats->gx_fps,stats->generated_fps,stats->sim_hz,stats->fps);
        label(c,r.x+8,r.y+13,14,white,line);
        snprintf(line,sizeof line,"%dp   DISPLAY %u Hz   AUDIO %s %u   PADS %c %c %c %c",
                 stats->active_height,stats->display_hz,stats->audio_active ? "peak" : "off",
                 stats->audio_peak,stats->pad_mask & 1 ? '1':'-',stats->pad_mask & 2 ? '2':'-',
                 stats->pad_mask & 4 ? '3':'-',stats->pad_mask & 8 ? '4':'-');
        label(c,r.x+8,r.y+26,14,0xffd0d0d0,line);
    }
    return panels;
}
