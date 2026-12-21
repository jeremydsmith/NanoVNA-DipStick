# JDS fork: feature plan

The plan for K1KFX's additions to DipStick DT-2.01 on the NanoVNA-H4. Each
feature is an addition: nothing of DipStick is removed. Built and checked in the
simulator first (`tools/sim/JDS-SIM.md`), one checkpoint per feature. What is
actually built, and how to turn it off, goes in `JDS-CHANGES.md`.

Changes marked **(R)** came from reviewing RigExpert's critique of DipStick
(December 2026): the hardware and its calibrations limit what a number on the
screen can claim, so the features below say how good a reading is, and refuse
to suggest a cut when the reading can't support one.

## 4.1 SD calibrations by band and setup

- `.cal` files on the SD card, one per band and setup:
  `<BAND>_<SETUP>[_<VARIANT>].cal`, plus an optional `SETUPS.TXT` that maps
  existing file names to band and setup, so nothing has to be renamed.
- SETUP key after choosing a band: a grid of setups (PORT, PIGTAIL, RG8X 50FT,
  and any others on the card). A missing one shows NO CAL with a CALIBRATE key
  that runs open, short and load for that band and saves to that file name.
- Banner on every measuring screen: the setup, the file and **(R)** how good the
  calibration is, e.g. `via RG8X 50FT · 20M_RG8X50.cal · own cal · 25 kHz step`.
- Loaded into RAM. The internal flash slots work exactly as before.
- **First test:** do the existing files load (record size, `PROPERTIES_MAGIC`,
  checksum)? If only the checksum fails, accept files from the calibration folder
  and say so.
- **(R) 401-point files.** Stock NanoVNA-D on the H4 most likely saves 401-point
  calibrations; DipStick holds 201. If so: convert by keeping every other point
  (exact for 401 points), written as new files. The originals are never changed.

## 4.2 Batch calibration per setup

One setup and a list of bands (e.g. 40, 30, 20, 17, 15, 12, 10m; or 2m, 70cm,
GMRS), 201 points each. OPEN on every band, then SHORT, then LOAD: three
connector swaps, one file per band. DipStick's wrong-part checks at every step.

## 4.3 Band margin and targets

- Per-band margin, default ±500 kHz, editable per band.
- **(R) The sweep and its calibration cover exactly the same range** (band ±
  margin, the same points), so the normal view uses calibrated points directly
  and nothing is interpolated.
- Band shaded, margin shown distinctly on the charts.
- Per-band targets on the SD card: 10m 28.300, 12m 24.930, 15m 21.200,
  17m 18.110, 20m 14.150, GMRS 462.600 MHz. 40m, 30m, 2m, 70cm: to be decided.

## 4.4 Antenna Check, dip first

- Big readout: best SWR and its frequency, then "X kHz below/above target".
- Rows: SWR at target, Z at dip, band-edge SWR. DipStick's other rows stay
  reachable.
- **(R) The dip comes from a curve fitted around the lowest points**, not the
  single lowest point: steadier on the noisy UHF bands, and finer than one step.
- **(R) Precision follows the calibration:** SWR to one decimal on a STARTER or
  ROUGH calibration, two on your own band calibration.

## 4.5 Cut calculator that learns

- Antenna profile on the SD card (`ANT/<name>.txt`): name, starting length, what
  the length means, and **(R) its type**:
  - *simple*: dipole, vertical, Yagi driven element, J-pole radiator. First
    cut by the rule new = old × f_measured ÷ f_target; show the full cut and
    suggest 80% of it, in cm per side.
  - *loaded, trapped, loop, multiband or coupled (e.g. Moxon)*: no first-cut
    rule. It asks for a small test cut, then suggests from what it learned.
    Multiband profiles warn that a cut moves the other bands too.
- CUT IN key: number pad prefilled with the suggestion, jog in 0.5 cm steps,
  negative = lengthened, re-sweeps after OK.
- Learning: fit f = K / (L + c) to the antenna's history; show "rate learned
  from last cut".
- Safeguards:
  - Cuts measured on a ROUGH calibration count for less.
  - **(R) Nothing is learned, and no cut is suggested, on a STARTER
    calibration** (it came from another unit).
  - **(R) No cut number when the calibration is too coarse for the cable** (see
    4.6).
  - A dip that moved the wrong way, or far more than expected: warn, and learn
    from it only after confirmation.
  - UNDO removes the last entry.

## 4.6 WIDE / FOLLOW for a dip off screen

- Detect: best SWR at the sweep edge with the curve still falling. Show
  "DIP BELOW 27.5 MHz ◀" (or above) instead of a false best SWR.
- WIDE: a wider sweep on a wide calibration (your wide HF file for the setup,
  else DipStick's HF ALL or Everything), with an orange ROUGH banner.
  - **(R) The span is chosen so the calibration stays fine enough** for the
    cable, not a fixed ±25%. The firmware measures, from the calibration
    itself, how far the cable turns the phase between two calibration points.
    Too far (for example DipStick's VHF/UHF preset through 50 ft of RG8X: about
    96° per point) means it says so and shows a direction, not a cut number.
- FOLLOW: the window follows the dip after each cut. Once the dip is inside band
  ± margin, back to the normal view and the band's own calibration.

## 4.7 Trim log on SD

One CSV row per measurement or cut in `LOG/<antenna>.csv`: date and time, antenna,
band, setup, calibration file, length, cut, dip frequency, SWR at dip, R, X,
SWR at target, rough or precise. **(R)** Plus the calibration's quality (own,
starter; its step). A LOG key saves a reading without a cut.

## Throughout

- **(R) UHF through long coax.** At 462 MHz, 50 ft of RG8X loses about 4.3 dB
  each way: it hides a bad match and weakens the wrong-part checks. A setup like
  that gets a warning on 2m and up. (Your 2m, 70cm and GMRS files are PORT setups
  already.)
