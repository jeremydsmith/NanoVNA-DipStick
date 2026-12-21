// JDS: K1KFX's band lists, hidden rows and Advanced menu (JDS-PLAN.md 4.0). Included by
// dt_ui.c after dt_groups. Only the lists change: every band stays in
// dt_bands[] (saved results and the power-on band are stored by its index).
#ifdef JDS_BANDS
// Indices into dt_bands[]: 40m to 10m; 2m and 70cm; GMRS/FRS
static const uint8_t jds_g_hf[] = {3, 4, 5, 6, 7, 8, 9}, jds_g_vu[] = {11, 13}, jds_g_gmrs[] = {22};
static const struct { const char *name, *span; const uint8_t *b; uint8_t n; } jds_groups[] = {
  {"HF",        "40m\x83" "10m",      jds_g_hf,   sizeof jds_g_hf},
  {"VHF / UHF", "2m \x80 70cm",        jds_g_vu,   sizeof jds_g_vu},
  {"GMRS",      "462\x83" "468 MHz",  jds_g_gmrs, sizeof jds_g_gmrs},   // one band: opens it straight away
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
static const uint8_t jds_adv[] = {A_SMITH, A_RX, A_CHOKE};
#define JDS_NADV ((int)sizeof jds_adv)
static uint8_t jds_adv_row(uint8_t a) {            // A_* to its row (0 if it is left off)
  for (int i = 0; i < JDS_NADV; i++) if (jds_adv[i] == a) return (uint8_t)i;
  return 0;
}
#endif

// A row left off a list: Calibrate's LoRa/33cm preset, the main menu's Cable Check. DipStick's
// U.sel keeps its own numbering (the preset, the M_* entry); the screen draws one row fewer,
// moving skips it and a tap on a row below it counts one further down.
static int jds_hidden_row(uint8_t view) {
#ifdef JDS_BANDS
  if (view == V_CAL_SETUP) return 2;               // LoRa/33cm
#endif
#ifdef JDS_TRIM_CABLE
  if (view == V_MENU) return M_CABLE;
#endif
  (void)view;
  return -1;
}
#define JDS_HIDE_ROW() do { int h_ = jds_hidden_row(U.view); \
    if (h_ < 0 || h_ >= M.n_items) break; \
    for (int i_ = h_; i_ + 1 < M.n_items; i_++) M.items[i_] = M.items[i_ + 1]; \
    M.n_items--; if (M.sel > h_ && M.sel != 0xFF) M.sel--; } while (0)
