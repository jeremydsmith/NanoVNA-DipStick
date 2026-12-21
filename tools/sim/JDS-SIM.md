# JDS live simulator

An interactive window running the real DipStick H4 code, with a simulated
antenna you can cut, the feedline, and an SD card that is a folder.

## Build and run (Ubuntu, or WSL on Windows)

One-time setup: `sudo apt install build-essential libsdl2-dev`

```
cd tools/sim
./jds_build.sh
./jds_live              # --scale 1 for a small screen, --fresh for a new H4
```

From Windows PowerShell:
`wsl -d Ubuntu-26.04 --cd "<repo>/tools/sim" -- ./jds_live`

Calibrations and settings are kept in `live_state.bin` between runs (delete it,
or use `--fresh`, to start as a new H4). The SD card is `sdcard/`. Screenshots
(P) go to `out/live_NNN.png`.

## Keys

| H4 | |
|---|---|
| Mouse click | touch |
| Arrows | jog |
| Enter / Space | jog push |
| Esc | long push (BACK) |
| F1 to F5 | the soft keys, left to right |
| 0-9 . Backspace | the keypad screens |

| Simulation | |
|---|---|
| Tab / Shift+Tab | next / previous antenna case (resets its length) |
| C / X | cut / add 1 cm (with Shift: 0.2 cm) |
| R / Shift+R | R at the dip +5 / -5 ohm |
| Q / Shift+Q | sharper / broader dip |
| F | feedline: PORT, PIGTAIL, RG8X 50FT |
| A O S L N T | on the end of the feedline: antenna, open, short, load, nothing, THRU |
| Z | noise on / off |
| D | SD card in / out |
| P or F12 | screenshot |
| Ctrl+Q | quit (saves the state) |

Antenna cases: 10m dipole cut long (26.1 MHz), 10m near target (28.09), 20m
vertical (14.16, SWR 1.15), 2m Yagi (146.5), GMRS J-pole (462.6). Each is
f (MHz) = K / (L + c), a series resonance with R and Q set per antenna.

## What is real and what is not

- The screens, menus, calibration wizard, wrong-part checks and analysis are the
  firmware's own code.
- PORT 1 readings come from raw OPEN, SHORT and LOAD readings recorded on a
  real H4 (dt_sim.c's table), and calibrations are applied with main.c's maths.
  So a calibration at the end of the coax removes it, and a PORT calibration
  shows the coax's loss and phase, as on the unit.
- Not simulated: the USB shell, timing, battery, the real SD card driver.

## Scripted runs

`./jds_live --play "key:Return part:open key:Return shot:name"` runs without a
window. Actions: `key:NAME[+shift|+ctrl]` (SDL key names), `tap:X,Y`,
`sweep[:N]`, `shot:NAME`, `ant:N`, `feed:N`, `len:CM`,
`part:open|short|load|antenna|nothing|thru`. `JL_TRACE=1` prints the screen
and its keys after each action.

## Tests

`tools/jds_check.sh` runs upstream's CI checks and the JDS tests.
