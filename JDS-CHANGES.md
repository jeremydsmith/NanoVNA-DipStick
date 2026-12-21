# JDS changes

What this fork adds to DipStick, where each addition hooks into upstream files,
and how to turn it off. The plan for what comes next is in `JDS-PLAN.md`.

Every hook in an upstream file is marked `// JDS:`, so
`git grep -n "JDS"` lists them all.

## Firmware

### Trims (JDS-PLAN.md 4.0)

All switches are in `vna_modules/jds_config.h`; comment one out to put the
feature back. `jds_config.h` is included from `nanovna.h` and `dt_screens.h`
(one line each, `// JDS:`). Part A had 4,784 bytes free on DT-2.01.

| Switch | Leaves out | Freed (part A) | Hooks |
|---|---|---|---|
| `JDS_TRIM_STARTERS` | built-in starter calibrations: a new unit shows NO CAL until calibrated | 4,044 | `dt_ui.c`: `dt_install_starters()` is empty |
| `JDS_TRIM_HELP` | help pages, and the "?" on titles | 6,232 | `dt_ui.c`: `dt_help_text()` returns nothing |
| `JDS_TRIM_QR` | QR codes on About | 572 | `dt_screens.c`: About screen |
| `JDS_TRIM_STARS` | SWR stars (Choke Check keeps its rating squares) | 108 | `dt_screens.c`: `dt_stars()` returns 0 |

| `JDS_TRIM_PORT_ARROW` | the "PORT 1, top right" arrow on calibration steps; words only, as the NanoVNA-F V2 build has (Settings > Screen > Flipped turns the H4 ports-down, touch and jog included) | 168 | `dt_screens.c`: `port_arrow()` choice |

Part A free with the first four: 15,740 bytes.

### SD calibrations by setup, BATCH CALIBRATE (JDS-PLAN.md 4.1 to 4.3)

Switches `JDS_SETUPS`, `JDS_BAND_MARGIN`, `JDS_TARGETS`; code in
`vna_modules/jds_sdcal.c` and `jds_sdcal.h`, hooks marked `// JDS:` in
`dt_ui.c`, `dt_analyzer.c`, `dt_screens.c/h`.

- Setups are folders on the card, `CAL/<setup>/<band>.cal` (DipStick's
  `properties_t`, magic and checksum checked on reading). `CAL/SETUP.TXT`
  names the one in use. "Built-in" is DipStick's flash calibrations, unchanged.
- Main menu row 2 (was Multi-band Scan) is **Setup**: Built-in, the card's
  setups, New setup (cable and length, e.g. `RG-8X 50'`).
- Main menu row 3 (was Tune Mode) is **Batch Calibrate**: tick bands (40m to
  10m, 2m, 70cm, GMRS), START, then OPEN on every band, SHORT on every band,
  LOAD on every band. DipStick's wrong-part checks run on each band; IGNORE
  and MEASURE AGAIN work per band. OPEN and SHORT readings wait in
  `CAL/_BATCH.TMP` between passes.
- With a setup in use, a band uses only that setup's file (else NO CAL, and
  CAL on Antenna Check opens Batch Calibrate with the band ticked). The status
  bar shows the setup's name in place of CAL OK.
- Every band is swept and calibrated 5% of its centre frequency beyond each
  edge (10m: 26.56 to 31.14 MHz). A card file made for another range is not
  used: the band shows NO CAL until it is calibrated again.
- TARGET: 20m 14.150, 17m 18.110, 15m 21.200, 12m 24.930, 10m 28.300,
  GMRS 462.600 MHz.
- Cost: about 6.4 KB of part A, 312 bytes of RAM.

### Band lists and Advanced (JDS-PLAN.md 4.0)

- `JDS_BANDS` (`vna_modules/jds_bands.c`): BANDS shows HF (40m to 10m),
  VHF / UHF (2m, 70cm), GMRS (opens straight away) and Custom range. BAND up
  and down on Antenna Check step through those bands only. Every band stays in
  `dt_bands[]`: saved results and the power-on band are stored by its index.
  Hooks: the group screens in `dt_ui.c` go through `DT_G*` macros.
- `JDS_TRIM_ADV`: Advanced shows Smith Chart, R + jX Chart and Choke Check.
  Coax Test, Loss / Gain and Filter Check are off the menu (code still in).
- LoRa/33cm is gone everywhere: Calibrate skips its preset row (the row is
  hidden; DipStick's preset numbers and slots are unchanged), Cable Check's
  loss table lists K1KFX's bands (40m to 10m, 2m, 70cm, GMRS) and no longer
  sweeps a LoRa calibration.
- Cost: 240 bytes of part A.

### Cable Check and Coax Test removed

- `JDS_TRIM_CABLE`: Cable Check (main menu) and Coax Test (Advanced) are
  compiled out: their screens, measurements and keys in `dt_ui.c` and
  `dt_screens.c`, each block inside `#ifndef JDS_TRIM_CABLE`. Cable Check only
  used Built-in calibrations, and the RigExpert review notes Coax Test is not a
  real TDR. The main menu hides the row (`jds_hidden_row()` in `jds_bands.c`,
  which also hides Calibrate's LoRa/33cm row); DipStick's M_* numbers stay.
- Freed: 11,648 bytes of part A, 752 bytes of RAM.

### Antenna Check: no 2:1 WIDTH row

- `JDS_TRIM_BW`: the row is left out (`dt_screens.c`); BAND EDGES stays.
  Freed 100 bytes.
  The TARGET and MODE tap areas move up a row with it (`dt_screens.h`).
- With `JDS_TARGETS`, the line beside SHORTEN / LENGTHEN names the target it
  is measured from: "dip is 561 kHz / below SSB 28.650" (BAND: "below target
  28.300"). It follows MODE, as the target does.

### ZOOM: a WIDE and a BAND view of each band

- Antenna Check keys are now SETUP, BAND, ZOOM (or WIDE), SAVE, MENU, as in
  the mockup. The band-step arrows went; BAND picks the band. Without a setup
  on the card the first key stays the down arrow.
- WIDE (`jds_zoom` 0): 5% of the band's frequency beyond each edge, to find
  the dip. BAND (`jds_zoom` 1): the band plus 10% of its width each side, for
  the last trims (30m: 10.095 to 10.155 MHz, 0.3 kHz a point).
- Files per setup: `<band>.cal` (BAND view, exactly its points), `HF-W.cal`
  (one WIDE calibration for 40m to 10m, 6.64 to 31.14 MHz; the HF WIDE views
  interpolate between its points, 122 kHz apart) and `<band>-W.cal` for each
  VHF/UHF band (2m and up: the phase turns too far between points to share
  one). The chart's unit line names the view: "MHz . WIDE, ROUGH" on HF,
  "MHz . WIDE", "MHz . BAND".
- Batch Calibrate measures every file in each pass: still three swaps; 7 HF
  bands make 8 files. A file whose range is not its view's is refused.
- In the BAND view a dip off the band says "dip is outside the band: WIDE".
- Cost: 868 bytes of part A, 24 bytes of RAM.

### MODE: BAND, SPLIT, DATA, VOICE (US General class)

- `jds_mode_hz()` (`jds_sdcal.h`) replaces the per-band targets and
  DipStick's world band-plan targets: BAND is the band's true centre; SPLIT
  the CW/data to phone edge; DATA the middle of the CW/data segment; VOICE the
  middle of the phone segment. SPLIT uses the Extra class phone edge (40m
  7.125, 20m 14.150, 15m 21.200); DATA and VOICE the General segments. 30m has DATA only; 2m and 70cm BAND only;
  GMRS VOICE is 462.600. CW, DIGITAL, SSB, AM and FM are gone from the list.
- The line beside SHORTEN / LENGTHEN reads "below center 28.850", "below
  SPLIT 28.300", or "below target ..." for a typed or nudged target.
- Freed 1,420 bytes (DipStick's region tables are no longer linked).

### Batch Calibrate ticks groups

- Four rows under Setup: HF 40m-10m, VHF 2m, UHF 70cm, GMRS/FRS (`jds_bgroups`
  in `jds_sdcal.c`). A ticked group makes every file its bands need, close up
  and wide; all four make 14 files in the same three swaps. A group reads
  "saved" when every band in it has its file. CAL on Antenna Check ticks the
  band's group. Cost: 152 bytes.

### One Calibrate on the main menu

- The main menu's Calibrate is the setup one (was Batch Calibrate; its screen
  is titled CALIBRATE). DipStick's own Calibrate moved under Advanced as
  "Calibrate in H4" (`JDS_A_CAL` in `jds_bands.c`): Choke Check (THRU) uses
  its calibrations, and so do Antenna Check and Charts with Setup "Built-in".
  With a setup on the card, Charts use the setup's calibration.
  BACK from it returns to Advanced. The main menu has seven rows.
- Row hiding takes several rows per list now (`jds_hidden()`, a bit a row).
- Cost: 344 bytes.

### Cleaner screens

- `JDS_TRIM_BADGE`: no "DT" badge at the left of the status bar, on every
  screen; the title starts at the edge.
- Antenna Check: the graph starts just under the rows above it (`jds_g_y`)
  and keeps its bottom, so it is taller; with nothing to say in the trim-hint
  row (no load, no sweep yet) the row folds away and the graph takes it.
- Main menu note counts the setup's card files when a setup is in use (it
  said "No calibration saved yet" with 14 files on the card).
- Part A: 20,572 bytes free.

### Settings: US and 50 ohm only; About credits this fork

- `JDS_US_ONLY`: ITU Region 2 (the US band plan) at every start; no ITU
  region row in Settings.
- `JDS_REF50`: the 50 ohm reference at every start (a 75 ohm choice saved
  before is cleared); no Reference row in Settings.
- `JDS_ABOUT`: About keeps DipStick's credits (Dude Tested and Friends,
  NanoVNA-D by DiSlord, NanoVNA by edy555, fonts, NanoAnalyzer) and adds:
  "K1KFX edition: cable setups on the SD card, one-pass Calibrate, ZOOM, and
  SPLIT / DATA / VOICE targets. Changes by K1KFX with Claude (Anthropic)."
- Cost: 228 bytes.

### ZOOM margin halved; a tribander in the simulator

- The BAND view is the band and 5% of its width each side (was 10%): 30m
  10.0975 to 10.1525 MHz, 20m 13.9825 to 14.3675 MHz. Card files made for the
  old range are refused; calibrate again.
- `jds_live`: a sixth antenna, "20/15/10 fan dipole" (Tab, or `ant:5`): three
  legs in parallel, 20m 14.05 MHz R 38, 15m 21.45 R 80, 10m 28.95 R 112, and
  a coupling bump near 24.6 MHz (SWR about 4). C / X trim the whole fan.

### Cut calculator (4.5)

- `JDS_CUT`, `vna_modules/jds_cut.c`: the trim line says "CUT 3.7 cm" or
  "ADD 1.2 cm" (each leg) in place of "SHORTEN 0.8%", with "each leg,
  estimate" or "each leg, learned" under the kHz lines.
- Estimate: a leg is about 7130 / MHz cm and frequency goes as 1 / length.
- Learned: tap the CUT line, the keypad opens with the suggestion in it;
  type what you cut (or added) and press CUT (or ADDED). The sweeps after it
  measure how far the dip moved for that much, and the next suggestion uses
  that rate. Kept per band in RAM until power-off; a rate under a fifth or
  over five times the estimate (the antenna still down) is not used.
- Simulator, 10m dipole at 28.087 MHz, target 28.850: estimate 6.7 cm (exact
  6.64); after a 3 cm cut, learned 3.7 cm (exact 3.64).
- BEST SWR is coloured as the big SWR is rated: GOOD under 1.5, OK under 2,
  HIGH above.
- Cost: 1,204 bytes of part A, 152 bytes of RAM.

### Pan arrows (4.6)

- `JDS_PAN`: Antenna Check keys are now < > ZOOM SAVE MENU, the arrows narrow
  (46 px). Each press slides the sweep a quarter of its width, only as far as
  the calibration in use reaches. In the BAND view, sliding past the band's
  own calibration loads the band's WIDE one (HF-W.cal on HF); the label then
  reads "BAND, ROUGH". "ROUGH" now means "between calibration points",
  whichever view.
- Tap the setup name in the status bar for the setup list, the band for the
  band list. While comparing with a saved result, SAVE reads CLEAR.
- Cost: 428 bytes.

- The band and setup in the status bar are yellow on Antenna Check, where
  they can be tapped.
- HF-W.cal starts at 6.0 MHz (was 40m's wide start, 6.64), so < slides 40m
  down to 6.000 to 7.015 MHz. Calibrate again after this change.

- The Antenna Check graph has a 3:1 line too: short orange dots, labelled
  "3:1", above the green 2:1 dashes. 76 bytes.

### Trim log and precision (4.7, 4.4)

- Every CUT / ADDED and every SAVE on Antenna Check adds a row to
  `LOG/TRIM.CSV` on the card: date, time, band, setup, view, event, cut per
  leg, dip MHz, SWR at dip, R, X, target MHz, which target (mode or typed),
  SWR at target, calibration (own, rough or none). Opens in any spreadsheet.
- The learned cut rate per band is kept in `LOG/RATES.BIN`, so "learned"
  outlasts a power-off. Values read back are range-checked.
- (R) SWR shows two decimals on the band's own calibration, one when ROUGH
  (between calibration points). The dip itself was already curve-fitted by
  DipStick (three points around the lowest), so that item needed no change.
- Cost: 1,212 bytes.

### Menus and charts

- "SWR Chart" is now "Charts" (its CHART key always stepped through SWR, Smith
  and R + jX), and it moved off the main menu into Advanced. There it
  replaces the separate Smith and R + jX rows. Advanced: Charts, Choke Check,
  Calibrate in H4. Main menu: Antenna Check, Setup, Calibrate, Saved Results,
  Advanced, Settings.
- The Charts SWR scale stays DipStick's: 2, 3, 5 or 10 from the worst SWR in
  view (to see how bad a bad antenna is, in the field), plus the orange 3:1
  line when the scale reaches it.
- Menus are numbered 1 2 3, not 01 02 03.
- On Antenna Check, the dotted target line is white (it was yellow).

- One band list, no group step: tapping the band (or Antenna Check with no
  band yet) opens BAND with all ten bands on one screen, and no explanation
  text. BACK returns to Antenna Check. Custom range is gone: with a setup on
  the card it could never be calibrated.

### Fixes from the Fable review (2026-12-21)

- Taps on lists count only the rows on screen. A tap below the last row did
  nothing useful before; under Calibrate in H4 with no band it started a
  calibration with no band (a crash on the H4). Settings taps no longer land
  up to a row low. `dt_cal_start` refuses "this band only" with no band.
- A card calibration that fails to read, with no H4 slot to fall back on,
  resets to DipStick's defaults (`jds_default_properties()` in main.c)
  instead of leaving a half-read record.
- The cut rate is learned once per cut: when two sweeps in a row agree within
  10%, on the same view the cut was entered on, with the dip moved at least
  three sweep steps. Cuts under 0.5 cm are logged but not learned from. The
  rate is written to the card at once.
- The rates file merges with what is on the card, so a start without the card
  can no longer zero it. Rates read back must be what a wire antenna on that
  band can do.
- Pan: back inside the band in the BAND view, the band's own calibration is
  loaded again. No pan with no calibration, or one narrower than the view.
- The log row buffer is static (off the stack). The CSV target column says
  "center" for the default target.
- Hiding Charts from the main menu goes with `JDS_TRIM_ADV`.
- Test plan: the Makefile's two-step install; the card-pulled check split
  into "out at power-on" and "pulled while on"; `dtstack` after trimming.

### Trim summary (for a photo)

- Saved Results has a SUMMARY key: one screen of text about the band in use,
  laid out for a phone photo to analyse elsewhere (Claude, say):
  - band, setup, view, band edges, sweep and calibration quality, target;
  - now: dip and its SWR, R and X at the dip and the target, band-edge SWR,
    the suggested cut and whether its rate is learned;
  - a table of this band's cuts and SAVEs since power-on (the last 12 of
    all bands are kept in RAM): time, event, cm, dip, SWR at dip, SWR at
    target. The card's LOG/TRIM.CSV keeps everything.
- BACK returns to Saved Results.
- Cost: about 2.6 KB of flash, 1.5 KB of RAM (text buffer and history).

### Trim flow: SAVE before, SAVE after

- The flow is: antenna up, measure, SAVE (the "before"); lower it and cut;
  tap the CUT line and enter the cut; raise it, measure, SAVE (the "after").
  That SAVE carries the cut, and the dip's move for it is the learned rate.
  Nothing is learned from sweeps any more, so an antenna lying on the ground
  can't teach a wrong rate.
- With no dip (antenna down) the CUT line still shows, once a SAVE on the
  band exists: "ENTER CUT, tap after cutting", then "CUT 4.0 cm, entered,
  raise it, then SAVE". With a dip and a cut entered, its third line says
  "cut entered: SAVE". Entering a cut with no SAVE on the band asks for one
  first. Typing it again replaces it.
- LOG/TRIM.CSV has one row per SAVE (no rows for entries), with the cut
  before it and a new column, learned_khz_per_cm. Start a fresh card log:
  the columns changed.
- The trim summary's table is the SAVEs: time, leg cm (- cut, + added), dip,
  SWR at dip and at target, kHz/cm learned. A cut entered but not yet saved
  shows above it.

- SAVE asks: after an earlier SAVE on the band with no cut entered since,
  SAVE opens "SAVE: WHAT DID YOU CUT" (offering the cut it suggested last
  time), with NONE, ADDED and CUT. BACK cancels the SAVE. Entering the cut
  on the CUT line while the antenna is down still works, and then SAVE
  doesn't ask.
- SAVE stays on the curve: the chart's unit line says "SAVED #n" until the
  next key or tap (it used to jump to Saved Results).
- Saved Results' MENU key is BACK, to the curve (to the main menu with no
  band yet). The trim summary's keys are BACK (the curve) and SAVED (the
  list).

- The cut keypad (from SAVE or the CUT line) is titled AMOUNT CHANGED, starts
  at 0 (typed over; 0 means nothing changed), and its UNITS key switches
  between cm and inches. The grey line names the unit. The unit is kept on
  the card (a byte after the rates in LOG/RATES.BIN) and used on the CUT
  line and in the summary. The log stays in cm.

- SAVE asks what was changed after every SAVE on the band but its first, even
  when the earlier SAVE had no usable dip (the cut is then logged, not learned).
- The amount is checked against the dip's move. If the dip went the wrong way
  (up after ADDED, down after CUT), or more than 3x more or less than that amount
  should move it, the keypad says so. Fix the number, enter 0 if nothing was
  cut (a mounting change), or press the same key again to keep it (not learned).
- Learned rates are blended, not replaced: half old and half new, a quarter if
  the new one is far off. The first one is blended with the physics estimate.
  A rate is only learned within 3x of the estimate (it was 5x).
- The trim summary no longer has the "take a photo" line at the bottom.

- SAVE finds the dip: if it is off an edge of the view, SAVE slides the view
  that way a quarter at a time (as far as the calibration reaches), the axis
  line saying FINDING THE DIP, then saves (and asks) as usual. Any key or tap
  stops it. If the dip is beyond the calibration it saves with no dip.

Part A free now: 11,376 bytes. Fixed RAM: 26,656 of 32,768. Fixed RAM: 24,960 of 32,768.

The live simulator previews these (built with `-DJDS_SIM_TRIMS`); upstream's
scripted tests build without them, so they still check the full DipStick.

## Tools (PC only, nothing goes onto the H4)

| Addition | Files | Hooks in upstream files |
|---|---|---|
| One command for all checks: firmware build, part A / part B / RAM sizes, upstream's simulator and host tests, the JDS tests | `tools/jds_check.sh` | none |
| Interactive simulator: the H4 screen in a window, a simulated antenna you can cut, feedline, an H4 front end from recorded raw readings, the firmware's calibration maths | `tools/sim/jds_live.c`, `jds_build.sh`, `JDS-SIM.md` | `tools/sim/dt_sim.c`: two function pointers (`jds_port1`, `jds_cal_terms`), used in `raw_reading()`, `sim_sweep()` and `cal_done()`; `main()` left out when `JDS_LIVE` is defined. Unset, the scripted tests run as before. |
| Simulated SD card: FatFs calls on a folder (`tools/sim/sdcard/`) | `tools/sim/jds_sdcard.c`, `jds_sdcard_test.c` | none |

To turn the simulator hooks off: they do nothing unless `jds_live.c` sets them.

## Known differences on this build machine (Ubuntu 26.04, gcc 15)

- Golden screenshot `107_loss_gain` differs from upstream's CI. The test sweeps a
  perfectly flat gain, so every point ties for "most gain", and the frequency
  shown is decided by floating-point rounding. CI (Ubuntu 24.04) passes.
- `import_test.c` needs `-fpermissive` with gcc 14 and later.
- The ARM toolchain is 14.2; upstream names 13.2.
