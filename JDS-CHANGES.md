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

Part A free with all four: 15,740 bytes.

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
