# JDS fork: feature plan

The plan for K1KFX's additions to DipStick DT-2.01 on the NanoVNA-H4. Each
feature is an addition. What is removed to make room is listed in 4.0. Built and checked in the
simulator first (`tools/sim/JDS-SIM.md`), one checkpoint per feature. What is
actually built, and how to turn it off, goes in `JDS-CHANGES.md`.

Changes marked **(R)** came from reviewing RigExpert's critique of DipStick
(December 2026): the hardware and its calibrations limit what a number on the
screen can claim, so the features below say how good a reading is, and refuse
to suggest a cut when the reading can't support one.

## 4.0 Trim: make room (decided 2026-12-20)

The H4 has about 4.8 KB of free program space, not enough for 4.1 to 4.7. The
original "cut nothing" rule is replaced by this list, graded against how this
unit is used (HF wire antennas, VHF/UHF Yagis, Moxons and J-poles, RG-8X).
Each cut is a `JDS_TRIM_...` switch wrapped around DipStick's code, not a
deletion, so pulling upstream fixes stays manageable. Each is measured on its
own and listed in `JDS-CHANGES.md`.

Removed (D and F):
- Loss / Gain, Filter Check and the THRU calibration step
- Starter calibrations (every range is calibrated with your own kit)
- Bands: 160, 80, 60m; 6m; 1.25m, 33cm, 23cm; LoRa 433/868/915; Airband,
  MURS, Marine, CB. Kept: 40, 30, 20, 17, 15, 12, 10m, 2m, 70cm, GMRS, Custom.
- The LoRa/33cm calibration preset
- Three of the five themes (kept: Day, and one dark theme)
- 75 ohm reference, About QR codes
- Stars and the GOOD / OK / HIGH verdict, help screens (the club uses a stock
  DipStick unit)

Kept, but off the menus: Smith Chart, Coax Test, Tune Mode (C), and
Multi-band Scan (switching bands on Antenna Check does the same job).

Kept as they are (C+ and up): Choke Check (balun checks with 1 to 2
radials), Cable Check (the RG-8X's length and loss), Antenna Check, SWR Chart,
R + jX, Saved Results, Calibrate with This band only, HF ALL,
VHF/UHF and Everything, Custom range, Settings, SD backup.

## 4.1 + 4.2 SD calibrations by band and setup, made by BATCH CALIBRATE

A fresh start: no old `.cal` files are read or converted. Every SD calibration
is made by this firmware, so it knows exactly what each file holds.

- **BATCH CALIBRATE:** pick a setup and the bands (e.g. 40, 30, 20, 17, 15,
  12, 10m; or 2m, 70cm, GMRS). OPEN is swept on every band, then SHORT on every
  band, then LOAD on every band: three connector swaps in all, not three per
  band. 201 points per band, each covering band ± margin (4.3). DipStick's
  wrong-part checks run at every step, on every band. One file per band.
- Files on the SD card, one per band and setup: `CAL/<BAND>_<SETUP>.cal`
  (e.g. `CAL/20M_RG8X50.cal`). The same record DipStick already writes for
  its SD backup (`properties_t`, with its magic number and checksum).
- **Setups are named by what sits between the H4 and the antenna**, e.g.
  `PORT`, `PIGTAIL`, `RG8X 50'`, `RG8 10'`, `KMR400 40'`. Any name can be
  added; the SETUP list shows the ones found on the card.
- **SETUP key** after choosing a band: the setups. A band with no file for the setup shows
  NO CAL, with a key into BATCH CALIBRATE for it.
- **Banner** on every measuring screen: the setup, the file and **(R)** how
  good the calibration is, e.g. `RG8X 50' · 20m · 25 kHz step`, so it is always clear which cable
  the calibration was made through.
- Loaded into RAM. DipStick's internal flash slots and its own calibration
  wizard work exactly as before; this is in addition.

## 4.3 Band margin and targets

- Margin: 5% of the band's centre frequency beyond each edge (decided
  2026-12-21; e.g. 10m 27.0 to 31.1 MHz, 2m 136.7 to 155.3 MHz). A card file
  made for another range is not used (NO CAL until calibrated again).
- ZOOM (decided 2026-12-21): WIDE (5%) to find the dip, BAND (band + 10% of
  its width) for the last trims. BAND views have their own calibration; HF WIDE
  views share HF-W.cal (interpolated, marked ROUGH); 2m/70cm/GMRS each have a
  -W.cal. Batch Calibrate makes them all in its three passes.
- MODE (decided 2026-12-21): BAND (centre), SPLIT, DATA, VOICE from the US
  General class band plan; replaces the per-band targets.
- **(R) The sweep and its calibration cover exactly the same range** (band ±
  margin, the same points), so the normal view uses calibrated points directly
  and nothing is interpolated.
- Band shaded, margin shown distinctly on the charts.
- Per-band targets on the SD card: 10m 28.300, 12m 24.930, 15m 21.200,
  17m 18.110, 20m 14.150, GMRS 462.600 MHz. 40m, 30m, 2m, 70cm: to be decided.

## 4.4 Antenna Check, dip first

- Big readout: best SWR and its frequency, then "X kHz below/above target".
- Rows: SWR at target, Z at dip, band-edge SWR. The 2:1 width row goes
  (band-edge SWR says enough). DipStick's other rows stay reachable.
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

## 4.6 PAN: the jog slides the sweep (replaces WIDE / FOLLOW)

- On Antenna Check the jog slides the sweep window left or right, in steps of
  about half a window, so a dip off the edge is found by rolling the wheel. The
  lowest point on screen is marked, with its frequency. No automatic WIDE or
  FOLLOW modes.
- Today the jog there nudges the TARGET. With saved per-band targets (4.3) that
  is rarely needed; the TARGET row is still set by tapping it (keypad).
- Off the edge of the band's own calibration, the sweep uses the widest
  calibration that covers it (the setup's wide HF file, else HF ALL or
  Everything) and shows an orange ROUGH banner.
  - **(R)** The firmware measures, from the calibration itself, how far the
    cable turns the phase between two calibration points. Too far (for example
    DipStick's VHF/UHF preset through 50 ft of RG8X: about 96° per point)
    means it marks the lowest point but gives no cut number.
- Push (or a key) jumps back to the band's own window and calibration.
- A dip at the very edge of the sweep, with the curve still falling, is shown
  as "DIP BELOW 27.15 MHz ◀" (or above) rather than as a false best SWR.

## Status (2026-12-21)

Built and tested in the simulator: 4.0 to 4.7. Some in simpler form than
planned below, by choice:
- no antenna profiles; the cut calculator learns cm-per-MHz per band;
- no match warnings; SWR colour instead;
- PAN by < > keys, not the jog.

Next:
- review (Fable);
- first test on the H4 (JDS-H4-TEST.md), only after an OK in the chat.

Later: Tune Mode; Choke Check bands.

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
