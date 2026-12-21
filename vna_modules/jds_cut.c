/*
 * jds_cut.c - K1KFX fork: the cut calculator on Antenna Check (JDS_CUT).
 *
 * In place of DipStick's "SHORTEN 0.8%", Antenna Check says how much to take off (or add to)
 * each leg: "CUT 1.5 cm". Until a cut has been made on the band it is an estimate from the
 * half-wave rule (a leg is about 7130 / MHz cm, and frequency goes as 1 / length). Tap the
 * line to say what you cut or added: the sweeps after it measure how far the dip moved for
 * that much, and the next suggestion uses what this antenna really does ("learned").
 *
 * Kept in RAM, per band, until the H4 is switched off.
 * Included in dt_ui.c (it uses U, M and DipStick's keypad), after jds_sdcal.c.
 */
#ifdef JDS_CUT

#define JDS_KP_CUT 0xC0                  // U.kp_target: the keypad is typing a cut
#define JDS_LEG_K  7130.0f               // a half-wave dipole's leg: about 7130 / MHz cm

static freq_t dt_kp_value(uint32_t unit);

static struct {
  int8_t band;                           // the band the last cut was made on
  uint8_t pending;                       // a cut was entered: learn from the sweeps after it
  float cut;                             // cm per leg: > 0 cut, < 0 added
  freq_t f0;                             // the dip before it
  float rate[32];                        // MHz per cm of one leg, by band; 0 not learned yet
} K = {.band = -1};

static float jds_rate_est(float mhz) { return mhz * mhz / JDS_LEG_K; }   // d(MHz)/d(cm) of one leg

// cm per leg that moves the dip to target: > 0 cut, < 0 add
static float jds_cut_cm(freq_t dip, freq_t target, bool *learned) {
  float fd = dip / 1e6f, ft = target / 1e6f;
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

static freq_t jds_check_target(void) { return dt_target_freq ? dt_target_freq : get_sweep_frequency(ST_CENTER); }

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
  K.band = dt_band; K.f0 = U.res.f_dip; K.cut = dir * (mm / 10.0f); K.pending = 1;
  dt_go(V_CHECK, 0);
}

#endif // JDS_CUT
