// JDS: calibrations on the SD card, by band and setup, and BATCH CALIBRATE
// (JDS-PLAN.md 4.1 to 4.3). The code is in jds_sdcal.c, included by dt_ui.c.
// This header is for DipStick's dt_analyzer.c, which picks a band's calibration.
#pragma once
#include "jds_config.h"

#ifdef JDS_SETUPS
// What dt_band_cal_slot() answers for a band calibrated on the card: past the
// flash slots, so get_properties() on it is NULL and no flash slot matches it.
#define JDS_SD_SLOT SAVEAREA_MAX
bool jds_setup_on(void);              // a setup on the card is in use (not DipStick's own slots)
bool jds_band_have(int b);            // the setup has a file for band b
int  jds_band_load(int b);            // read it in: JDS_SD_SLOT, or -1 (then nothing is applied)
#define JDS_ON jds_setup_on()
#else
#define JDS_ON 0
#endif

#ifdef JDS_BAND_MARGIN
// Sweep (and calibrate) each band with 5% of its centre frequency either side of
// its edges, in place of DipStick's half a band each side: a dip moves, and an
// antenna's SWR curve is wide, in proportion to frequency, not to the band's
// width (30m is 50 kHz wide, 70cm 30 MHz). The same range for both, so the view
// uses the calibration's own points and nothing is interpolated.
#define JDS_VIEW_MARGIN(lo, hi) ((freq_t)(((lo) / 2 + (hi) / 2) / 20))
#else
#define JDS_VIEW_MARGIN(lo, hi) (((hi) - (lo)) / 2)  // DipStick's half a band each side
#endif

#ifdef JDS_TARGETS
// K1KFX's TARGET on each band (where it is operated), in place of the band's
// middle. 0: the middle, as DipStick has it. Indices are dt_bands[] order.
static inline freq_t jds_target(int b) {
  switch (b) {
  case 5:  return  14150000;   // 20m
  case 6:  return  18110000;   // 17m
  case 7:  return  21200000;   // 15m
  case 8:  return  24930000;   // 12m
  case 9:  return  28300000;   // 10m
  case 22: return 462600000;   // GMRS/FRS
  }
  return 0;
}
#endif
