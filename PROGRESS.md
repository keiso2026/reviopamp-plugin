# ReviOpAmp - Progress

## 2026-12-12 - spec approved, v1.0.0 source implementation

- Spec draft v0.1 (SPEC.md) presented in the dedicated side chat
  and APPROVED by the user with "おすすめのまま進めて": all 7
  decision points as recommended - name ReviOpAmp / code ROPA /
  part-number labels in the GUI, 5 types including 308, 4x
  oversampling fixed, Comp default ON, Character knob included,
  no Tone section, Noise toggle default OFF.
- Started from the shared template (~/workspace/vst-template/)
  copied into ~/workspace/vst-reviopamp/ (existing SPEC.md kept);
  all placeholders replaced (grep for `__...__` is clean outside
  SPEC.md). Bundle com.keiso.reviopamp, VST3 category
  Fx Distortion, deployment target 10.13 in CMakeLists (before
  project()) and in the workflow, AGPLv3, README in the standard
  style (手順 1-5, copy-paste xattr with real paths, Automator
  folder-action explanation).

### What was implemented
- PluginDSP.h: behavioural op-amp stage model, internal volts
  (0 dBFS peak = 10 V). 4x oversampling fixed (JUCE
  Oversampling, 2 stages, polyphase IIR, max quality), latency
  4 samples at 48 kHz reported to the host. Dual mono.
  - Type table (5532 / 4558 / TL072 / 741 / 308): slew, GBW and
    noise density from datasheet typicals (4558 = NJM4558
    1.0 V/us, not TI's 1.7); knee width / asymmetry / residue /
    recovery tau are voicing values ordered by device age.
  - Chain: Bias offset -> closed-loop gain (Drive) -> bandwidth
    pole (fc = GBW/gain) -> cubic distortion residue with HF
    emphasis -> slew limiter -> asymmetric soft-knee rail
    saturation (swing 3.5 / 10.5 / 13 / 16 V per Supply) ->
    saturation recovery smoothing -> 10 Hz DC blocker -> Comp.
  - Character 0-200 % scales the non-idealities (0 % near-ideal:
    slew/bandwidth x50, no residue/recovery, hard knee; rail
    saturation always stays).
  - Bias is an operating-point shift as a fraction of the rail
    swing at the output, injected at the input scaled by 1/gain
    so its effect is consistent across Drive.
  - Noise: per-type input-referred hiss, decorrelated stereo.
    Voicing scale 10 uV per nV/rtHz (documented exaggeration;
    physical 20 kHz integration would be inaudible).
  - Parameter smoothing inside the DSP: knobs ~5 ms, Type /
    Supply / Comp / Noise coefficients crossfade ~20 ms.
  - Meter taps: output peak + saturation depth (atomics).
- PluginProcessor: parameters type / supply / drive / bias /
  character / noise / comp on top of the template skeleton
  (user presets, A/B + ">" copy, ~40 ms bypass crossfade with
  ON checkbox - this is an effect). 13 factory presets exactly
  as SPEC section 5; presets set Type/Supply/Drive/Bias/
  Character/Noise only, Parallel Crush also sets Mix 40 %;
  Mix/Output/Comp otherwise untouched.
- PluginEditor: 680x420 window; title, preset menu + A/>/B + ON,
  Type (5) and Supply (4) segmented buttons, knob row
  Drive/Bias/Character/Mix/Output, Out meter + Sat bar,
  Noise/Comp toggles, "0 dBFS = 10 V peak" hint, version label
  bottom-right. Arithmetic layout budget in the
  PluginEditor.cpp header comment.

### Interpretation choices (recorded per the standing rule)
1. **Comp is a slow RMS auto-level, not static 1/gain.** The
   SPEC said "Drive-linked output compensation"; implemented
   literally as 1/gain, the saturated ceiling falls as Drive
   rises (9 V / Drive +24 peaked at 0.022 for a 0.5 input, so
   presets like Pedal Push would nearly vanish - caught by the
   meter test). Comp now matches wet RMS to dry RMS (linked
   stereo, ~150 ms detectors, ~100 ms gain smoothing, held in
   silence, clamped 0.01-4x, starts at 1/gain). Clean it equals
   1/gain; crushed it boosts back up. SPEC section 4 wording
   updated to match. Side effect to know: after a preset/Drive
   change the level settles over ~0.2-0.3 s.
2. Noise scale exaggerated (above) so the toggle is audible
   with Comp on; still default OFF, all presets Noise OFF.
3. Test harness: the template's bypass/Mix transparency checks
   used a 4800-sample reference against 5120 rendered samples
   (whole 512-blocks), reading past the reference; changed to
   5120 in both places. No DSP change involved.

### Verification (Linux local check)
- Build: VST3 / Standalone / Test / Capture all build clean
  (Release, JUCE 8.0.10; only pre-existing template/JUCE
  warnings). Logs: configure.log, build-final.log.
- DSP tests: **57 checks, 0 failures** (test.log). Highlights:
  - Slew measured exactly at datasheet values for all 5 types
    (9.00 / 1.00 / 13.00 / 0.50 / 0.30 V/us, DSP-direct at
    1.92 MHz with OS off via the test hook).
  - Bandwidth: gain ratio at fc = GBW/gain is 0.750-0.758 for
    741 / 4558 / 5532 at Drive +36 (expect ~0.707 for a
    one-pole; the residue/slew path accounts for the rest).
  - Ceilings: 9 V peak 0.362 (3.5 V swing), +/-18 V passes
    10 V peak at 0.998, +/-15 V Drive +12 ceiling 1.301
    (13 V swing).
  - THD (1 kHz, Drive +20, +/-15 V): 5532 0.0062 %,
    TL072 0.0187 %, 4558 0.0311 %, 741 0.0936 %, 308 0.1250 %.
  - Character (741): THD 0 % -> 0.00000 %, 100 % -> 0.0936 %,
    200 % -> 0.1879 %.
  - Bias +35 raises 2nd harmonic 0.81 % -> 5.96 %, output DC
    mean 0.000000.
  - Comp: Drive +6 vs +24 small-signal RMS identical
    (0.00707); saturated (4558/9 V/+24) wet RMS 0.3534 vs
    dry 0.3536.
  - Noise RMS in silence (Drive +36, Comp on): off 0,
    5532 2.49e-06 (-112 dBFS), 308 1.22e-05 (-98 dBFS).
  - Type/Supply switch while playing: max sample delta 0.110
    (no click). Mix 0 % and bypass are dry-transparent.
  - All 13 presets finite, worst peak 0.636 (input amp 0.3);
    extremes finite/bounded; finite at 44.1/96/192 kHz;
    state round-trip; snapshot/A/B/user-preset template checks.
  - Editor sequences through the real menu path: open menu ->
    select Pedal Push (values applied) -> edit Drive -> reopen
    and reselect same preset (values restored) -> reopen and
    dismiss (nothing changes); menu open count 3 (no latch).
- CPU bench (`ReviOpAmpTest --bench`, bench.log): 20.0 s of
  48 kHz stereo in 729.7 ms = **3.65 % of one core** on this
  Linux box (27.4x realtime), 4558/9 V/Drive +18/Noise on.
  For scale, ReviTape Lite's 2x core was ~4.0 % in its prep
  measurements; this 4x stage is in the same class.
- UI capture: ui-capture.png rendered at 680x420 (2x =
  1360x840) and visually checked - title "ReviOpAmp", preset
  "Init", A / ">" (28 px) / B, ON checked, Type row with 5532
  selected, Supply row with +/-15 selected, five knobs with
  value boxes (+6.0 dB / 0 % / 100 % / 100 % / 0.0 dB), Out
  and Sat meter bars, Noise unchecked / Comp checked, hint
  text, v1.0.0 bottom-right. No overflow, overlap or clipped
  labels. (Drive thumb sits near the left edge but inside the
  window; bottom strip has ~30 px spare per the budget.)

### Final state (source phase)
- v1.0.0 source implementation COMPLETE and verified locally
  (Linux build of VST3 / Standalone / test / capture targets,
  57/57 checks, UI capture, CPU bench).

## 2026-12-12 - v1.0.0 Mac build

- On the user's "ビルドして" instruction, created the public
  repository keiso2026/reviopamp-plugin via the signed-in
  browser and uploaded the 14 source files (5 commits by
  directory, workflow file last so Actions ran once on the
  complete tree; final commit b29850d).
- GitHub Actions Run #1 (macos-15-intel) SUCCEEDED in 9m 9s:
  https://github.com/keiso2026/reviopamp-plugin/actions/runs/48964663879
- Artifact ReviOpAmp-macOS (12.6 MB) downloaded and verified
  locally: contains ReviOpAmp.vst3 and ReviOpAmp.component.
- vtool minos, all formats (VST3 / AU / Standalone):
  Intel 10.13 / Apple Silicon 11.0. No unverified values.
- This status update (README/SPEC/PROGRESS) rides a follow-up
  commit; the resulting latest Run is the delivery target.
- DAW check by the user still pending; voicing values
  (knee/asymmetry/residue/recovery, noise scale, Comp
  behaviour) are first guesses to tune by ear then.
