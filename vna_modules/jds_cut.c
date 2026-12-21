/*
 * jds_cut.c - K1KFX fork: the cut calculator on Antenna Check (JDS_CUT).
 *
 * In place of DipStick's "SHORTEN 0.8%", Antenna Check says how much to take off (or add to)
 * each leg: "CUT 1.5 cm". Until a cut has been made on the band it is an estimate from the
 * half-wave rule (a leg is about 7130 / MHz cm, and frequency goes as 1 / length). Tap the
 * line to say what you cut or added: the sweeps after it measure how far the dip moved for
 * that much, and the next suggestion uses what this antenna really does ("learned").
 *
 * The rates are kept per band on the SD card (LOG/RATES.BIN), so they outlast a power-off.
 * Every cut and every SAVE also adds a row to the trim log, LOG/TRIM.CSV (4.7).
 * Included in dt_ui.c (it uses U, M and DipStick's keypad), after jds_sdcal.c.
 */
#ifdef JDS_CUT

#define JDS_KP_CUT 0xC0                  // U.kp_target: the keypad is typing a cut
#define JDS_LEG_K  7130.0f               // a half-wave dipole's leg: about 7130 / MHz cm

static freq_t dt_kp_value(uint32_t unit);

static struct {
  uint8_t init;                          // the rates have been read from the card
  int8_t band;                           // the band the last cut was made on
  uint8_t pending;                       // a cut was entered: learn from the sweeps after it
  float cut;                             // cm per leg: > 0 cut, < 0 added
  freq_t f0;                             // the dip before it
  float rate[32];                        // MHz per cm of one leg, by band; 0 not learned yet
} K = {.band = -1};

//------------------------------------------------------------------------------
// The card: LOG/RATES.BIN (the learned rates) and LOG/TRIM.CSV (the trim log)
//------------------------------------------------------------------------------
static bool jds_dip_usable(void);
static freq_t jds_check_target(void);
static const char jds_rates_name[] = "LOG/RATES.BIN", jds_log_name[] = "LOG/TRIM.CSV";

static void jds_rates_read(void) {
  UINT r = 0;
  K.init = 1;
  if (!jds_mount() || f_open(fs_file, jds_rates_name, FA_READ) != FR_OK) return;
  float t[32];
  if (f_read(fs_file, t, sizeof t, &r) == FR_OK && r == sizeof t) memcpy(K.rate, t, sizeof t);
  f_close(fs_file);
  for (int i = 0; i < 32; i++) if (!(K.rate[i] > 0 && K.rate[i] < 100)) K.rate[i] = 0;   // nothing odd from the card
}
static void jds_rates_write(void) {
  UINT w = 0;
  if (!jds_mount()) return;
  f_mkdir("LOG");
  if (f_open(fs_file, jds_rates_name, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return;
  f_write(fs_file, K.rate, sizeof K.rate, &w);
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

// One row: when, band, setup, view, what happened, and the reading at that moment
static void jds_log(const char *event, float cut) {
  if (dt_band < 0 || !jds_mount()) return;
  static const char head[] = "date,time,band,setup,view,event,cut_cm_per_leg,dip_mhz,swr_at_dip,r_ohm,x_ohm,"
                             "target_mhz,target,swr_at_target,calibration\r\n";
  char b[200], *p = b;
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
  bool ok = jds_dip_usable();
  freq_t tg = jds_check_target();
  if (ok) {
    p = jds_csv_f(p, U.res.f_dip / 1e6f, 4);
    p = jds_csv_f(p, U.res.swr < 99 ? U.res.swr : 99, 2);
    p = jds_csv_f(p, U.res.r, 1);
    p = jds_csv_f(p, U.res.x, 1);
  } else p = dt_cat(p, ",,,,");
  p = jds_csv_f(p, tg / 1e6f, 4);
  p = jds_csv_s(p, dt_target_freq && dt_target_freq == dt_mode_target(dt_band, dt_mode) ? dt_mode_name(dt_mode) : "typed");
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

// Each sweep after a cut: how far the dip has moved for it. A reading far from what any
// wire antenna does (the antenna still down, the dip not moved yet) is not learned from.
static void jds_cut_learn(void) {
  if (!K.pending || K.band != dt_band || dt_band < 0 || dt_band >= 32 || !jds_dip_usable()) return;
  float df = ((float)U.res.f_dip - (float)K.f0) / 1e6f;
  float r = df / K.cut, e = jds_rate_est(U.res.f_dip / 1e6f);
  if (r > e * 0.2f && r < e * 5.0f) K.rate[dt_band] = r;
}


// Tap the CUT line: the keypad, with the suggestion in it
static void jds_cut_open(void) {
  if (!jds_dip_usable() || dt_band < 0) return;
  bool l;
  float cm = jds_cut_cm(U.res.f_dip, jds_check_target(), &l);
  if (cm < 0) cm = -cm;
  if (cm > 999) cm = 999;
  dt_fmt_fixed(U.kp, cm, 1);
  U.kp_err = NULL; U.kp_target = JDS_KP_CUT;
  dt_go(V_KEYPAD, 0);
}

// CUT (dir 1) or ADDED (dir -1) on the keypad
static void jds_cut_enter(int dir) {
  freq_t mm = dt_kp_value(10);
  if (!mm || mm > 2000) { U.kp_err = "From 0.1 to 200 cm"; U.dirty = true; return; }
  if (K.pending) jds_rates_write();               // what the last cut taught, kept on the card
  K.band = dt_band; K.f0 = U.res.f_dip; K.cut = dir * (mm / 10.0f); K.pending = 1;
  jds_log(dir > 0 ? "CUT" : "ADDED", K.cut);
  dt_go(V_CHECK, 0);
}

// SAVE on Antenna Check: a row in the trim log (DipStick keeps its own saved result too)
static void jds_log_save(void) {
  if (K.pending) jds_rates_write();
  jds_log("SAVE", 0);
}

#endif // JDS_CUT
