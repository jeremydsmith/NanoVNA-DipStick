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
// Two views of each band (ZOOM on Antenna Check flips between them):
//  - WIDE (jds_zoom 0), to find the dip: 5% of the band's centre frequency beyond
//    each edge. A dip moves, and an antenna's SWR curve is wide, in proportion to
//    frequency, not to the band's width (30m is 50 kHz wide, 70cm 30 MHz).
//  - BAND (jds_zoom 1), for the last trims: the band and 5% of its width each side.
// With a setup on the card, BAND has its own calibration on exactly its points;
// WIDE uses a coarser one (jds_sdcal.c says which) and is marked as rough.
extern uint8_t jds_zoom;
#define JDS_WIDE_MARGIN(lo, hi) ((freq_t)(((lo) / 2 + (hi) / 2) / 20))
#define JDS_BAND_ONLY(lo, hi)   ((freq_t)(((hi) - (lo)) / 20))
#define JDS_VIEW_MARGIN(lo, hi) (jds_zoom ? JDS_BAND_ONLY(lo, hi) : JDS_WIDE_MARGIN(lo, hi))
#else
#define JDS_VIEW_MARGIN(lo, hi) (((hi) - (lo)) / 2)  // DipStick's half a band each side
#endif

#ifdef JDS_TARGETS
// MODE on Antenna Check: BAND (the band's centre), SPLIT (where CW/data ends and
// phone begins for an Extra: the edge of the whole phone segment), and, from the
// US General class band plan, DATA (the middle of General's CW/data segment) and
// VOICE (the middle of General's phone segment). They take
// DipStick's CW, DIGITAL and SSB slots; AM and FM are left empty, so MODE skips
// them. 0: no such target on the band (30m has no phone; 2m and 70cm no split).
static inline freq_t jds_mode_hz(int b, int mode) {
  static const uint32_t t[7][3] = {   // SPLIT, DATA, VOICE
    {  7125000,  7075000,  7237500 }, // 40m: Extra phone from 7.125; General data 7.025-7.125, phone 7.175-7.300
    {        0, 10125000,        0 }, // 30m: data only, 10.100-10.150
    { 14150000, 14087500, 14287500 }, // 20m: Extra phone from 14.150; General data 14.025-14.150, phone 14.225-14.350
    { 18110000, 18089000, 18139000 }, // 17m: data 18.068-18.110, phone 18.110-18.168
    { 21200000, 21112500, 21362500 }, // 15m: Extra phone from 21.200; General data 21.025-21.200, phone 21.275-21.450
    { 24930000, 24910000, 24960000 }, // 12m: data 24.890-24.930, phone 24.930-24.990
    { 28300000, 28150000, 29000000 }, // 10m: data 28.000-28.300, phone 28.300-29.700
  };
  if (mode == 3 && b == 22) return 462600000;   // GMRS: VOICE on the main channels
  if (b < 3 || b > 9 || mode < 1 || mode > 3) return 0;
  return t[b - 3][mode - 1];
}
#endif
