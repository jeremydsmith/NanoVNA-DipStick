# K1KFX edition: first test on the real H4

Nothing here is done until you say "flash it" in the chat. Then we go
through it together, one part at a time.

What you need: the H4 and its USB cable, the SD card, a Windows PC with
dfu-util, the open / short / load set, your RG-8X 50' run, and an antenna
you can trim (a 10m or 20m dipole is ideal).

## 1. Back up the H4 (before anything else)

1. Put the H4 into update (DFU) mode: hold the jog push while switching it on.
   The screen stays dark.
2. Read the **whole** chip, 256 KB, into a file with today's date:

   ```
   dfu-util -d 0483:df11 -a 0 -s 0x08000000:262144 -U h4-backup-2026-12-21.bin
   ```

3. Check the file is exactly 262,144 bytes. Copy it to two places (PC and
   cloud). This file holds the factory calibration too. It is the way back to
   exactly how the unit is now.

## 2. Install

Only `build/H4.dfu` (or `build/H4.hex`). **Never a `.bin`**: a `.bin` covers
the stock factory-calibration slot between the two parts.

Two commands, the same as the Makefile's `flash` target. First, write both
parts:

```
dfu-util -d 0483:df11 -a 0 -D H4.dfu
```

Then leave update mode and start the firmware, by reading 4 bytes back with
`leave` (this writes nothing):

```
dfu-util -d 0483:df11 -a 0 -s 0x08000000:4:leave -U leave.tmp
```

The `.dfu` carries both parts with their addresses, and dfu-util erases and
writes only those pages. Before we run it I'll show you the two addresses
inside the file:
- part A at 0x08000000;
- part B at 0x08028000.

Neither touches 0x08023800–0x08028000.

## 3. Does it start

- [ ] Main menu shows, no DT badge, About has the K1KFX line.
- [ ] Settings has no ITU Region and no Reference row.
- [ ] Battery reads sensibly. Touch lands where you tap. If not: Settings,
      Touch calibration.

## 4. Calibrate on the card

1. SD card in, empty or with a `CAL/` folder only.
2. Calibrate: make the setup "RG-8X 50'", tick HF and VHF, go.
3. Open, then short, then load, at the far end of the RG-8X.

- [ ] It runs every file without asking again. Note the time it takes.
- [ ] Afterwards the card has `CAL/RG-8X 50'/`, with one file per band plus
      `HF-W.cal` and `2m-W.cal`.
- [ ] Switch off and on. The setup is still chosen, and the bands still show
      as calibrated.

## 5. Check the calibration is right

With the load still on the end of the coax:
- [ ] Antenna Check on 20m: SWR at target 1.0x, BEST SWR about 1.0, and the
      chart flat along the bottom.

With the open, then the short:
- [ ] "No load" / "Short" messages, not a dip.

Compare with stock DipStick on the same unit, if you have notes from it:
- [ ] Same dip within a few kHz on your antenna.

## 6. Antenna Check on a real antenna

- [ ] WIDE view: the dip is on the chart, CUT x.x cm shows with "estimate".
- [ ] ZOOM: BAND view, its own calibration, two decimals on SWR.
- [ ] ◀ / ▶ slide the chart. In BAND view, past the band it reads
      "BAND, ROUGH" and SWR goes to one decimal.
- [ ] On 40m, ◀ goes down to 6.000 MHz.
- [ ] Tap MODE: BAND, SPLIT, DATA, VOICE. The kHz line names each target.
- [ ] Tap the yellow band name: band list. Tap the yellow setup: setup list.
      BACK returns to Antenna Check.
- [ ] SAVE, change something, see the compare curve, then CLEAR.
- [ ] Jog in and out of the 3:1 and 2:1 lines; colours match SWR.

## 7. Trim with the cut calculator

1. Antenna up: measure, then SAVE (the "before"). Note the suggested cut.
2. Lower it and cut the legs.
3. Raise it, let the reading settle, SAVE (the "after"). It asks what you
   cut: type it per leg (UNITS switches cm and inches), press CUT. (Or enter it on the CUT line while the
   antenna is down; then SAVE doesn't ask.) Is the new dip
   where the estimate said, within about 20%? The CUT line now says
   "learned".
4. Repeat once; the second suggestion should land closer.
5. Switch off and on. It still says "learned" (rate kept on the card).
6. Saved Results, SUMMARY: photograph it. Each SAVE has a row with the cut
   before it and the rate it taught.
7. If you use a serial terminal: type `dtstack`. The stack still has room.
8. On the PC, open `LOG/TRIM.CSV` in a spreadsheet: one row per SAVE, with
   the cut before it and the date and time from the H4's clock.

## 8. Things that must still be safe

- [ ] Switch off, take the SD card out, switch on: Antenna Check still runs on
      the H4's own (Built-in) calibration, and nothing hangs.
- [ ] Card pulled while a setup is in use (the H4 on): the bands show NO CAL
      and each band change waits a moment for the card. Nothing hangs. Card
      back in: it reads again.
- [ ] Card out in the middle of Calibrate: an error message, no lock-up.
- [ ] Advanced, Calibrate in H4 still works and saves in the H4 as before.
- [ ] DipStick's own calibration-check warning still appears if a band is
      wrong.

## If anything goes wrong

DFU mode is in the chip and can't be erased, so the H4 can always be
brought back:
- **Go back to how it was:** `dfu-util -d 0483:df11 -a 0 -s 0x08000000:leave -D h4-backup-2026-12-21.bin`
  (this is the only `.bin` ever written: your own full backup, factory
  calibration included).
- **Go to stock DipStick DT-2.01:** its released `.dfu`.

Write down what you saw. A photo of the screen is the best bug report.
