/*
 * jds_cut.c - K1KFX fork: the cut calculator on Antenna Check (JDS_CUT).
 *
 * In place of DipStick's "SHORTEN 0.8%", Antenna Check says how much to take off (or add to)
 * each leg: "CUT 1.5 cm". Until a cut has been learned on the band it is an estimate from the
 * half-wave rule (a leg is about 7130 / MHz cm, and frequency goes as 1 / length).
 *
 * The flow (K1KFX): measure with the antenna up and SAVE (the "before"); lower it and cut;
 * tap the CUT line and enter what was cut; raise it, measure and SAVE again (the "after").
 * That SAVE carries the cut, and how far the dip moved for it is the learned rate. Nothing
 * is learned while the antenna is down: only SAVEs count.
 *
 * The rates are kept per band on the SD card (LOG/RATES.BIN), so they outlast a power-off.
 * Every cut and every SAVE also adds a row to the trim log, LOG/TRIM.CSV (4.7).
 * Included in dt_ui.c (it uses U, M and DipStick's keypad), after jds_sdcal.c.
 */
#ifdef JDS_CUT

#define JDS_KP_CUT 0xC0                  // U.kp_target: the keypad is typing a cut
#define JDS_KP_SAVE 0xC1                 // U.kp_target: SAVE is asking what was cut since the last SAVE
#define JDS_LEG_K  7130.0f               // a half-wave dipole's leg: about 7130 / MHz cm

static freq_t dt_kp_value(uint32_t unit);

static struct {
  uint8_t init;                          // the rates have been read from the card
  int8_t sv_band;                        // the band of the last SAVE (dip or not), or -1
  uint8_t pending;                       // a cut entered since that SAVE: the next SAVE is its "after"
  float cut;                             // cm per leg since that SAVE: > 0 cut, < 0 added
  freq_t sv_dip;                         // the dip at that SAVE: the "before" (0: none usable)
  float sv_sugg;                         // the cut suggested then: what SAVE offers next time
  float rate[32];                        // MHz per cm of one leg, by band; 0 not learned yet
} K = {.sv_band = -1};

//------------------------------------------------------------------------------
// The card: LOG/RATES.BIN (the learned rates) and LOG/TRIM.CSV (the trim log)
//------------------------------------------------------------------------------
static bool jds_dip_usable(void);
static freq_t jds_check_target(void);
static const char jds_rates_name[] = "LOG/RATES.BIN", jds_log_name[] = "LOG/TRIM.CSV";

// Cuts are typed and shown in cm or inches (UNITS on the cut keypad); kept on the card, after
// the rates. Inside, everything stays in cm.
static uint8_t jds_in;                                 // 1: inches
#define JDS_U(cm)   ((cm) / (jds_in ? 2.54f : 1.0f))  // cm to the unit shown
#define JDS_UNAME   (jds_in ? "in" : "cm")

static float jds_rate_est(float mhz);
static bool jds_rate_sane(int b, float r) {          // inside what a wire antenna on band b can do
  if (b < 0 || b >= 32 || b >= DT_BAND_COUNT) return false;
  float e = jds_rate_est((dt_bands[b].lo / 2 + dt_bands[b].hi / 2) / 1e6f);
  return r > e / 3.0f && r < e * 3.0f;
}
// The card's rates, for the bands not learned since power-on (none, the first time). Mounts:
// call it only where the card may be used (a cut, SAVE, the first look at a cut number).
static void jds_rates_merge(void) {
  UINT r = 0;
  float t[32];
  if (!jds_mount() || f_open(fs_file, jds_rates_name, FA_READ) != FR_OK) return;
  bool ok = f_read(fs_file, t, sizeof t, &r) == FR_OK && r == sizeof t;
  uint8_t u = 0;
  if (ok && K.init == 1 && f_read(fs_file, &u, 1, &r) == FR_OK && r == 1) jds_in = u == 1;   // the first read only
  f_close(fs_file);
  if (ok) for (int i = 0; i < 32; i++) if (K.rate[i] == 0 && jds_rate_sane(i, t[i])) K.rate[i] = t[i];
}
static void jds_rates_read(void) { K.init = 1; jds_rates_merge(); K.init = 2; }
static void jds_rates_write(void) {               // (review) merges first: a start without the card loses nothing on it
  UINT w = 0;
  jds_rates_merge();
  if (!jds_mount()) return;
  f_mkdir("LOG");
  if (f_open(fs_file, jds_rates_name, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return;
  f_write(fs_file, K.rate, sizeof K.rate, &w);
  f_write(fs_file, &jds_in, 1, &w);
  f_close(fs_file);
}

#ifdef PROPERTIES_MAGIC
static DWORD jds_now(void) { return get_fattime(); }   // the H4's clock (FatFs dates files with it too)
#else
static DWORD jds_now(void) { return (DWORD)(46u << 25 | 12u << 21 | 21u << 16 | 9u << 11); }   // the simulator: 2026-12-21 09:00
#endif
static char *jds_2(char *p, unsigned v) { *p++ = (char)('0' + v / 10 % 10); *p++ = (char)('0' + v % 10); return p; }
static char *jds_csv_f(char *p, float v, int dec) { if (v < 0) { *p++ = '-'; v = -v; } p = dt_fmt_fixed(p, v, dec); *p++ = ','; return p; }
static char *jds_csv_s(char *p, const char *s) { while (*s) { *p++ = *s == ',' ? ' ' : *s; s++; } *p++ = ','; return p; }

// The last SAVEs since power-on, each with the cut before it, for the trim summary (the
// card's log keeps them all)
#define JDS_HN 12
typedef struct { uint8_t band, ok; uint16_t hm; float cut, rate; freq_t dip; uint16_t sd, st; } jds_hist_t;
static jds_hist_t jds_hist[JDS_HN];
static uint8_t jds_hist_n;                         // entries written, ever (the ring keeps the last JDS_HN)
static uint16_t jds_swr100(float s) { return s < 99 ? (uint16_t)(s * 100 + 0.5f) : 9900; }

static void jds_hist_add(float cut, float rate, DWORD t) {
  jds_hist_t *h = &jds_hist[jds_hist_n++ % JDS_HN];
  h->band = (uint8_t)dt_band; h->cut = cut; h->rate = rate; h->hm = (uint16_t)(t >> 5 & 0x7FF);
  h->ok = jds_dip_usable();
  h->dip = h->ok ? U.res.f_dip : 0; h->sd = h->ok ? jds_swr100(U.res.swr) : 0; h->st = 0;
  if (h->ok) { float s, r, x; dt_at_freq(jds_check_target(), &s, &r, &x); h->st = jds_swr100(s); }
}

// One row per SAVE: when, band, setup, view, the cut since the last SAVE, what it taught, and
// the reading
static void jds_log(const char *event, float cut, float rate) {
  if (dt_band < 0) return;
  jds_hist_add(cut, rate, jds_now());
  if (!jds_mount()) return;
  static const char head[] = "date,time,band,setup,view,event,cut_cm_per_leg,learned_khz_per_cm,dip_mhz,swr_at_dip,"
                             "r_ohm,x_ohm,target_mhz,target,swr_at_target,calibration\r\n";
  static char b[200];                              // (review) static: off the UI thread's stack
  char *p = b;
  FILINFO fi;
  UINT w;
  f_mkdir("LOG");
  bool fresh = f_stat(jds_log_name, &fi) != FR_OK;
  DWORD t = jds_now();
  p = dt_fmt_uint(p, (t >> 25) + 1980); *p++ = '-'; p = jds_2(p, t >> 21 & 15); *p++ = '-'; p = jds_2(p, t >> 16 & 31); *p++ = ',';
  p = jds_2(p, t >> 11 & 31); *p++ = ':'; p = jds_2(p, t >> 5 & 63); *p++ = ',';
  p = jds_csv_s(p, dt_bands[dt_band].name);
  p = jds_csv_s(p, jds_setup_name());
  p = jds_csv_s(p, jds_zoom ? "BAND" : "WIDE");
  p = jds_csv_s(p, event);
  if (cut != 0) p = jds_csv_f(p, cut, 1); else *p++ = ',';
  if (rate != 0) p = jds_csv_f(p, rate * 1000, 1); else *p++ = ',';
  bool ok = jds_dip_usable();
  freq_t tg = jds_check_target();
  if (ok) {
    p = jds_csv_f(p, U.res.f_dip / 1e6f, 4);
    p = jds_csv_f(p, U.res.swr < 99 ? U.res.swr : 99, 2);
    p = jds_csv_f(p, U.res.r, 1);
    p = jds_csv_f(p, U.res.x, 1);
  } else p = dt_cat(p, ",,,,");
  p = jds_csv_f(p, tg / 1e6f, 4);
  p = jds_csv_s(p, !dt_target_freq ? "center"
                 : dt_target_freq == dt_mode_target(dt_band, dt_mode) ? dt_mode_name(dt_mode) : "typed");   // (review)
  if (ok) { float s, r, x; dt_at_freq(tg, &s, &r, &x); p = jds_csv_f(p, s < 99 ? s : 99, 2); } else *p++ = ',';
  bool rough = !dt_cal_ok() || cal_frequency0 != frequency0 || cal_frequency1 != frequency1;
  p = dt_cat(p, !dt_cal_ok() ? "none" : rough ? "rough" : "own");
  *p++ = '\r'; *p++ = '\n';
  if (f_open(fs_file, jds_log_name, FA_OPEN_APPEND | FA_WRITE) != FR_OK) return;
  if (fresh) f_write(fs_file, head, sizeof head - 1, &w);
  f_write(fs_file, b, (UINT)(p - b), &w);
  f_close(fs_file);
}

static freq_t jds_check_target(void) { return dt_target_freq ? dt_target_freq : get_sweep_frequency(ST_CENTER); }
static float jds_rate_est(float mhz) { return mhz * mhz / JDS_LEG_K; }   // d(MHz)/d(cm) of one leg

// cm per leg that moves the dip to target: > 0 cut, < 0 add
static float jds_cut_cm(freq_t dip, freq_t target, bool *learned) {
  float fd = dip / 1e6f, ft = target / 1e6f;
  if (!K.init) jds_rates_read();
  float r = dt_band >= 0 && dt_band < 32 ? K.rate[dt_band] : 0;
  *learned = r > 0;
  if (r > 0) return (ft - fd) / r;
  return JDS_LEG_K / fd - JDS_LEG_K / ft;          // the leg as the half-wave rule has it, scaled
}

// A dip worth working from: a match inside the sweep
static bool jds_dip_usable(void) {
  return U.have && (U.res.flags & DTM_VALID) &&
         !(U.res.flags & (DTM_OPEN | DTM_FLAT | DTM_DIP_BELOW | DTM_DIP_ABOVE));
}

// The cut keypad (AMOUNT CHANGED): starts at 0, in the unit shown. Its value in cm per leg, 0
// for none, or -1 if out of range (then it says so).
static float jds_kp_cm(void) {
  freq_t v = dt_kp_value(10);                      // tenths of the unit
  if (v > (jds_in ? 787u : 2000u)) { U.kp_err = jds_in ? "Up to 78 inches" : "Up to 200 cm"; U.dirty = true; return -1; }
  return v / 10.0f * (jds_in ? 2.54f : 1.0f);
}
// The dip's move since the last SAVE against what was entered: 1 it went up (as a cut does)
// though ADDED was entered, 2 down though CUT was, 3 the right way but over 3x more or less than
// that amount should move it (a mis-typed amount), 0 fine (or too small to tell, or no "before")
static uint8_t jds_ww, jds_ww_ok;                  // the warning shown; pressed again to keep it
static int jds_wrong_way(float cut) {
  if (cut == 0 || !jds_dip_usable() || K.sv_band != dt_band || !K.sv_dip) return 0;
  float df = ((float)U.res.f_dip - (float)K.sv_dip) / 1e6f;
  float step = sweep_points > 1 ? (float)(frequency1 - frequency0) / (sweep_points - 1) / 1e6f : 0;
  if ((df < 0 ? -df : df) < 3 * step) return 0;
  if (cut < 0 && df > 0) return 1;
  if (cut > 0 && df < 0) return 2;
  return jds_rate_sane(dt_band, df / cut) ? 0 : 3;
}
static const char *jds_ww_msg(int ww) {
  return ww == 1 ? "Dip went UP, as a cut does" : ww == 2 ? "Dip went DOWN, as adding does"
       : "Dip moved far more or less than that";
}

static void jds_kp_open(uint8_t target) {
  if (!K.init) jds_rates_read();                   // the unit, from the card
  strcpy(U.kp, "0");
  U.kp_err = NULL; U.kp_target = target; jds_ww = jds_ww_ok = 0;
  dt_go(V_KEYPAD, 0);
}
static void jds_units(void) { jds_in ^= 1; jds_rates_write(); U.dirty = true; }

// Tap the CUT line: what was cut, entered while the antenna is down (then SAVE doesn't ask).
// Works with no dip once a SAVE on this band is there to be the "before".
static void jds_cut_open(void) {
  if (dt_band < 0) return;
  if (!jds_dip_usable() && K.sv_band != dt_band) return;
  jds_kp_open(JDS_KP_CUT);
}

// CUT (dir 1) or ADDED (dir -1) on that keypad: the cut since the last SAVE (typing it again
// replaces it; 0 clears it)
static void jds_cut_enter(int dir) {
  if (K.sv_band != dt_band) { U.kp_err = "SAVE first, antenna up: the before"; U.dirty = true; return; }
  float cm = jds_kp_cm();
  if (cm < 0) return;
  K.cut = dir * cm; K.pending = cm > 0;
  dt_go(V_CHECK, 0);
}

// SAVE on Antenna Check (DipStick keeps its own saved result too). With a cut entered since
// the last SAVE, this is its "after": the dip's move for it is learned. Then this SAVE is the
// next cut's "before".
static void jds_log_save(void) {
  bool live = jds_dip_usable(), after = K.pending && K.sv_band == dt_band && K.sv_dip && live;
  float rate = 0, cut = after ? K.cut : 0;
  if (after) {
    float df = ((float)U.res.f_dip - (float)K.sv_dip) / 1e6f, r = df / K.cut;
    float step = sweep_points > 1 ? (float)(frequency1 - frequency0) / (sweep_points - 1) / 1e6f : 0;
    // under 0.5 cm or three sweep steps the move is mostly noise; far off a wire antenna's: not learned
    if ((K.cut < 0 ? -K.cut : K.cut) >= 0.5f && (df < 0 ? -df : df) >= 3 * step && jds_rate_sane(dt_band, r)) {
      if (!K.init) jds_rates_read();
      // Blended with what was learned before, so one odd SAVE (a mis-typed cut, a bent leg)
      // can't swing the next suggestion: half and half, a quarter if it is far from the rest
      float o = K.rate[dt_band], w = 0.5f;
      if (o <= 0) o = jds_rate_est((dt_bands[dt_band].lo / 2 + dt_bands[dt_band].hi / 2) / 1e6f);  // the first: against the estimate
      if (o > 0 && (r > o * 1.5f || r < o / 1.5f)) w = 0.25f;
      K.rate[dt_band] = o + w * (r - o);
      rate = r;                                    // the log and summary show this SAVE's own
      jds_rates_write();
    }
  }
  jds_log("SAVE", cut, rate);
  if (dt_band >= 0) {                              // every SAVE is the next one's "before"; with no
    bool l;                                         // usable dip the cut is still asked and logged, not learned
    K.sv_band = dt_band; K.pending = 0; K.cut = 0;
    K.sv_dip = live ? U.res.f_dip : 0;
    K.sv_sugg = live ? jds_cut_cm(U.res.f_dip, jds_check_target(), &l) : 0;
  }
}

// SAVE on Antenna Check. After an earlier SAVE on the band, with no cut entered since, it
// asks first: what was cut since then (NONE if nothing). Then it saves and stays on the
// curve, the chart's unit line saying "SAVED #n" until the next key or tap.
static uint16_t jds_saved_no;
static int dt_saved_add(void);
static void jds_save_finish(void) {
  jds_log_save();
  int i = dt_saved_add();
  jds_saved_no = i >= 0 ? DT_SAVED_AREA[i].seq : 0;
  U.del_armed = 0;
  dt_go(V_CHECK, 0);
}
// SAVE with the dip off an edge of the view first slides the view that way, a quarter at a
// time and as far as the calibration reaches, until the dip is in it; then saves as usual.
// Any key or tap stops it. If the dip can't be reached it saves without one.
static int8_t jds_hunt;                            // -1 sliding down, 1 up, 0 not
static uint8_t jds_hunt_n;
static int jds_dip_side(void) {
  if (!U.have || !(U.res.flags & DTM_VALID)) return 0;
  return U.res.flags & DTM_DIP_BELOW ? -1 : U.res.flags & DTM_DIP_ABOVE ? 1 : 0;
}
static bool jds_hunt_slide(void) {                 // false: the calibration's edge, no further
  freq_t f0 = frequency0;
  jds_pan(jds_hunt);
  return frequency0 != f0;
}
static void jds_save(void);
static void jds_hunt_step(void) {                  // after each sweep while hunting
  if (!jds_hunt) return;
  if (U.view != V_CHECK) { jds_hunt = 0; return; }
  if (jds_dip_side() == jds_hunt && ++jds_hunt_n < 40 && jds_hunt_slide()) return;
  jds_hunt = 2;                                   // done: save what is there now (2: don't hunt again)
  jds_save();
}
static void jds_save(void) {
  if (jds_hunt == 2) jds_hunt = 0;                 // the hunt's own SAVE
  else if (dt_band >= 0 && jds_dip_side()) {
    jds_hunt = (int8_t)jds_dip_side(); jds_hunt_n = 0;
    if (jds_hunt_slide()) { U.dirty = true; return; }
    jds_hunt = 0;                                  // at the calibration's edge already
  }
  if (dt_band >= 0 && K.sv_band == dt_band) {      // asked after every SAVE but the band's first
    if (!K.pending) { jds_kp_open(JDS_KP_SAVE); return; }
    int ww = jds_wrong_way(K.cut);                 // entered while down, and the dip went the other way: ask
    if (ww) {
      jds_kp_open(JDS_KP_SAVE);
      float c = JDS_U(K.cut < 0 ? -K.cut : K.cut);
      *dt_fmt_fixed(U.kp, c, 1) = 0;
      jds_ww = (uint8_t)ww; jds_ww_ok = 1;         // already said: the same key keeps it
      U.kp_err = jds_ww_msg(ww);
      return;
    }
  }
  jds_save_finish();
}
static void jds_save_key(int k) {                  // the asking keypad: 1 UNITS, 2 ADDED, 3 CUT (0: nothing changed)
  if (k == 1) { jds_units(); return; }
  float cm = jds_kp_cm();
  if (cm < 0) return;
  float cut = (k == 3 ? 1 : -1) * cm;
  int ww = jds_wrong_way(cut);
  if (ww && !(jds_ww_ok && jds_ww == ww)) {        // first time: say so; the same key again keeps it
    jds_ww = (uint8_t)ww; jds_ww_ok = 1;
    U.kp_err = jds_ww_msg(ww);
    U.dirty = true;
    return;
  }
  K.cut = cut; K.pending = cm > 0;                 // kept against the dip: not learned (the rate is negative)
  jds_save_finish();
}

//------------------------------------------------------------------------------
// Trim summary: everything about this band's trimming on one screen, for a photo to
// analyse elsewhere (Saved Results, SUMMARY)
//------------------------------------------------------------------------------
static char jds_sb[1100];
static char *jds_sp;
static void jds_line(const char *s) { if (M.sum_n < 28) M.sum[M.sum_n++] = s; }
static char *jds_put(const char *s) { while (*s && jds_sp < jds_sb + sizeof jds_sb - 2) *jds_sp++ = *s++; *jds_sp = 0; return jds_sp; }
static char *jds_num(float v, int dec) {
  char t[16], *p = t;
  if (v < 0) { *p++ = '-'; v = -v; }
  *dt_fmt_fixed(p, v, dec) = 0;
  return jds_put(t);
}
static const char *jds_begin(void) { return jds_sp; }
static void jds_end(const char *start) { jds_sp++; jds_line(start); }   // close the line, keep its start

static void jds_sum_model(void) {
  M.screen = DT_SCR_JDS_SUM; M.title = "TRIM SUMMARY"; M.cal = dt_cal_state();
  M.band = dt_band >= 0 ? dt_bands[dt_band].name : NULL;
  jds_sp = jds_sb; jds_sb[0] = 0;
  const char *l;
  int b = dt_band;
  if (b < 0) { jds_line("No band chosen."); dt_set_keys("BACK", "SAVED", NULL, NULL); return; }
  freq_t tg = jds_check_target();
  bool rough = !dt_cal_ok() || cal_frequency0 != frequency0 || cal_frequency1 != frequency1;

  l = jds_begin(); jds_put("#"); jds_put(dt_bands[b].name); jds_put("  "); jds_put(jds_setup_name());
  jds_put(jds_zoom ? "  BAND view" : "  WIDE view"); jds_end(l);
  l = jds_begin(); jds_put("Band "); jds_num(dt_band_lo(b) / 1e6f, 3); jds_put(" to "); jds_num(dt_band_hi(b) / 1e6f, 3);
  jds_put(" MHz"); jds_end(l);
  l = jds_begin(); jds_put("Sweep "); jds_num(frequency0 / 1e6f, 3); jds_put(" to "); jds_num(frequency1 / 1e6f, 3);
  jds_put(", "); jds_put(dt_cal_ok() ? (rough ? "cal rough" : "cal own") : "NO CAL"); jds_end(l);
  l = jds_begin(); jds_put("Target "); jds_num(tg / 1e6f, 4); jds_put(" MHz, ");
  jds_put(!dt_target_freq ? "center" : dt_target_freq == dt_mode_target(b, dt_mode) ? dt_mode_name(dt_mode) : "typed"); jds_end(l);

  l = jds_begin(); jds_put("#NOW"); jds_end(l);
  if (jds_dip_usable()) {
    float s, r, x, slo, shi;
    dt_at_freq(tg, &s, &r, &x);
    l = jds_begin(); jds_put("Dip "); jds_num(U.res.f_dip / 1e6f, 4); jds_put(" MHz, SWR "); jds_num(U.res.swr < 99 ? U.res.swr : 99, 2); jds_end(l);
    l = jds_begin(); jds_put("At dip R "); jds_num(U.res.r, 1); jds_put(", X "); jds_num(U.res.x, 1); jds_put(" ohm"); jds_end(l);
    l = jds_begin(); jds_put("At target SWR "); jds_num(s < 99 ? s : 99, 2); jds_put(", R "); jds_num(r, 1); jds_put(", X "); jds_num(x, 1); jds_end(l);
    dt_at_freq(dt_band_lo(b), &slo, &r, &x); dt_at_freq(dt_band_hi(b), &shi, &r, &x);
    l = jds_begin(); jds_put("Band edges SWR "); jds_num(slo < 99 ? slo : 99, 2); jds_put(" / "); jds_num(shi < 99 ? shi : 99, 2); jds_end(l);
    bool lr; float cm = jds_cut_cm(U.res.f_dip, tg, &lr);
    l = jds_begin(); jds_put(cm >= 0 ? "Suggest CUT " : "Suggest ADD "); jds_num(JDS_U(cm < 0 ? -cm : cm), 1);
    jds_put(" "); jds_put(JDS_UNAME); jds_put("/leg, ");
    if (lr) { jds_put("rate "); jds_num(K.rate[b] * 1000 * (jds_in ? 2.54f : 1.0f), 1); jds_put(" kHz/"); jds_put(JDS_UNAME); }
    else { jds_put("estimate"); }
    jds_end(l);
  } else { l = jds_begin(); jds_put("No dip in this sweep"); jds_end(l); }

  if (K.pending && K.sv_band == b) {
    l = jds_begin(); jds_put(K.cut > 0 ? "Entered: CUT " : "Entered: ADDED "); jds_num(JDS_U(K.cut < 0 ? -K.cut : K.cut), 1);
    jds_put(" "); jds_put(JDS_UNAME); jds_put("/leg, not SAVEd yet"); jds_end(l);
  }

  l = jds_begin(); jds_put("#SAVES, "); jds_put(dt_bands[b].name); jds_put(" (leg "); jds_put(JDS_UNAME); jds_put(": - cut, + added)"); jds_end(l);
  l = jds_begin(); jds_put("time\tleg "); jds_put(JDS_UNAME); jds_put("\tdip MHz\tSWR dip\tSWR tgt\tkHz/"); jds_put(JDS_UNAME); jds_end(l);
  int n = jds_hist_n < JDS_HN ? jds_hist_n : JDS_HN, rows = 0;
  for (int i = 0; i < n; i++) {
    jds_hist_t *h = &jds_hist[(jds_hist_n - n + i) % JDS_HN];
    if (h->band != b) continue;
    rows++;
    l = jds_begin();
    char t[6] = {(char)('0' + (h->hm >> 6) / 10), (char)('0' + (h->hm >> 6) % 10), ':',
                 (char)('0' + (h->hm & 63) / 10), (char)('0' + (h->hm & 63) % 10), 0};
    jds_put(t); jds_put("\t");
    if (h->cut == 0) jds_put("-"); else { jds_put(h->cut > 0 ? "-" : "+"); jds_num(JDS_U(h->cut < 0 ? -h->cut : h->cut), 1); }
    jds_put("\t");
    if (h->ok) {
      jds_num(h->dip / 1e6f, 4); jds_put("\t"); jds_num(h->sd / 100.0f, 2); jds_put("\t"); jds_num(h->st / 100.0f, 2);
      jds_put("\t"); if (h->rate != 0) jds_num(h->rate * 1000 * (jds_in ? 2.54f : 1.0f), 1); else jds_put("-");
    }
    else jds_put("no dip");
    jds_end(l);
  }
  if (!rows) { l = jds_begin(); jds_put("None yet: SAVE, cut, enter it, SAVE"); jds_end(l); }
  dt_set_keys("BACK", "SAVED", NULL, NULL);       // BACK: the curve (Antenna Check); SAVED: the list
}

#endif // JDS_CUT
