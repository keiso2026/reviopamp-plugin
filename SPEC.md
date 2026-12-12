# ReviOpAmp - Specification v0.1 (draft)

Status: APPROVED by the user on 2026-12-12, all 7 decision points
in section 7 as recommended (★). v1.0.0 source implementation
COMPLETE and verified locally on Linux 2026-12-12 (57/57 DSP
checks, UI capture, CPU bench - see PROGRESS.md). Mac build
SUCCEEDED on GitHub Actions 2026-12-12 (keiso2026/reviopamp-plugin,
artifact ReviOpAmp-macOS, vtool minos Intel 10.13 / Apple Silicon
11.0 all formats). DAW check by the user still required.
Date: 2026-12-12

## 1. Basic Information
- Name: ReviOpAmp
- Series: Revi (standalone saturator)
- Type: op-amp stage saturator. Models the audible non-idealities
  of classic op-amps (NE5532 / JRC4558 class / TL072 / 741 / LM308
  class) as a behavioural model, not a transistor-level SPICE
  simulation. The product name and GUI do not use any manufacturer
  trademark; the type selector shows part numbers only, as
  descriptive labels for personal use (approved 2026-12-12).
- Vendor: keiso (internal metadata only. GUI shows the plugin name only)
- Manufacturer code: Keis (unchanged) / Plugin code: ROPA
- Formats: VST3 / AU / Standalone, JUCE 8.0.10, GitHub Actions
  (macos-15-intel; if that runner fails to start, do not re-queue the
  same runner indefinitely)
- Minimum macOS: Intel 10.13 or later / Apple Silicon 11 or later,
  fixed in both CMakeLists.txt (before project()) and the workflow;
  verified with vtool after the build. An empty/unparseable vtool
  result counts as unverified, not passed.
- Universal binary (do not switch to Intel-only)
- Bundle ID: com.keiso.reviopamp
- Repository (planned, not created yet): keiso2026/reviopamp-plugin (Public, needed
  for free GitHub Actions builds)
- Version display: small version label in the bottom-right corner of
  the GUI, taken from the project version definition (no hard-coded copy)
- Licence: AGPLv3 from the start (LICENSE file and README licence
  section, same as all other keiso plugins)

## 2. Concept / what is modelled

A single op-amp gain stage, driven into its non-ideal region.
The point of the plugin is comparing op-amp types under identical
conditions: same circuit, same supply, same drive - only the
device changes. That comparison is impossible with hardware
without swapping parts, and it is exactly where the folklore
("4558 is warm", "5532 is clean") can be checked by ear.

Modelled per type (behavioural, table-driven):
- Slew rate limiting (stateful, in volts/second)
- Closed-loop bandwidth from gain-bandwidth product: the more
  Drive (closed-loop gain), the earlier the top rolls off.
  This is where slow parts go dark at high gain.
- Output saturation against the supply rails, with per-type
  softness and top/bottom asymmetry, plus a short saturation
  recovery ("sticking") time after deep clipping.
- Open-loop nonlinearity residue: distortion that rises with
  frequency and level even before clipping, per type.
- Input-referred noise level (optional, default OFF).

Explicitly NOT modelled in v1.0: transistor-level behaviour,
input bias current / offset drift, common-mode limits, output
current limiting into low loads, thermal effects, and any
specific product circuit (no Tube Screamer / Rat / console
channel emulation - the surrounding circuit is a plain
non-inverting gain stage so the device itself is what changes).

Level calibration (fixed, stated here so Drive means something):
0 dBFS peak = 10 V peak at the op-amp output reference. A typical
-12 dBFS peak signal is therefore about 2.5 V peak before Drive.
With a 9 V supply (effective swing about +/-3.5 V) that already
approaches saturation; with +/-15 V (swing about +/-13 V) it
stays clean until Drive pushes it there.

## 3. Signal flow / DSP
```
In -> Bias offset -> closed-loop gain (Drive)
   -> bandwidth pole (fc = GBW / gain, capped)
   -> slew limiter (volts, stateful)
   -> saturation (rail-dependent, asymmetric)
   -> saturation recovery smoothing
   -> DC blocker -> level compensation (Comp) -> Output
   -> Mix with dry -> Out
   (noise, when ON, is injected at the input of the stage)
```
- Stereo: dual mono, fully independent per channel (noise
  decorrelated). No linking - saturation has no shared detector.
- Sample rates: 44.1 kHz to 192 kHz (coefficients recomputed per rate)
- Oversampling: 4x fixed around the whole stage (approved 2026-12-12).
  The model itself is cheap; the oversampling is the CPU cost,
  same shape as ReviTape's measured load profile. CPU is measured
  on Linux at implementation time and reported; if it is heavy,
  dropping to 2x is a spec change to agree with the user, not a
  silent change.
- Latency: reported honestly to the host.
- Denormal protection included.
- ON/OFF: about 40 ms crossfade, DSP keeps running while bypassed
  (common rule for all keiso plugins; this is an effect, so the
  ON checkbox stays).
- Parameter smoothing: a few ms on every parameter that affects
  the sound, so moving it while playing does not click. Type and
  Supply changes crossfade the model coefficients over about
  20 ms so switching while playing does not click either.

### 3.1 Per-type initial values (datasheet typicals, to verify)
| Type | Slew (V/us) | GBW (MHz) | Noise (nV/rtHz) | Character notes |
|---|---|---|---|---|
| 5532 | 9 | 10 | 5 | clean, fast, low noise; saturates late and hard-ish |
| 4558 | 1.0-1.7 | 3 | 8 | soft saturation, audible slew softening at level |
| TL072 | 13 | 3 | 18 | JFET: fast slew but modest GBW, higher noise |
| 741 | 0.5 | 1 | 20 | slow and dark at gain, gritty, slow recovery |
| 308 | 0.3 | 1 | 30 | slowest slew; the extreme case, very soft top |

These are starting points from datasheet typical values.
Manufacturer variants differ (e.g. JRC vs TI 4558 slew), so the
final numbers are tuned by measurement (section 9) and by ear,
and the table in the source states which datasheet each value
came from.

## 4. Parameters
| Parameter | Range | Default | Notes |
|---|---|---|---|
| Type | 5532 / 4558 / TL072 / 741 / 308 | 5532 | selector, coefficient crossfade on change |
| Supply | 9 V / +/-12 V / +/-15 V / +/-18 V | +/-15 V | sets rail swing and saturation point |
| Drive | 0 to +36 dB | +6 dB | closed-loop gain; also lowers bandwidth via GBW |
| Bias | -50 to +50 % | 0 % | DC offset into the stage, even harmonics; DC-blocked after |
| Character | 0 to 200 % | 100 % | scales the non-idealities (slew / bandwidth / distortion residue); 0 % is near-ideal, 200 % exaggerates type differences |
| Noise | ON/OFF | OFF | per-type noise level, decorrelated stereo |
| Comp | ON/OFF | ON | Slow RMS auto-level matching wet to dry, so type/supply/Drive comparisons are level-matched (equals 1/gain when clean; boosts back up when crushed, where static 1/gain would make the ceiling vanish) |
| Mix | 0-100 % | 100 % | insert effect; parallel saturation via Mix |
| Output | -24 to +12 dB | 0 dB | |
| ON/OFF | - | ON | 40 ms crossfade |

Not in v1.0: Tone/EQ section (approved 2026-12-12), specific product
circuits (overdrive pedal voicing, console channel), transistor-
level simulation, input impedance / guitar pickup loading,
mid-side mode.

## 5. Presets (10 or more from v1.0 - standing user rule)
Factory presets, applied only on selection. A preset sets Type /
Supply / Drive / Bias / Character / Noise; it does not touch Mix /
Output unless stated (Parallel Crush is the stated exception).
Comp stays as the user set it.
1. Init - 5532, +/-15 V, Drive +6, Bias 0, Character 100, Noise OFF
2. Clean Console - 5532, +/-18 V, Drive +3, Character 100
3. Mix Bus Glue - 5532, +/-15 V, Drive +10, Bias +10
4. Vocal Edge - 4558, 9 V, Drive +12, Bias +15
5. Pedal Push - 4558, 9 V, Drive +24, Character 120
6. Soft Top - 4558, +/-12 V, Drive +18, Character 150
7. JFET Clean - TL072, +/-15 V, Drive +8, Character 100
8. Dark Vintage - 741, +/-12 V, Drive +16, Bias +20
9. Slow Slew - 308, 9 V, Drive +20, Character 130
10. Bass Thick - 4558, +/-15 V, Drive +12, Bias +35
11. Drum Smash - 741, 9 V, Drive +30, Character 150
12. Parallel Crush - 308, 9 V, Drive +32, Character 160, Mix 40 %
13. Master Polish - 5532, +/-18 V, Drive +4, Character 70

Plus the series-standard features (standing user rule, 2026-12-03),
already in the template code - do not re-implement:
- User presets: save current settings under a user-given name, shown
  in the same preset menu below a separator as "User: <name>", with
  save / delete. Stored as one JSON file per preset in the user's
  application data folder under keiso/ReviOpAmp/User Presets.
  No file IO on the audio thread.
- A/B comparison: two snapshots A and B, edits auto-kept in the
  selected side, one-button toggle, A->B copy button (label ">",
  ASCII, 28 px), contents stored in the plugin state so they survive
  DAW project save/load.

## 6. GUI (draft)
```
+--------------------------------------------------------------+
| ReviOpAmp                          [preset menu] [A/B] [>]   |
| Type:  [5532][4558][TL072][741][308]    Supply: [9V][+-12]  |
|                                          [+-15][+-18]        |
|   Drive     Bias    Character    Mix     Output    [meter]   |
|    ( )       ( )       ( )       ( )       ( )                |
| Noise [ ]   Comp [ ]   ON [x]                      v1.0.0    |
+--------------------------------------------------------------+
```
- Title: "ReviOpAmp" only (no developer name, no trademark).
- Window size: about 680 x 420 - verify the layout budget
  arithmetically before the build so nothing overflows
  (FM Synth lesson). Type/Supply as segmented buttons so the
  comparison workflow is one click per change.
- A small output meter, and a "Sat" indicator showing how deep
  into saturation the stage is (helps level-matched comparison).

## 7. Decision points （決定ポイント）
The user approves the spec by answering these. Recommended options
are marked ★.
1. Name / plugin code / GUI labels: ReviOpAmp / ROPA, type
   selector shows part numbers (5532 etc.) ★ as proposed
2. Types: 5 types including 308 (slowest, most character) ★ /
   4 types without 308
3. Oversampling: 4x fixed ★ / selectable 2x-4x (latency changes
   when switched) / 2x fixed (lighter, more aliasing at high Drive)
4. Comp (Drive-linked level compensation): default ON ★ /
   default OFF / no Comp, Output manual only
5. Character knob (0-200 % exaggeration of non-idealities):
   include ★ / omit, datasheet values only
6. Tone section: not in v1.0 ★ / add a simple tilt Tone knob
7. Noise: toggle, default OFF ★ / always on at per-type level /
   no noise modelling

## 8. Standard features checklist （標準搭載チェックリスト）
All of these come from ~/workspace/vst-template/ - tick when verified
in this plugin's source, do not rewrite them:
- [x] Started from the template copy (placeholders all replaced)
- [x] User presets (save / delete, "User: <name>") - template code
- [x] A/B comparison + A->B copy (">" 28 px) - template code
- [x] ON/OFF ~40 ms crossfade, DSP runs while bypassed - template code
- [x] GUI title is the plugin name only; version label bottom-right
      from the project version - template code
- [x] 10 or more factory presets
- [x] Mix default 100 % (insert effect, not a send reverb)
- [x] AGPLv3 LICENSE + README licence section
- [x] README 手順 1-5 with copy-paste xattr commands (real paths)
- [x] Deployment target 10.13 in CMakeLists (before project()) and
      in the workflow; vtool check fails on empty values

## 9. Verification before delivery
- Linux local build first (VST3 / Standalone) as a code check only.
- DSP tests (Test/TestMain.cpp): the generic skeleton checks plus
  this plugin's core behaviour, measurable in numbers:
  - slew limiting: measured maximum output slope matches the
    type's slew rate within tolerance, per type
  - bandwidth: -3 dB frequency at Drive +20/+40 dB follows
    GBW/gain per type
  - saturation ceiling follows Supply (9 V clips far earlier
    than +/-18 V at equal Drive)
  - distortion ordering at equal conditions: 741/308 > 4558 >
    5532 THD at high frequency and level
  - Bias produces measurable 2nd harmonic and no DC at output
  - Character 0 % is near-ideal (THD floor), 200 % exaggerates
  - Comp keeps loudness roughly constant over Drive, clean and saturated
  - Mix 0 % is bit-transparent dry; bypass crossfade click-free
  - editor sequences: preset select / edit / reselect restores,
    menu reopen after selection, Type/Supply switching while
    playing does not click
- CPU load measured on Linux and reported in numbers (the user
  found ReviTape full version too heavy; do not ship a surprise).
- Optional, not a v1.0 blocker: offline SPICE (ngspice) comparison
  of THD vs frequency/level to tune the table values.
- UI capture at the Linux check: render the editor without a window
  frame to ui-capture.png in the project folder, present it in this
  chat, and check the capture itself for overflow / overlap /
  clipped labels (standing rule, 2026-12-07).
- GUI layout budget verified arithmetically before the Mac build.
- Mac build on GitHub Actions (only on the user's separate
  instruction); vtool minos reported separately for Intel and
  Apple Silicon.
- Artifact confirmed to contain VST3 and AU before delivery.
- DAW check by the user is still required after delivery; do not call
  the plugin finished before that confirmation.
