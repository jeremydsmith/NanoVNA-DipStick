// JDS: calibrations on the SD card, by band and setup, and BATCH CALIBRATE
// (JDS-PLAN.md 4.1 to 4.3). Included by dt_ui.c, after its state (U, M).
//
// A setup is what sits between the H4 and the antenna: PORT, a pigtail, or a
// cable such as RG-8X 50'. Each is a folder on the card, CAL/<setup>/, holding
// one calibration per band, CAL/<setup>/<band>.cal. A file is the record
// DipStick's own flash slots and SD backup hold (properties_t, with its magic
// number and checksum), so it is checked the same way when it is read back.
// The setup in use is named in CAL/SETUP.TXT. "Built-in" is DipStick's own
// calibrations in flash, exactly as before.
//
// BATCH CALIBRATE runs DipStick's own calibration steps (V_CAL_STEP, its wrong-
// part checks included) over several bands at once: OPEN on every band, then
// SHORT on every band, then LOAD. Between the passes each band's OPEN and
// SHORT readings wait on the card (CAL/_BATCH.TMP): RAM holds one band.
#ifdef JDS_SETUPS

#ifndef NANOVNA_F303                 // the live simulator: FatFs over a folder (tools/sim/jds_sdcard.c)
#define NANOVNA_F303
#include "../FatFs/ff.h"
#undef NANOVNA_F303
static FATFS jds_fs;
static FIL jds_fil;
#define fs_volume (&jds_fs)
#define fs_file   (&jds_fil)
#endif

// DipStick functions defined further down dt_ui.c
static void dt_go(uint8_t view, uint8_t sel);
static void dt_back(void);
static void dt_render(void);
static void dt_set_keys(const char *a, const char *b, const char *c, const char *d);
static void dt_view_range(int b, freq_t *lo, freq_t *hi);
static uint8_t dt_cal_check(uint8_t step);
static void dt_move(int dir);
static void dt_select(void);

#define JDS_SETUP_MAX 8
#define JDS_NAME_LEN  16
#define JDS_CAL_BATCH 0xB0           // U.cal_range while V_CAL_STEP runs a batch
#define JDS_PTS_BYTES (SWEEP_POINTS_MAX * 2 * sizeof(float))   // one reading, one band
static const char jds_tmp_name[] = "CAL/_BATCH.TMP";

// The bands K1KFX calibrates, in dt_bands[] order: 40m to 10m, 2m, 70cm, GMRS/FRS
static const uint8_t jds_bands[] = {3, 4, 5, 6, 7, 8, 9, 11, 13, 22};
#define JDS_NB ((int)sizeof jds_bands)

// BATCH CALIBRATE ticks these groups, not single bands (jds_bands[] bits)
static const struct { const char *name; uint16_t mask; } jds_bgroups[] = {
  {"HF  40m" "\x83" "10m", 0x07F}, {"VHF  2m", 0x080}, {"UHF  70cm", 0x100}, {"GMRS/FRS", 0x200},
};
#define JDS_NG ((int)(sizeof jds_bgroups / sizeof jds_bgroups[0]))

// ZOOM on Antenna Check: 0 WIDE (find the dip), 1 BAND (the last trims). See jds_sdcal.h.
uint8_t jds_zoom;

// A calibration file of a setup ("item"): a jds_bands[] entry, alone for its BAND view
// ("20m.cal"), or with JDS_W for its WIDE view ("2m-W.cal"). HF bands share one WIDE
// calibration from 6.0 MHz (under 40m's wide start) to 10m's wide end ("HF-W.cal"): 201 points
// 126 kHz apart, which the sweep interpolates between; through 50 ft of RG-8X the phase turns
// about 5 degrees from point to point, so the error is negligible. On 2m and up it would
// turn 80 degrees, so each of those bands has its own WIDE calibration.
#define JDS_W   0x10
#define JDS_HFW 0x1F
#define JDS_NI  (JDS_NB + 4)                // items in a batch, at most: every band, HF-W, three -W
#define JDS_HFW_LO 6000000u                 // HF-W starts here, under 40m's WIDE view, so < has room on 40m too
static bool jds_hf(int b) { return dt_band_hi(b) < 50000000u; }
static int jds_item_of(int b) {             // b's file for the view ZOOM is on, or -1
  for (int i = 0; i < JDS_NB; i++)
    if (jds_bands[i] == b) return jds_zoom ? i : jds_hf(b) ? JDS_HFW : (i | JDS_W);
  return -1;
}
static void jds_item_range(int it, freq_t *lo, freq_t *hi) {
  uint8_t z = jds_zoom;
  jds_zoom = !(it & JDS_W);
  if (it == JDS_HFW) {
    freq_t a, b;
    *lo = (freq_t)-1; *hi = 0;
    for (int i = 0; i < JDS_NB; i++) if (jds_hf(jds_bands[i])) {
      dt_view_range(jds_bands[i], &a, &b);
      if (a < *lo) *lo = a;
      if (b > *hi) *hi = b;
    }
    if (*lo > JDS_HFW_LO) *lo = JDS_HFW_LO;
  } else dt_view_range(jds_bands[it & 0x0F], lo, hi);
  jds_zoom = z;
}

// Names offered for a new setup; the length in feet goes after the cable
static const char *const jds_cables[] = {"PORT", "PIGTAIL", "RG-8X", "RG-8", "RG-58", "RG-213", "LMR-400", "KMR-400", "LMR-240"};
#define JDS_NCABLES ((int)(sizeof jds_cables / sizeof jds_cables[0]))
static const uint8_t jds_feet[] = {0, 3, 6, 10, 15, 20, 25, 30, 40, 50, 60, 75, 100, 125, 150, 200};
#define JDS_NFEET ((int)sizeof jds_feet)

static struct {
  uint8_t init;                      // the card has been read once
  uint8_t cur;                       // 0 built-in, else name[cur - 1]
  uint8_t n;                         // setups found on the card
  char name[JDS_SETUP_MAX][JDS_NAME_LEN];
  uint32_t have, havew;              // bands with a BAND / a WIDE file for the setup in use, one bit each
  // BATCH CALIBRATE
  uint16_t pick;                     // the bands ticked, one bit per jds_bands[] entry
  uint8_t cnt, pos, step;            // bands in this batch, the one being measured, its pass
  uint8_t item[JDS_NI];              // the files this batch makes
  uint8_t saved, done, err;          // files written; the batch finished; the card failed
  uint8_t ret;                       // where the setup list returns to
  // new setup
  uint8_t nc, nf;                    // cable and length chosen
  char title[24];                    // the calibration step's title
  char note[96];
} J = {.pick = 0x7F};               // 40m to 10m

static bool jds_mount(void) { return f_mount(fs_volume, "", 1) == FR_OK; }

// "CAL/<setup>/<band>.cal", "<band>-W.cal" or "HF-W.cal" ('/' in a band's name would be a folder: "GMRS-FRS")
static void jds_path(char *p, int it) {
  p = dt_cat(p, "CAL/");
  p = dt_cat(p, J.name[J.cur - 1]);
  *p++ = '/';
  if (it == JDS_HFW) p = dt_cat(p, "HF");
  else for (const char *s = dt_bands[jds_bands[it & 0x0F]].name; *s; s++) *p++ = *s == '/' ? '-' : *s;
  if (it & JDS_W) p = dt_cat(p, "-W");
  dt_cat(p, ".cal");
}

//------------------------------------------------------------------------------
// One calibration record: DipStick's properties_t, as caldata_save() seals it
//------------------------------------------------------------------------------
#ifdef PROPERTIES_MAGIC               // the H4: current_props is the record
#define JDS_REC      ((void *)&current_props)
#define JDS_REC_F0   current_props._cal_frequency0
#define JDS_REC_F1   current_props._cal_frequency1
#define JDS_REC_SIZE sizeof(properties_t)
static void jds_rec_seal(void) {
  current_props.magic = PROPERTIES_MAGIC;
  current_props.checksum = dt_old_checksum((const uint32_t *)&current_props, sizeof(properties_t) - 4);
}
static bool jds_rec_ok(void) {       // the same checks as DipStick's dt_sd_restore()
  return current_props.magic == PROPERTIES_MAGIC &&
         dt_old_checksum((const uint32_t *)&current_props, sizeof(properties_t) - 4) == current_props.checksum &&
         (current_props._cal_status & CALSTAT_APPLY) && current_props._cal_sweep_points >= 2 &&
         current_props._cal_sweep_points <= SWEEP_POINTS_MAX;
}
static void jds_rec_apply(void) {}   // read straight into current_props; dt_select_band() sets the sweep
void jds_default_properties(void);   // main.c
static void jds_rec_reset(void) { jds_default_properties(); }   // after a half read
#else                                // the simulator's slots hold fewer fields
static properties_t jds_rec;
#define JDS_REC      ((void *)&jds_rec)
#define JDS_REC_F0   jds_rec._cal_frequency0
#define JDS_REC_F1   jds_rec._cal_frequency1
#define JDS_REC_SIZE sizeof(properties_t)
static void jds_rec_seal(void) {
  jds_rec = (properties_t){cal_frequency0, cal_frequency1, frequency0, frequency1, cal_status, sweep_points, cal_sweep_points, current_props._reserved};
  memcpy(jds_rec._cal_data, cal_data, sizeof cal_data);
}
static bool jds_rec_ok(void) {
  return (jds_rec._cal_status & CALSTAT_APPLY) && jds_rec._cal_sweep_points >= 2 && jds_rec._cal_sweep_points <= SWEEP_POINTS_MAX;
}
static void jds_rec_apply(void) {
  cal_status = jds_rec._cal_status; cal_frequency0 = jds_rec._cal_frequency0; cal_frequency1 = jds_rec._cal_frequency1;
  cal_sweep_points = jds_rec._cal_sweep_points; frequency0 = jds_rec._frequency0; frequency1 = jds_rec._frequency1;
  sweep_points = jds_rec._sweep_points; current_props._reserved = jds_rec._reserved;
  memcpy(cal_data, jds_rec._cal_data, sizeof cal_data);
  dt_sweep_fresh = false;
}
static void jds_rec_reset(void) {}  // the simulator reads into its own copy
#endif

//------------------------------------------------------------------------------
// Setups
//------------------------------------------------------------------------------
// Which bands the setup in use has a file for
static void jds_scan_have(void) {
  char path[48];
  FILINFO fi;
  J.have = J.havew = 0;
  if (!J.cur || !jds_mount()) return;
  jds_path(path, JDS_HFW);
  bool hfw = f_stat(path, &fi) == FR_OK && fi.fsize == JDS_REC_SIZE;
  for (int i = 0; i < JDS_NB; i++) {
    int b = jds_bands[i];
    jds_path(path, i);
    if (f_stat(path, &fi) == FR_OK && fi.fsize == JDS_REC_SIZE) J.have |= 1u << b;
    if (jds_hf(b)) { if (hfw) J.havew |= 1u << b; continue; }
    jds_path(path, i | JDS_W);
    if (f_stat(path, &fi) == FR_OK && fi.fsize == JDS_REC_SIZE) J.havew |= 1u << b;
  }
}

// The folders in CAL/, in name order, and the one CAL/SETUP.TXT names
static void jds_scan(void) {
  DIR d;
  FILINFO fi;
  char want[JDS_NAME_LEN] = "";
  J.init = 1; J.n = 0; J.cur = 0;
  if (!jds_mount()) { J.have = J.havew = 0; return; }
  if (f_opendir(&d, "CAL") == FR_OK) {
    while (J.n < JDS_SETUP_MAX && f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
      if (!(fi.fattrib & AM_DIR) || fi.fname[0] == '_' || fi.fname[0] == '.' || strlen(fi.fname) >= JDS_NAME_LEN) continue;
      int k = J.n++;                 // insertion sort
      while (k > 0 && strcmp(J.name[k - 1], fi.fname) > 0) { strcpy(J.name[k], J.name[k - 1]); k--; }
      strcpy(J.name[k], fi.fname);
    }
    f_closedir(&d);
  }
  UINT r = 0;
  if (f_open(fs_file, "CAL/SETUP.TXT", FA_READ) == FR_OK) {
    f_read(fs_file, want, JDS_NAME_LEN - 1, &r);
    f_close(fs_file);
  }
  want[r < JDS_NAME_LEN ? r : JDS_NAME_LEN - 1] = 0;
  for (char *c = want; *c; c++) if (*c == '\r' || *c == '\n') { *c = 0; break; }
  for (int i = 0; i < J.n; i++) if (!strcmp(J.name[i], want)) J.cur = (uint8_t)(i + 1);
  jds_scan_have();
}

bool jds_setup_on(void) { if (!J.init) jds_scan(); return J.cur != 0; }
bool jds_band_have(int b) {                // a file for b's view as ZOOM is now
  return jds_setup_on() && b >= 0 && b < 32 && ((jds_zoom ? J.have : J.havew) >> b & 1);
}
static const char *jds_setup_name(void) { return J.cur ? J.name[J.cur - 1] : "Built-in"; }

int jds_band_load(int b) {
  char path[48];
  UINT r = 0;
  int it = jds_item_of(b);
  if (it < 0 || !jds_band_have(b) || !jds_mount()) return -1;
  jds_path(path, it);
  bool ok = f_open(fs_file, path, FA_READ) == FR_OK;
  if (ok) { ok = f_read(fs_file, JDS_REC, JDS_REC_SIZE, &r) == FR_OK && r == JDS_REC_SIZE; f_close(fs_file); }
  // (R) A file made for another range (before the band margin changed, say) is not used:
  // its points would not be the sweep's, and the view would be interpolated or uncalibrated
  freq_t lo, hi;
  jds_item_range(it, &lo, &hi);
  if (ok && jds_rec_ok() && JDS_REC_F0 == lo && JDS_REC_F1 == hi) { jds_rec_apply(); return JDS_SD_SLOT; }
  // Unreadable: forget it, and put a whole record back in place of what was half read
  if (jds_zoom) J.have &= ~(1u << b); else J.havew &= ~(1u << b);
  { int sl = dt_any_cal_slot(); if (sl >= 0) load_properties(sl); else jds_rec_reset(); }   // (review) no slot: the defaults
  cal_status &= ~CALSTAT_APPLY;
  return -1;
}

static void jds_use(int cur) {
  J.cur = (uint8_t)cur;
  if (jds_mount()) {
    f_mkdir("CAL");
    UINT w;
    if (f_open(fs_file, "CAL/SETUP.TXT", FA_CREATE_ALWAYS | FA_WRITE) == FR_OK) {
      const char *n = J.cur ? J.name[J.cur - 1] : "";
      f_write(fs_file, n, strlen(n), &w);
      f_close(fs_file);
    }
  }
  jds_scan_have();
  if (dt_band >= 0) dt_select_band(dt_band);       // the band's calibration for this setup
  U.have = false;
}

static void jds_new_name(char *p) {
  p = dt_cat(p, jds_cables[J.nc]);
  if (jds_feet[J.nf]) { *p++ = ' '; p = dt_fmt_uint(p, jds_feet[J.nf]); *p++ = '\''; *p = 0; }
}

static void jds_new_create(void) {
  char name[JDS_NAME_LEN], path[24];
  jds_new_name(name);
  if (!jds_mount()) { strcpy(J.note, "No SD card."); U.dirty = true; return; }
  f_mkdir("CAL");
  strcpy(path, "CAL/"); strcat(path, name);
  f_mkdir(path);                                   // fine if it is there already
  jds_scan();
  for (int i = 0; i < J.n; i++) if (!strcmp(J.name[i], name)) jds_use(i + 1);
  dt_go(V_JDS_SETUP, J.cur);
}

//------------------------------------------------------------------------------
// BATCH CALIBRATE
//------------------------------------------------------------------------------
static const uint8_t jds_part[3] = {CAL_OPEN, CAL_SHORT, CAL_LOAD};

// A band's OPEN (part 0) or SHORT (part 1) reading to or from the card
static bool jds_tmp_io(int part, int pos, bool wr) {
  UINT n = 0;
  if (!jds_mount()) return false;
  if (f_open(fs_file, jds_tmp_name, wr ? FA_OPEN_ALWAYS | FA_WRITE : FA_READ) != FR_OK) return false;
  bool ok = f_lseek(fs_file, (FSIZE_t)(part * JDS_NI + pos) * JDS_PTS_BYTES) == FR_OK;
  float (*d)[2] = cal_data[jds_part[part]];
  if (ok) ok = (wr ? f_write(fs_file, d, JDS_PTS_BYTES, &n) : f_read(fs_file, d, JDS_PTS_BYTES, &n)) == FR_OK && n == JDS_PTS_BYTES;
  return f_close(fs_file) == FR_OK && ok;
}

// Measure this pass's part on band pos, with what the earlier passes measured beside it.
// Returns DipStick's wrong-part verdict (0 right), or -1 when the card fails.
static int jds_batch_one(int pos) {
  freq_t lo, hi;
  jds_item_range(J.item[pos], &lo, &hi);
  set_sweep_points(SWEEP_POINTS_MAX);
  set_sweep_frequency(ST_START, lo);
  set_sweep_frequency(ST_STOP, hi);
  cal_collect(jds_part[U.cal_step]);              // a new range: the earlier parts' flags are cleared
  if (U.cal_step >= 1) { if (!jds_tmp_io(0, pos, false)) return -1; cal_status |= CALSTAT_OPEN; }
  if (U.cal_step == 2) { if (!jds_tmp_io(1, pos, false)) return -1; cal_status |= CALSTAT_SHORT; }
  return dt_cal_check(U.cal_step);
}

// Keep band pos's reading: on the card until the LOAD pass, then its calibration
static bool jds_batch_keep(int pos) {
  if (U.cal_step < 2) return jds_tmp_io(U.cal_step, pos, true);
  char path[48];
  UINT w = 0;
  cal_done();
  dt_cal_repair();                                 // spikes where the generator changes mode
  current_props._reserved = 0;                     // made on this unit
  jds_rec_seal();
  jds_path(path, J.item[pos]);
  if (!jds_mount() || f_open(fs_file, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
  bool ok = f_write(fs_file, JDS_REC, JDS_REC_SIZE, &w) == FR_OK && w == JDS_REC_SIZE;
  if (f_close(fs_file) != FR_OK || !ok) return false;
  J.saved++;
  return true;
}

static void jds_batch_title(void) {
  char *p = J.title;
  if (J.err) { strcpy(p, "CARD ERROR"); return; }
  if (U.cal_busy || U.cal_warn || J.err) {
    int it = J.item[J.pos];
    p = dt_cat(p, it == JDS_HFW ? "HF" : dt_bands[jds_bands[it & 0x0F]].name);
    if (it & JDS_W) p = dt_cat(p, " wide");
    *p++ = ' '; p = dt_fmt_uint(p, J.pos + 1); *p++ = '/'; dt_fmt_uint(p, J.cnt);
  } else { p = dt_fmt_uint(p, J.cnt); dt_cat(p, J.cnt == 1 ? " FILE" : " FILES"); }
}

static void jds_batch_done(void) {
  if (jds_mount()) f_unlink(jds_tmp_name);
  jds_scan_have();
  J.done = 1;
  char *p = dt_cat(J.note, "Saved ");
  p = dt_fmt_uint(p, J.saved);
  p = dt_cat(p, J.saved == 1 ? " calibration for " : " calibrations for ");
  p = dt_cat(p, jds_setup_name());
  dt_cat(p, ". Open a band in Antenna Check.");
  if (dt_band >= 0) dt_select_band(dt_band);
  else { int sl = dt_any_cal_slot(); if (sl >= 0) load_properties(sl); else cal_status &= ~CALSTAT_APPLY; }
  U.have = false;
  dt_go(V_JDS_BATCH, 0);
}

// MEASURE on a batch step: this pass's part on every band still to do
static void jds_batch_measure(void) {
  if (U.cal_step != J.step) { J.step = U.cal_step; J.pos = 0; }   // a new pass, or REDO OPEN
  U.cal_busy = 1; U.cal_warn = 0; J.err = 0;
  while (J.pos < J.cnt) {
    jds_batch_title();
    dt_render();                                   // "20m 3/7" while it measures
    last_button = 0;
    int w = jds_batch_one(J.pos);
    if (w < 0 || (!w && !jds_batch_keep(J.pos))) { J.err = 1; break; }
    if (w) { U.cal_warn = (uint8_t)w; break; }      // DipStick's warning; MEASURE AGAIN or IGNORE
    J.pos++;
  }
  U.cal_busy = 0; U.dirty = true;
  jds_batch_title();                               // (CARD ERROR: MEASURE tries this band again)
  if (J.err || U.cal_warn) return;
  U.cal_done |= 1 << U.cal_step;                   // this part is done on every band
  J.pos = 0;
  if (U.cal_step < 2) { U.cal_step++; J.step = U.cal_step; jds_batch_title(); return; }
  jds_batch_done();
}

// IGNORE on a batch step: keep this band's reading as it is and go on with the rest
static void jds_batch_ignore(void) {
  U.cal_warn = 0;
  if (!jds_batch_keep(J.pos)) { J.err = 1; U.dirty = true; return; }
  J.pos++;
  jds_batch_measure();
}

static void jds_batch_start(void) {
  J.done = 0; J.saved = 0; J.err = 0; J.note[0] = 0;
  if (!J.cur) { dt_go(V_JDS_SETUP, 0); J.ret = V_JDS_BATCH; return; }
  if (!jds_mount()) { strcpy(J.note, "No SD card. The calibrations are kept on the card."); U.dirty = true; return; }
  J.cnt = 0;
  bool hf = false;                                 // each band's BAND view, then the WIDE views
  for (int i = 0; i < JDS_NB; i++) if (J.pick >> i & 1) { J.item[J.cnt++] = (uint8_t)i; hf |= jds_hf(jds_bands[i]); }
  if (hf) J.item[J.cnt++] = JDS_HFW;
  for (int i = 0; i < JDS_NB; i++) if ((J.pick >> i & 1) && !jds_hf(jds_bands[i])) J.item[J.cnt++] = (uint8_t)(i | JDS_W);
  if (!J.cnt) { strcpy(J.note, "Tick at least one band."); U.dirty = true; return; }
  f_unlink(jds_tmp_name);
  U.cal_range = JDS_CAL_BATCH;
  cal_status = 0;
  U.cal_step = U.cal_done = U.cal_warn = U.cal_busy = 0;
  J.step = 0; J.pos = 0;
  jds_batch_title();
  dt_go(V_CAL_STEP, 0);
}

// BACK from a batch step: to the band list (the caller has put the band's calibration back)
static bool jds_batch_back(void) {
  if (U.cal_range != JDS_CAL_BATCH) return false;
  U.cal_range = 0;
  if (jds_mount()) f_unlink(jds_tmp_name);
  dt_go(V_JDS_BATCH, 0);
  return true;
}

// SETUP on Antenna Check: the setup list, back to the band
static void jds_setup_from_check(void) { J.ret = V_CHECK; J.note[0] = 0; jds_scan(); dt_go(V_JDS_SETUP, J.cur); }

// ZOOM on Antenna Check: the other view, with its own calibration
static void jds_zoom_toggle(void) {
  jds_zoom ^= 1;
  if (dt_band >= 0) dt_select_band(dt_band);
  U.have = false; U.dirty = true;
}

#ifdef JDS_PAN
// < / > on Antenna Check: slide the sweep a quarter of its width, and only as far as the
// calibration in use reaches (outside it the readings would not be corrected). A BAND view's
// own calibration ends at the view, so a slide out of it goes on with the band's WIDE one.
static void jds_pan(int dir) {
  freq_t span = frequency1 - frequency0, step = span / 4;
  if (!dt_cal_ok() || span == 0) return;           // (review) nothing calibrated to slide over
  freq_t lo = dir < 0 ? (frequency0 > step ? frequency0 - step : 0) : frequency0 + step;
  if (jds_zoom && JDS_ON && dt_band >= 0) {
    freq_t blo = 0, bhi = 0;
    int it = jds_item_of(dt_band);
    if (it >= 0) jds_item_range(it, &blo, &bhi);   // the BAND file's range (jds_zoom is set)
    bool inband = lo >= blo && lo + span <= bhi;
    bool onband = cal_frequency0 == blo && cal_frequency1 == bhi;
    if (inband && !onband) jds_band_load(dt_band);   // (review) back inside the band: its own calibration again
    else if (!inband && onband) {                   // out of it: the band's WIDE calibration
      jds_zoom = 0;
      bool w = jds_band_load(dt_band) >= 0;
      jds_zoom = 1;
      if (!w) jds_band_load(dt_band);              // no WIDE file: stay on the BAND one
    }
  }
  if (!dt_cal_ok() || cal_frequency1 - cal_frequency0 < span) return;   // (review) a calibration narrower than the view
  if (lo < cal_frequency0) lo = cal_frequency0;
  if (lo + span > cal_frequency1) lo = cal_frequency1 - span;
  set_sweep_frequency(ST_START, lo);
  set_sweep_frequency(ST_STOP, lo + span);
  U.have = false; U.dirty = true;
}
#endif

// CAL on Antenna Check with a setup in use: the batch list, with this band's group ticked
static void jds_batch_open_band(int b) {
  int row = 1;
  for (int i = 0; i < JDS_NB; i++) if (jds_bands[i] == b)
    for (int g = 0; g < JDS_NG; g++) if (jds_bgroups[g].mask >> i & 1) { J.pick |= jds_bgroups[g].mask; row = g + 1; }
  J.done = 0; J.note[0] = 0;
  dt_go(V_JDS_BATCH, row);
}

//------------------------------------------------------------------------------
// Screens: SETUP, BATCH CALIBRATE, NEW SETUP (DipStick's list screen)
//------------------------------------------------------------------------------
static int jds_list_len(void) {
  switch (U.view) {
  case V_JDS_SETUP: return J.n + 2;               // Built-in, the card's, New setup
  case V_JDS_BATCH: return JDS_NG + 1;            // Setup, then the groups
  case V_JDS_NEW:   return 3;
  }
  return 0;
}

static void jds_model(void) {
  static char nm[JDS_NAME_LEN];
  M.screen = DT_SCR_LIST;
  M.cal = dt_cal_state();
  switch (U.view) {
  case V_JDS_SETUP:
    M.title = "SETUP";
    M.items[0].label = "Built-in";
    for (int i = 0; i < J.n; i++) M.items[i + 1].label = J.name[i];
    M.items[J.n + 1].label = "New setup";
    M.items[J.n + 1].value = "cable, length";
    M.items[J.cur].value = "IN USE"; M.items[J.cur].value_good = 1;
    M.n_items = J.n + 2;
    M.note = J.note[0] ? J.note : U.sel == 0 ? "DipStick's own calibrations, made with Calibrate and kept in the H4."
           : "What sits between the H4 and the antenna. Each setup keeps its own calibration for every band, on the SD card.";
    dt_set_keys("BACK", "UP", "DOWN", "USE");
    break;
  case V_JDS_BATCH:
    M.title = "CALIBRATE";
    M.items[0].label = "Setup"; M.items[0].value = jds_setup_name(); M.items[0].value_warn = !J.cur;
    for (int g = 0; g < JDS_NG; g++) {
      dt_item_t *it = &M.items[g + 1];
      it->label = jds_bgroups[g].name;
      bool on = (J.pick & jds_bgroups[g].mask) != 0, have = J.cur != 0;
      for (int i = 0; i < JDS_NB; i++)               // saved: every band of the group has its file
        if ((jds_bgroups[g].mask >> i & 1) && !(J.have >> jds_bands[i] & 1)) have = false;
      // after a batch the list says what it saved (the note is below the rows, out of sight)
      it->value = J.done && on && have ? "SAVED" : on ? "YES" : have ? "saved" : "-";
      it->value_good = on;
    }
    M.n_items = JDS_NG + 1;
    M.note = J.note[0] ? J.note : !J.cur ? "Choose the setup first: the cable these calibrations are for."
           : "Every band in the ticked groups, close up and wide: OPEN on all of them, then SHORT, then LOAD. Three swaps in all.";
    dt_set_keys("MENU", "UP", "DOWN", U.sel ? "TICK" : "CHANGE");
    M.keys[4] = "START";
    break;
  case V_JDS_NEW:
    M.title = "NEW SETUP";
    M.items[0].label = "Cable";  M.items[0].value = jds_cables[J.nc];
    M.items[1].label = "Length"; M.items[1].value = jds_feet[J.nf] ? (dt_fmt_uint(nm, jds_feet[J.nf]), strcat(nm, " ft")) : "none";
    { static char pv[JDS_NAME_LEN]; jds_new_name(pv); M.items[2].label = "Create"; M.items[2].value = pv; M.items[2].value_good = 1; }
    M.n_items = 3;
    M.note = J.note[0] ? J.note : "Push on Cable or Length steps it; - goes back. Create makes the setup's folder on the card.";
    dt_set_keys("BACK", "UP", "DOWN", "-");
    M.keys[4] = U.sel == 2 ? "CREATE" : "+";
    break;
  }
}

static void jds_step_new(int dir) {
  if (U.sel == 0) J.nc = (uint8_t)((J.nc + JDS_NCABLES + dir) % JDS_NCABLES);
  if (U.sel == 1) J.nf = (uint8_t)((J.nf + JDS_NFEET + dir) % JDS_NFEET);
  U.dirty = true;
}

static void jds_select(void) {
  switch (U.view) {
  case V_JDS_SETUP:
    J.note[0] = 0;
    if (U.sel == J.n + 1) { J.nc = 2; J.nf = 9; dt_go(V_JDS_NEW, 0); break; }   // RG-8X, 50 ft to start
    jds_use(U.sel);
    dt_go(J.ret, J.ret == V_MENU ? M_MULTI : 0);
    break;
  case V_JDS_BATCH:
    J.note[0] = 0; J.done = 0;
    if (U.sel == 0) { J.ret = V_JDS_BATCH; jds_scan(); dt_go(V_JDS_SETUP, J.cur); break; }
    J.pick = (J.pick & jds_bgroups[U.sel - 1].mask) ? J.pick & ~jds_bgroups[U.sel - 1].mask
                                                    : J.pick | jds_bgroups[U.sel - 1].mask;
    U.dirty = true;
    break;
  case V_JDS_NEW:
    if (U.sel == 2) jds_new_create(); else jds_step_new(1);
    break;
  }
}

static void jds_back(void) {
  J.note[0] = 0;
  switch (U.view) {
  case V_JDS_SETUP: dt_go(J.ret, J.ret == V_MENU ? M_MULTI : 0); break;
  case V_JDS_BATCH: dt_go(V_MENU, M_TUNE); break;
  case V_JDS_NEW:   dt_go(V_JDS_SETUP, J.n + 1); break;
  }
}

static void jds_key(int k) {
  if (k == 0) dt_back();
  if (k == 1) dt_move(-1);
  if (k == 2) dt_move(1);
  if (U.view == V_JDS_NEW) {
    if (k == 3) jds_step_new(-1);
    if (k == 4) { if (U.sel == 2) jds_new_create(); else jds_step_new(1); }
    return;
  }
  if (k == 3) dt_select();
  if (k == 4 && U.view == V_JDS_BATCH) jds_batch_start();
}

// Main menu rows 2 and 3, in place of Multi-band Scan and Tune Mode
static bool jds_menu_select(int sel) {
  if (sel == M_MULTI) { J.ret = V_MENU; J.note[0] = 0; jds_scan(); dt_go(V_JDS_SETUP, J.cur); return true; }
  if (sel == M_TUNE)  { J.done = 0; J.note[0] = 0; jds_scan(); dt_go(V_JDS_BATCH, 0); return true; }
  return false;
}

static void jds_menu_model(void) {
  // DipStick's first-run note counts only calibrations in the H4; with a setup, the card's count
  if (J.cur && (J.have | J.havew) && U.sel != M_MULTI && U.sel != M_TUNE) M.note = dt_menu_notes[U.sel < M_COUNT ? U.sel : 0];
  if (J.cur && !(J.have | J.havew) && U.sel != M_MULTI && U.sel != M_TUNE)
    M.note = "No calibration for this setup yet. Start with Calibrate: three swaps, and every band is ready.";
  M.items[M_MULTI].label = "Setup";           M.items[M_MULTI].value = jds_setup_name();
  M.items[M_TUNE].label = "Calibrate";        M.items[M_TUNE].value = "O, S, L";
  if (U.sel == M_MULTI) M.note = "What sits between the H4 and the antenna (PORT, a pigtail, a cable). Each has its own calibrations.";
  if (U.sel == M_TUNE)  M.note = "Calibrate the setup's bands at once: OPEN on every band, then SHORT, then LOAD.";
  if (J.cur) {                                     // DipStick's Calibrate makes Built-in calibrations only
    M.items[M_CAL].value = "built-in"; M.items[M_CAL].value_good = 0; M.items[M_CAL].value_warn = 0;
    if (!dt_cal_ok() && U.sel != M_MULTI && U.sel != M_TUNE)
      M.note = "No calibration for this band and setup yet. Calibrate makes them.";
  }
}

#endif // JDS_SETUPS
