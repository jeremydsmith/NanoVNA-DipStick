// JDS: interactive simulator for the H4 build of DipStick (see JDS-SIM.md).
//
// It includes dt_sim.c, so it runs exactly the firmware code the scripted tests
// run (dt_analyzer.c, dt_ui.c, dt_screens.c, dt_gfx.c, dt_fonts.c), with the
// same stand-ins for the hardware. On top of that it adds:
//   - a window showing the H4's 320 x 480 screen, mouse = touch, keys = jog;
//   - a simulated antenna you can cut while it runs: f = K / (L + c);
//   - the feedline (PORT, PIGTAIL, RG8X 50FT) with its length, loss and phase;
//   - an H4 front end made from raw readings recorded on a real H4 (dt_sim.c's
//     h4_raw table), corrected with the same Ed/Es/Er maths as main.c, so a
//     calibration made at the far end of the coax removes it, as on the unit;
//   - calibrations and settings kept between runs (live_state.bin);
//   - screenshots (P) to out/live_NNN.png.
// The simulated SD card (jds_sdcard.c, folder sdcard/) is linked in for the
// JDS features that use it.
#define JDS_LIVE
#include "dt_sim.c"
#include <SDL.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#define JL_ED 0                                    // main.c's ETERM_ED, ETERM_ES (dt_sim.c names only ER and ET)
#define JL_ES 1

//------------------------------------------------------------------------------
// The simulated world: antenna, feedline, H4 front end
//------------------------------------------------------------------------------
typedef struct {
  const char *name, *meaning;   // what the length means
  double K, c;                  // f (MHz) = K / (L + c), L and c in cm
  double L0, R, Q;              // starting length; R at resonance; Q (how sharp the dip is)
} jl_ant_t;
static const jl_ant_t jl_ants[] = {
  {"10m dipole, cut long",    "per side",          7047.0, 10.0, 260.0, 50.0, 16},   // dip 26.10 MHz
  {"10m dipole, near target", "per side",          7047.0, 10.0, 240.9, 50.0, 16},   // dip 28.09 MHz
  {"20m vertical",            "vertical only",     7193.3,  5.0, 503.0, 43.5, 20},   // 14.16 MHz, SWR 1.15
  {"2m Yagi",                 "driven el. per side", 7178.5, 1.0,  48.0, 50.0, 17},  // 146.5 MHz
  {"GMRS J-pole",             "radiator",         21742.0,  1.0,  46.0, 50.0, 11},   // 462.6 MHz
  {"20/15/10 fan dipole",     "20m leg per side", 7165.5, 10.0, 500.0, 38.0, 14},   // see jl_tri[]
};
#define JL_TRI (JL_N_ANT_ALL - 1)                  // the tribander: the last entry
// The tribander, as real ones come out: three legs on one feedpoint, each a resonance of its own
// (in parallel, so the legs off resonance hardly load the one that is on), none quite where it was
// meant to be or quite 50 ohm, plus a shallow bump where the legs couple near 12m. Each leg's
// frequency is a fixed ratio of the 20m leg's, so C / X trims all three together, as cutting the
// whole fan would; the table says where each lands with the 20m leg at its start.
static const struct { const char *band; double ratio, R, Q; } jl_tri[] = {
  {"20m", 1.0,             38.0, 14},              // 14.05 MHz, SWR 1.3: a little low, a good match
  {"15m", 21.45 / 14.05,   80.0, 18},              // 21.45 MHz, SWR 1.6: high in the band
  {"10m", 28.95 / 14.05,  112.0, 22},              // 28.95 MHz, SWR 2.2: high, and not a good match
  {"12m?", 24.60 / 14.05, 230.0,  8},              // 24.60 MHz, SWR about 4.6: coupling, not a leg
};
#define JL_N_TRI ((int)(sizeof jl_tri / sizeof jl_tri[0]))
#define JL_N_ANT_ALL ((int)(sizeof jl_ants / sizeof jl_ants[0]))
#define JL_N_ANT JL_N_ANT_ALL

// Coax loss per 100 ft: a * sqrt(MHz) + b * MHz (dB). RG-8X (foam): 1.1 dB at 10 MHz, 13.5 at 1 GHz.
typedef struct { const char *name; double len_m, vf, a, b; } jl_feed_t;
static const jl_feed_t jl_feeds[] = {
  {"PORT",       0.0,   1.0,   0,     0},
  {"PIGTAIL",    0.30,  0.695, 0.83,  0},          // about a foot of RG-316, SMA to SO-239
  {"RG8X 50FT", 15.24,  0.82,  0.339, 0.00278},
};
#define JL_N_FEED ((int)(sizeof jl_feeds / sizeof jl_feeds[0]))

extern void jds_sd_set_root(const char *dir);
extern void jds_sd_set_present(int on);
static int jds_sd_present = 1;                    // mirrors jds_sdcard.c's
static struct {
  int ant, feed, noise;
  double L, R, Q;               // the antenna as it is now
} W = {0, 2, 0, 260.0, 50.0, 16};

static double jl_dip_mhz(void) { return jl_ants[W.ant].K / (W.L + jl_ants[W.ant].c); }
static double jl_feed_loss_db(double f) {          // one way, dB
  const jl_feed_t *fd = &jl_feeds[W.feed];
  double mhz = f / 1e6;
  return (fd->a * sqrt(mhz) + fd->b * mhz) * (fd->len_m / 0.3048) / 100.0;
}
static double complex jl_antenna(double f) {
  double f0 = jl_dip_mhz() * 1e6;
  double complex z;
  if (W.ant == JL_TRI) {                           // the legs in parallel: admittances add
    double complex y = 0;
    for (int i = 0; i < JL_N_TRI; i++) {
      double fi = f0 * jl_tri[i].ratio, r = i ? jl_tri[i].R : W.R, q = i ? jl_tri[i].Q : W.Q;
      y += 1.0 / (r * (1 + I * q * (f / fi - fi / f)));
    }
    z = 1.0 / y;
  } else z = W.R * (1 + I * W.Q * (f / f0 - f0 / f));
  return (z - 50) / (z + 50);
}
// What the H4 sees at PORT 1: the part at the far end of the feedline
static double complex jl_at_port(int part, double f) {
  double complex g = part == PART_ANTENNA ? jl_antenna(f) : part_gamma(part, f);
  const jl_feed_t *fd = &jl_feeds[W.feed];
  if (fd->len_m > 0) {
    double alpha = jl_feed_loss_db(f) / 8.686;                     // nepers, one way
    double beta = 2 * M_PI * f * fd->len_m / (fd->vf * 299792458.0);
    g *= cexp(-2 * (alpha + I * beta));
  }
  return g;
}
// The H4's own error terms at f, from the raw OPEN, SHORT and LOAD recorded on a real unit
static void jl_h4_terms(double f, double complex *ed, double complex *es, double complex *er) {
  double complex o = h4_reading(1, f), s = h4_reading(3, f), l = h4_reading(5, f);
  double complex a = o - l, b = s - l;
  *ed = l; *es = (a + b) / (a - b); *er = -(1.0 + *es) * b;        // as eterm_calc_es / eterm_calc_er(-1)
}
static double jl_gauss(void) {
  double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = (rand() + 1.0) / (RAND_MAX + 2.0);
  return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}
static double complex jl_raw(int part, double f) {
  double complex g = jl_at_port(part, f), ed, es, er;
  jl_h4_terms(f, &ed, &es, &er);
  double complex m = ed + er * g / (1.0 - es * g);
  if (W.noise) m += 0.0015 * (jl_gauss() + I * jl_gauss());
  return m;
}
// The calibration in use at f, on the line between its points (main.c's cal_interpolate, without
// its harmonic-mode special case), then S11a = S11m' / (Er + Es S11m') as apply_error_term_at()
static double complex jl_correct(double complex m, double f) {
  int n = cal_sweep_points;
  if (n < 2 || cal_frequency1 <= cal_frequency0) return m;
  double pos = (f - cal_frequency0) * (n - 1) / (double)(cal_frequency1 - cal_frequency0);
  if (pos < 0) pos = 0;
  if (pos > n - 1) pos = n - 1;
  int i = (int)pos; if (i > n - 2) i = n - 2;
  double t = pos - i;
  #define JL_T(k) ((cal_data[k][i][0] + t * (cal_data[k][i + 1][0] - cal_data[k][i][0])) + \
                   I * (cal_data[k][i][1] + t * (cal_data[k][i + 1][1] - cal_data[k][i][1])))
  double complex ed = JL_T(JL_ED), es = JL_T(JL_ES), er = JL_T(ETERM_ER);
  #undef JL_T
  double complex d = m - ed;
  return d / (er + es * d);
}
// dt_sim.c's hook: cal = 0 raw, cal = 1 corrected if a calibration is applied
static double complex jl_port1(int part, double f, int cal) {
  double complex m = jl_raw(part, f);
  return cal && (cal_status & CALSTAT_APPLY) ? jl_correct(m, f) : m;
}
// dt_sim.c's hook at cal_done(): Ed, Es, Er from what was measured, as main.c's cal_done()
static void jl_cal_terms(void) {
  int n = cal_sweep_points;
  if (!(cal_status & CALSTAT_LOAD)) for (int i = 0; i < n; i++) { cal_data[JL_ED][i][0] = 0; cal_data[JL_ED][i][1] = 0; }
  for (int i = 0; i < n; i++) {
    double complex ed = cal_data[JL_ED][i][0] + I * cal_data[JL_ED][i][1];
    double complex o = cal_data[CAL_OPEN][i][0] + I * cal_data[CAL_OPEN][i][1];
    double complex s = cal_data[CAL_SHORT][i][0] + I * cal_data[CAL_SHORT][i][1];
    double complex es = 0, er = 1;
    if ((cal_status & CALSTAT_OPEN) && (cal_status & CALSTAT_SHORT)) { es = ((s - ed) + (o - ed)) / ((o - ed) - (s - ed)); er = -(1.0 + es) * (s - ed); }
    else if (cal_status & CALSTAT_OPEN) er = o - ed;
    else if (cal_status & CALSTAT_SHORT) er = -(s - ed);
    cal_data[JL_ES][i][0] = creal(es); cal_data[JL_ES][i][1] = cimag(es);
    cal_data[ETERM_ER][i][0] = creal(er); cal_data[ETERM_ER][i][1] = cimag(er);
  }
  cal_status &= (uint16_t)~(CALSTAT_OPEN | CALSTAT_SHORT);
  cal_status |= CALSTAT_ES | CALSTAT_ER;
}

//------------------------------------------------------------------------------
// Saved between runs: the calibration slots, settings, saved results and the world
//------------------------------------------------------------------------------
static char jl_dir[512] = ".";                    // tools/sim, found from argv[0]
static void jl_path(char *o, size_t n, const char *name) { snprintf(o, n, "%s/%s", jl_dir, name); }
#define JL_STATE_MAGIC 0x4A44534C                  // "JDSL"
static void jl_state_io(int save) {
  char p[600]; jl_path(p, sizeof p, "live_state.bin");
  FILE *f = fopen(p, save ? "wb" : "rb");
  if (!f) return;
  uint32_t magic = JL_STATE_MAGIC, sz = sizeof slots;
  #define JL_IO(x) (save ? fwrite(&(x), sizeof(x), 1, f) : fread(&(x), sizeof(x), 1, f))
  if (save) { JL_IO(magic); JL_IO(sz); }
  else if (!JL_IO(magic) || magic != JL_STATE_MAGIC || !JL_IO(sz) || sz != sizeof slots) { fclose(f); return; }   // another build: start fresh
  JL_IO(slots); JL_IO(slot_used); JL_IO(config); JL_IO(fake_flash); JL_IO(W);
  #undef JL_IO
  fclose(f);
}

//------------------------------------------------------------------------------
// Side panel, drawn with the firmware's own fonts
//------------------------------------------------------------------------------
#define JL_PW 210                                  // panel width (screen pixels at 1x)
#define JL_W (SIM_DW + JL_PW)
static uint8_t jl_panel[SIM_DH][JL_PW][3];
static void jl_text(int x, int y, const dt_font_t *f, const char *s, uint32_t rgb) {
  for (; *s; s++) {
    uint8_t c = (uint8_t)*s;
    if (c < f->first || c > f->last) c = '?';
    const dt_glyph_t *g = &f->g[c - f->first];
    const uint8_t *d = f->bits + g->off;
    for (int i = 0; i < g->w * g->h; i++) {
      int a = (i & 1) ? (d[i >> 1] & 15) : (d[i >> 1] >> 4);
      int px = x + g->xo + i % g->w, py = y + g->yo + i / g->w;
      if (!a || px < 0 || px >= JL_PW || py < 0 || py >= SIM_DH) continue;
      for (int k = 0; k < 3; k++) {
        int fg = (rgb >> (16 - 8 * k)) & 255;
        jl_panel[py][px][k] = (uint8_t)((fg * a + jl_panel[py][px][k] * (15 - a)) / 15);
      }
    }
    x += g->adv;
  }
}
static const char *jl_part_name(int p) {
  switch (p) { case PART_ANTENNA: return "ANTENNA"; case PART_OPEN: return "OPEN"; case PART_SHORT: return "SHORT";
               case PART_LOAD: return "LOAD"; case PART_NOTHING: return "nothing"; case PART_THRU: return "THRU (to PORT 2)"; }
  return "?";
}
static char jl_msg[64];                            // last action, shown at the foot of the panel
static void jl_draw_panel(void) {
  memset(jl_panel, 0, sizeof jl_panel);
  for (int y = 0; y < SIM_DH; y++) for (int x = 0; x < JL_PW; x++) { jl_panel[y][x][0] = 18; jl_panel[y][x][1] = 22; jl_panel[y][x][2] = 30; }
  const dt_font_t *b = &dt_font_smallb, *t = &dt_font_small;
  const uint32_t Y = 0xFFC800, Wt = 0xE8E8E8, G = 0x9AA4B4;
  int x = 10, y = 8, lh = 15; char s[96];
  jl_text(x, y, &dt_font_bodyb, "SIMULATED WORLD", Y); y += 22;
  const jl_ant_t *a = &jl_ants[W.ant];
  jl_text(x, y, b, "Antenna  (Tab: next)", G); y += lh;
  jl_text(x, y, t, a->name, Wt); y += lh;
  snprintf(s, sizeof s, "Length %.1f cm %s", W.L, a->meaning); jl_text(x, y, t, s, Wt); y += lh;
  if (W.ant == JL_TRI) {                           // each leg's dip
    for (int i = 0; i < JL_N_TRI; i++) {
      snprintf(s, sizeof s, "%-4s %.3f MHz  R %.0f", jl_tri[i].band, jl_dip_mhz() * jl_tri[i].ratio, i ? jl_tri[i].R : W.R);
      jl_text(x, y, i < 3 ? b : t, s, i < 3 ? 0x40E070 : G); y += lh;
    }
    y += 3;
  } else {
  snprintf(s, sizeof s, "DIP  %.3f MHz", jl_dip_mhz()); jl_text(x, y, &dt_font_bodyb, s, 0x40E070); y += 18;
  snprintf(s, sizeof s, "R at dip %.1f ohm   Q %.0f", W.R, W.Q); jl_text(x, y, t, s, Wt); y += lh;
  snprintf(s, sizeof s, "model: f = %.1f / (L + %.1f)", a->K, a->c); jl_text(x, y, t, s, G); y += lh + 6;
  }
  jl_text(x, y, b, "Feedline  (F)", G); y += lh;
  const jl_feed_t *fd = &jl_feeds[W.feed];
  if (fd->len_m > 0) snprintf(s, sizeof s, "%s  %.2f m, VF %.2f", fd->name, fd->len_m, fd->vf);
  else snprintf(s, sizeof s, "%s  (nothing between)", fd->name);
  jl_text(x, y, t, s, Wt); y += lh;
  if (fd->len_m > 0) {
    snprintf(s, sizeof s, "loss %.2f dB at the dip, one way", jl_feed_loss_db(jl_dip_mhz() * 1e6));
    jl_text(x, y, t, s, Wt); y += lh;
  }
  y += 6;
  jl_text(x, y, b, "On the end of it", G); y += lh;
  jl_text(x, y, t, jl_part_name(attached), attached == PART_ANTENNA ? Wt : Y); y += lh;
  snprintf(s, sizeof s, "Noise %s    SD card %s", W.noise ? "on" : "off", jds_sd_present ? "in" : "out");
  jl_text(x, y, t, s, Wt); y += lh + 8;
  jl_text(x, y, b, "H4 CONTROLS", Y); y += 18;
  static const char *keys[] = {
    "Mouse: touch the screen",
    "Arrows: jog   Enter: push",
    "Esc: long push (BACK)",
    "F1-F5: soft keys  0-9 . Bksp: keypad",
    "", "SIMULATION KEYS",
    "C / X: cut / add 1 cm",
    "Shift+C / X: 0.2 cm",
    "R / Shift+R: R at dip +5 / -5",
    "Q / Shift+Q: sharper / broader",
    "A O S L N T: antenna, open, short,",
    "     load, nothing, THRU",
    "Z: noise   D: SD card in / out",
    "P: screenshot   Ctrl+Q: quit",
  };
  for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) {
    if (!strcmp(keys[i], "SIMULATION KEYS")) { jl_text(x, y, b, keys[i], Y); y += 18; continue; }
    jl_text(x, y, t, keys[i], Wt); y += keys[i][0] ? lh : 6;
  }
  if (jl_msg[0]) jl_text(x, SIM_DH - 12, t, jl_msg, 0x40E070);
}

//------------------------------------------------------------------------------
// Screenshot: the screen and the panel side by side, as a PNG (no library needed)
//------------------------------------------------------------------------------
static uint32_t jl_crc_tab[256];
static uint32_t jl_crc(uint32_t c, const uint8_t *p, size_t n) {
  if (!jl_crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; jl_crc_tab[i] = v; }
  c = ~c; while (n--) c = jl_crc_tab[(c ^ *p++) & 255] ^ (c >> 8); return ~c;
}
static void jl_be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void jl_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n) {
  uint8_t h[8]; jl_be32(h, n); memcpy(h + 4, type, 4); fwrite(h, 1, 8, f);
  if (n) fwrite(d, 1, n, f);
  uint32_t c = jl_crc(0, (const uint8_t *)type, 4); c = jl_crc(c, d, n);
  jl_be32(h, c); fwrite(h, 1, 4, f);
}
static int jl_png(const char *path, int with_panel) {
  int w = with_panel ? JL_W : SIM_DW, h = SIM_DH, row = 1 + w * 3;
  size_t raw_n = (size_t)row * h;
  uint8_t *raw = malloc(raw_n);
  for (int y = 0; y < h; y++) {
    uint8_t *r = raw + (size_t)y * row; r[0] = 0;
    memcpy(r + 1, fb[y], SIM_DW * 3);
    if (with_panel) memcpy(r + 1 + SIM_DW * 3, jl_panel[y], JL_PW * 3);
  }
  // zlib stream of stored (uncompressed) deflate blocks
  size_t nb = (raw_n + 65534) / 65535, zn = 2 + raw_n + nb * 5 + 4;
  uint8_t *z = malloc(zn), *q = z; *q++ = 0x78; *q++ = 0x01;
  uint32_t s1 = 1, s2 = 0;
  for (size_t i = 0; i < raw_n; i++) { s1 = (s1 + raw[i]) % 65521; s2 = (s2 + s1) % 65521; }
  for (size_t off = 0; off < raw_n; off += 65535) {
    uint16_t n = (uint16_t)(raw_n - off > 65535 ? 65535 : raw_n - off);
    *q++ = off + n >= raw_n; *q++ = n & 255; *q++ = n >> 8; *q++ = ~n & 255; *q++ = (~n >> 8) & 255;
    memcpy(q, raw + off, n); q += n;
  }
  jl_be32(q, (s2 << 16) | s1); q += 4;
  FILE *f = fopen(path, "wb");
  if (!f) { free(raw); free(z); return -1; }
  fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
  uint8_t ih[13]; jl_be32(ih, w); jl_be32(ih + 4, h); ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
  jl_chunk(f, "IHDR", ih, 13); jl_chunk(f, "IDAT", z, (uint32_t)(q - z)); jl_chunk(f, "IEND", NULL, 0);
  fclose(f); free(raw); free(z);
  return 0;
}
static void jl_screenshot(const char *name) {
  char d[600], p[700]; jl_path(d, sizeof d, "out"); mkdir(d, 0777);
  static int n;
  if (name) snprintf(p, sizeof p, "%s/live_%s.png", d, name);
  else {
    do snprintf(p, sizeof p, "%s/live_%03d.png", d, ++n); while (!access(p, F_OK));
  }
  jl_draw_panel();
  if (!jl_png(p, 1)) { printf("screenshot: %s\n", p); snprintf(jl_msg, sizeof jl_msg, "saved %s", strrchr(p, '/') + 1); }
}

//------------------------------------------------------------------------------
// Input: keys and the mouse, as the jog and the touch screen
//------------------------------------------------------------------------------
static void jl_softkey(int pos) {                  // F1 to F5: the keys as they sit, left to right
  dt_build_model();
  int seen = -1, last = -2, x0 = -1;
  for (int px = 0; px <= SIM_DW; px++) {
    int k = px < SIM_DW ? dt_key_at(&M, px) : -1;
    if (k != last) {
      if (last >= 0 && seen == pos) { tap((x0 + px) / 2, DT_KEYS_Y + 16); return; }
      if (k >= 0) { seen++; x0 = px; }
      last = k;
    }
  }
}
static void jl_set_ant(int i) { W.ant = i; W.L = jl_ants[i].L0; W.R = jl_ants[i].R; W.Q = jl_ants[i].Q; }
static int jl_quit;
// One key. sym: an SDL key code; shift: Shift held; ctrl: Ctrl held
static void jl_key(SDL_Keycode sym, int shift, int ctrl) {
  jl_msg[0] = 0;
  if (ctrl && sym == SDLK_q) { jl_quit = 1; if (getenv("JL_TRACE")) fprintf(stderr, "Ctrl+Q\n"); return; }
  if (U.view == V_KEYPAD && ((sym >= SDLK_0 && sym <= SDLK_9) || (sym >= SDLK_KP_1 && sym <= SDLK_KP_0) || sym == SDLK_PERIOD || sym == SDLK_KP_PERIOD || sym == SDLK_BACKSPACE)) {
    char c = sym == SDLK_BACKSPACE ? '<' : sym == SDLK_PERIOD || sym == SDLK_KP_PERIOD ? '.' :
             sym >= SDLK_0 && sym <= SDLK_9 ? (char)sym : sym == SDLK_KP_0 ? '0' : (char)('1' + (sym - SDLK_KP_1));
    dt_kp_press(c); if (U.dirty && U.active) dt_render();
    return;
  }
  double step = shift ? 0.2 : 1.0;
  switch (sym) {
    case SDLK_UP: case SDLK_LEFT:     jog(-1); break;
    case SDLK_DOWN: case SDLK_RIGHT:  jog(1); break;
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: push(); break;
    case SDLK_ESCAPE:                 long_push(); break;
    case SDLK_F1: case SDLK_F2: case SDLK_F3: case SDLK_F4: case SDLK_F5: jl_softkey(sym - SDLK_F1); break;
    case SDLK_PAGEUP:                 jl_softkey(0); break;
    case SDLK_PAGEDOWN:               jl_softkey(4); break;
    case SDLK_TAB:  jl_set_ant((W.ant + (shift ? JL_N_ANT - 1 : 1)) % JL_N_ANT); attached = PART_ANTENNA;
                    snprintf(jl_msg, sizeof jl_msg, "antenna: %s", jl_ants[W.ant].name); break;
    case SDLK_c:    if (W.L - step > 1) W.L -= step; snprintf(jl_msg, sizeof jl_msg, "cut %.1f cm", step); break;
    case SDLK_x:    W.L += step; snprintf(jl_msg, sizeof jl_msg, "added %.1f cm", step); break;
    case SDLK_r:    W.R += shift ? -5 : 5; if (W.R < 5) W.R = 5; break;
    case SDLK_q:    W.Q *= shift ? 0.8 : 1.25; if (W.Q < 2) W.Q = 2; break;
    case SDLK_f:    W.feed = (W.feed + 1) % JL_N_FEED; snprintf(jl_msg, sizeof jl_msg, "feedline: %s", jl_feeds[W.feed].name); break;
    case SDLK_a:    attached = PART_ANTENNA; break;
    case SDLK_o:    attached = PART_OPEN; break;
    case SDLK_s:    attached = PART_SHORT; break;
    case SDLK_l:    attached = PART_LOAD; break;
    case SDLK_n:    attached = PART_NOTHING; break;
    case SDLK_t:    attached = PART_THRU; break;
    case SDLK_z:    W.noise = !W.noise; break;
    case SDLK_d:    jds_sd_present = !jds_sd_present; jds_sd_set_present(jds_sd_present); snprintf(jl_msg, sizeof jl_msg, "SD card %s", jds_sd_present ? "in" : "out"); break;
    case SDLK_p: case SDLK_F12: jl_screenshot(NULL); break;
  }
}
// A touch at a point on the 320 x 480 screen
static void jl_touch(int x, int y) { if (x >= 0 && x < SIM_DW && y >= 0 && y < SIM_DH) tap(x, y); }

//------------------------------------------------------------------------------
// --play: a script of actions, for screenshots and tests without a window.
//   key:NAME[+shift|+ctrl]  (SDL key names: Return, Escape, Up, F1, c, Tab ...)
//   tap:X,Y   sweep[:N]   shot:NAME   ant:N   feed:N   part:open|short|load|antenna|nothing
//------------------------------------------------------------------------------
static void jl_sweep(void) { loop_once(); }
static int jl_play(const char *script) {
  char *s = strdup(script), *save = NULL;
  for (char *tok = strtok_r(s, " ;\n", &save); tok; tok = strtok_r(NULL, " ;\n", &save)) {
    if (!strncmp(tok, "key:", 4)) {
      char name[64]; snprintf(name, sizeof name, "%s", tok + 4);
      int shift = 0, ctrl = 0; char *plus = strchr(name, '+');
      if (plus) { shift = !!strstr(plus, "shift"); ctrl = !!strstr(plus, "ctrl"); *plus = 0; }
      SDL_Keycode k = SDL_GetKeyFromName(name);
      if (k == SDLK_UNKNOWN) { fprintf(stderr, "play: unknown key %s\n", name); free(s); return 1; }
      jl_key(k, shift, ctrl);
    } else if (!strncmp(tok, "tap:", 4)) { int x, y; if (sscanf(tok + 4, "%d,%d", &x, &y) == 2) jl_touch(x, y); }
    else if (!strncmp(tok, "sweep", 5)) { int n = tok[5] == ':' ? atoi(tok + 6) : 1; while (n-- > 0) jl_sweep(); }
    else if (!strncmp(tok, "shot:", 5)) { if (U.dirty && U.active) dt_render(); jl_screenshot(tok + 5); }
    else if (!strncmp(tok, "ant:", 4)) jl_set_ant(atoi(tok + 4) % JL_N_ANT);
    else if (!strncmp(tok, "feed:", 5)) W.feed = atoi(tok + 5) % JL_N_FEED;
    else if (!strncmp(tok, "len:", 4)) W.L = atof(tok + 4);
    else if (!strncmp(tok, "part:", 5)) {
      const char *p = tok + 5;
      attached = !strcmp(p, "open") ? PART_OPEN : !strcmp(p, "short") ? PART_SHORT : !strcmp(p, "load") ? PART_LOAD :
                 !strcmp(p, "nothing") ? PART_NOTHING : !strcmp(p, "thru") ? PART_THRU : PART_ANTENNA;
    } else { fprintf(stderr, "play: unknown action %s\n", tok); free(s); return 1; }
    if (getenv("JL_TRACE")) {                      // JL_TRACE=1: the screen and its keys after each action
      dt_build_model();
      static const char *const jl_views[] = {"FILTER", "CHOKE", "J_SETUP", "J_BATCH", "J_NEW", "J_SUM"};   // past dt_sim.c's names
      int nv = (int)(sizeof view_name / sizeof view_name[0]);
      printf("%-14s -> %-9s keys:", tok, U.view < nv ? view_name[U.view] : U.view - nv < 5 ? jl_views[U.view - nv] : "?");
      for (int i = 0; i < 5; i++) printf(" [%s]", M.keys[i] ? M.keys[i] : "");
      printf("\n");
    }
  }
  free(s);
  return 0;
}

//------------------------------------------------------------------------------
int main(int argc, char **argv) {
  int scale = 2, fresh = 0; const char *script = NULL;
  { const char *sl = strrchr(argv[0], '/');
    if (sl) snprintf(jl_dir, sizeof jl_dir, "%.*s", (int)(sl - argv[0]), argv[0]); }
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--play") && i + 1 < argc) script = argv[++i];
    else if (!strcmp(argv[i], "--fresh")) fresh = 1;      // as a new H4: no saved calibrations
    else { printf("usage: jds_live [--scale 1|2|3] [--fresh] [--play \"actions\"]\n"); return 1; }
  }
  { char p[600]; jl_path(p, sizeof p, "sdcard"); mkdir(p, 0777); jds_sd_set_root(p); }
  srand((unsigned)time(NULL));
  thru_auto_skip = 0;                              // the scripted tests' auto-SKIP of the THRU step: not here
  jds_port1 = jl_port1; jds_cal_terms = jl_cal_terms;
  jl_set_ant(0);
  if (!fresh && !script) jl_state_io(0);
  attached = PART_ANTENNA;
  dt_ui_start(); loop_once();

  if (script) {                                    // no window: run the actions and leave
    int r = jl_play(script);
    return r;
  }

  if (SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
  SDL_Window *win = SDL_CreateWindow("DipStick H4 - JDS live simulator", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                     JL_W * scale, SIM_DH * scale, SDL_WINDOW_RESIZABLE);
  SDL_Renderer *ren = SDL_CreateRenderer(win, -1, 0);
  if (!win || !ren) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
  SDL_RenderSetLogicalSize(ren, JL_W, SIM_DH);     // the mouse arrives in screen pixels at any window size
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
  SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, JL_W, SIM_DH);
  static uint8_t frame[SIM_DH][JL_W][3];
  uint32_t last_sweep = 0, last_tick = SDL_GetTicks();
  while (!jl_quit) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_QUIT) { jl_quit = 1; if (getenv("JL_TRACE")) fprintf(stderr, "window closed\n"); }
      else if (e.type == SDL_KEYDOWN) jl_key(e.key.keysym.sym, !!(e.key.keysym.mod & KMOD_SHIFT), !!(e.key.keysym.mod & KMOD_CTRL));
      else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) jl_touch(e.button.x, e.button.y);
    }
    uint32_t now = SDL_GetTicks();
    sim_now += now - last_tick; last_tick = now;
    if (now - last_sweep >= 150) { last_sweep = now; jl_sweep(); }   // the H4 sweeps about this often on a band
    jl_draw_panel();
    for (int y = 0; y < SIM_DH; y++) { memcpy(frame[y], fb[y], SIM_DW * 3); memcpy(frame[y][SIM_DW], jl_panel[y], JL_PW * 3); }
    SDL_UpdateTexture(tex, NULL, frame, JL_W * 3);
    SDL_RenderClear(ren); SDL_RenderCopy(ren, tex, NULL, NULL); SDL_RenderPresent(ren);
    SDL_Delay(16);
  }
  jl_state_io(1);
  SDL_Quit();
  return 0;
}
