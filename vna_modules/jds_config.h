// JDS: build switches for K1KFX's fork of DipStick (H4 only). See JDS-PLAN.md
// section 4.0 for why each is here, and JDS-CHANGES.md for what each frees.
//
// JDS_TRIM_*: leave out a DipStick feature to make room for the JDS features.
// The code stays in DipStick's files, inside #if blocks marked "// JDS:", so
// upstream fixes still merge. Comment a line out to put the feature back.
#pragma once
#if defined(NANOVNA_F303) || defined(JDS_SIM_TRIMS)   // the H4, or the live simulator previewing it

#define JDS_TRIM_STARTERS     // the built-in starter calibrations (another unit's)
#define JDS_TRIM_HELP         // the help pages (and the "?" on titles)
#define JDS_TRIM_STARS        // the SWR stars (Choke Check keeps its rating squares)
#define JDS_TRIM_QR           // the QR codes on the About screen
#define JDS_PAN               // Antenna Check: < > slide the sweep; setup and band tapped in the status bar
#define JDS_CUT               // Antenna Check: CUT / ADD cm per leg, learned from the last cut
#define JDS_REF50             // 50 ohm reference always; no Reference row in Settings
#define JDS_US_ONLY           // ITU Region 2 (US band plan) always; no ITU row in Settings
#define JDS_ABOUT             // About adds this fork's credit line
#define JDS_TRIM_BADGE        // the "DT" badge at the left of every status bar
#define JDS_TRIM_BW           // the 2:1 WIDTH row on Antenna Check
#define JDS_TRIM_CABLE        // Cable Check and Coax Test (code and menu row)
#define JDS_TRIM_PORT_ARROW   // the "PORT 1, top right" arrow on calibration steps: words only (Settings > Screen can flip the H4)

// JDS features
#define JDS_SETUPS            // calibrations on the SD card by band and setup; BATCH CALIBRATE
#define JDS_BAND_MARGIN       // every band swept and calibrated 5% of its frequency beyond each edge
#define JDS_TARGETS           // K1KFX's TARGET on each band
#define JDS_BANDS             // band lists: 40m to 10m, 2m and 70cm, GMRS
#define JDS_TRIM_ADV          // Advanced: Smith, R + jX, Choke Check only

#endif
