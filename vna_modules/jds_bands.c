// JDS: K1KFX's band lists, hidden rows and Advanced menu (JDS-PLAN.md 4.0). Included by
// dt_ui.c after dt_groups. Only the lists change: every band stays in
// dt_bands[] (saved results and the power-on band are stored by its index).
#ifdef JDS_BANDS
// Indices into dt_bands[]: 40m to 10m; 2m and 70cm; GMRS/FRS
// One list, every band on one screen: no group step (no Custom range either: with a setup on the
// card it could never be calibrated)
static const uint8_t jds_g_all[] = {3, 4, 5, 6, 7, 8, 9, 11, 13, 22};
static const struct { const char *name, *span; const uint8_t *b; uint8_t n; } jds_groups[] = {
  {"BANDS", NULL, jds_g_all, sizeof jds_g_all},
};
#define DT_NGROUPS     ((int)(sizeof jds_groups / sizeof jds_groups[0]))
#define DT_GNAME(g)    jds_groups[g].name
#define DT_GSPAN(g)    jds_groups[g].span
#define DT_GN(g)       jds_groups[g].n
#define DT_GBAND(g, i) jds_groups[g].b[i]

// A band in the lists above (BAND up and down on Antenna Check steps through these only)
static bool jds_band_kept(int b) {
  for (int g = 0; g < DT_NGROUPS; g++)
    for (int i = 0; i < DT_GN(g); i++) if (DT_GBAND(g, i) == b) return true;
  return false;
}
#endif

#ifdef JDS_TRIM_ADV
// Advanced: Smith Chart, R + jX Chart, Choke Check. Coax Test (not a real TDR; see the RigExpert
// review), Loss / Gain and Filter Check are left off. Rows are counted on screen; DipStick's
// A_* numbers stay what dt_select() and the charts' way back use.
#define JDS_A_CAL A_COUNT                       // JDS: DipStick's Calibrate, moved here from the main menu
static const uint8_t jds_adv[] = {A_SMITH, A_CHOKE, JDS_A_CAL};   // A_SMITH's row is "Charts": SWR, then CHART for Smith, R + jX
#define JDS_NADV ((int)sizeof jds_adv)
static uint8_t jds_adv_row(uint8_t a) {            // A_* to its row (0 if it is left off)
  for (int i = 0; i < JDS_NADV; i++) if (jds_adv[i] == a) return (uint8_t)i;
  return 0;
}
#endif

// Rows left off a list, one bit each: Calibrate's LoRa/33cm preset; the main menu's Cable Check
// and DipStick's Calibrate (now under Advanced). DipStick's U.sel keeps its own numbering (the
// preset, the M_* entry); the screen draws the rows that are left, moving skips hidden ones and
// a tap counts past each hidden row above it.
static uint32_t jds_hidden(uint8_t view) {
  uint32_t h = 0;
#ifdef JDS_BANDS
  if (view == V_CAL_SETUP) h |= 1u << 2;           // LoRa/33cm
#endif
#ifdef JDS_TRIM_CABLE
  if (view == V_MENU) h |= 1u << M_CABLE;
#endif
#ifdef JDS_TRIM_ADV
  if (view == V_MENU) h |= 1u << M_CAL | 1u << M_SWR;   // under Advanced: Calibrate in H4, Charts
#endif
#ifdef JDS_US_ONLY
  if (view == V_SETTINGS) h |= 1u << S_ITU;        // the US band plan only
#endif
#ifdef JDS_REF50
  if (view == V_SETTINGS) h |= 1u << S_REF;        // 50 ohm only
#endif
  (void)view;
  return h;
}
#define jds_is_hidden(view, row) ((row) < 32 && (jds_hidden(view) >> (row) & 1))
static int jds_row_on_screen(uint8_t view, int i) { // a tapped screen row to DipStick's row
  for (int r = 0; r <= i && r < 32; r++) if (jds_is_hidden(view, r)) i++;
  return i;
}
static int jds_shown(uint8_t view, int n) {          // rows on screen, of DipStick's n
  int s = n;
  for (int r = 0; r < n && r < 32; r++) if (jds_is_hidden(view, r)) s--;
  return s;
}
#define JDS_HIDE_ROW() do { uint32_t h_ = jds_hidden(U.view); \
    for (int r_ = M.n_items - 1; r_ >= 0; r_--) if (r_ < 32 && (h_ >> r_ & 1)) { \
      for (int i_ = r_; i_ + 1 < M.n_items; i_++) M.items[i_] = M.items[i_ + 1]; \
      M.n_items--; if (M.sel > r_ && M.sel != 0xFF) M.sel--; } } while (0)
