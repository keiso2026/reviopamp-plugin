// Headless DSP sanity tests for ReviOpAmp (template skeleton).
// Build with -DREVIOPAMP_BUILD_TESTS=ON. The generic checks
// below cover the shared skeleton (bypass, finiteness, snapshots,
// user presets, A/B, preset count). Add this plugin's own DSP checks
// in the marked section - the core behaviour of the plugin is what
// needs testing most (see ReviComp 2A's optical-memory tests).
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <chrono>
#include "../Source/ParameterSnapshot.h"
#include <cmath>
#include <cstdio>
namespace {
constexpr double SR = 48000.0;
int failures = 0; int checks = 0;
void check (bool ok, const char* what) { ++checks; std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++failures; }
void setParam (ReviOpAmpAudioProcessor& p, const char* id, float v) { if (auto* pr = p.getValueTreeState().getParameter (id)) pr->setValueNotifyingHost (pr->convertTo0to1 (v)); }
float getParam (ReviOpAmpAudioProcessor& p, const char* id) { return p.getValueTreeState().getRawParameterValue (id)->load(); }
struct Run { double peak = 0, rms = 0; bool finite = true; double maxDiff = 0; };
// Renders a sine (amp 0 = silence), keeping the processor's DSP state
// across calls. If reference != nullptr, also tracks the max sample
// difference against it (for the bypass dry-only check).
Run render (ReviOpAmpAudioProcessor& proc, double seconds, double freq, double amp, long long& sampleIdx, const float* reference = nullptr)
{
    const int bs = 512; int blocks = (int) std::ceil (seconds * SR / bs); juce::AudioBuffer<float> buf (2, bs); juce::MidiBuffer m; Run r; double sum = 0; long long tot = 0;
    for (int b = 0; b < blocks; ++b) { buf.clear(); for (int n = 0; n < bs; ++n) { float s = (float) (amp * std::sin (2 * 3.141592653589793 * freq * sampleIdx / SR)); buf.setSample (0, n, s); buf.setSample (1, n, s); ++sampleIdx; } proc.processBlock (buf, m); for (int n = 0; n < bs; ++n) { float l = buf.getSample (0, n); if (! std::isfinite (l)) r.finite = false; r.peak = std::max (r.peak, (double) std::abs (l)); sum += (double) l * l; ++tot; if (reference != nullptr) r.maxDiff = std::max (r.maxDiff, (double) std::abs (l - reference[tot - 1])); } }
    r.rms = std::sqrt (sum / (double) std::max<long long> (1, tot)); return r;
}

// ---- ReviOpAmp test helpers ----
using Proc = ReviOpAmpAudioProcessor;
void configure (Proc& p, int type, int supply, float drive, float bias, float character,
                bool noise, bool comp, float mix = 100.0f)
{
    setParam (p, Proc::bypassParameterID, 0.0f);
    setParam (p, Proc::typeParameterID, (float) type);
    setParam (p, Proc::supplyParameterID, (float) supply);
    setParam (p, Proc::driveParameterID, drive);
    setParam (p, Proc::biasParameterID, bias);
    setParam (p, Proc::characterParameterID, character);
    setParam (p, Proc::noiseParameterID, noise ? 1.0f : 0.0f);
    setParam (p, Proc::compParameterID, comp ? 1.0f : 0.0f);
    setParam (p, Proc::mixParameterID, mix);
    setParam (p, Proc::outputParameterID, 0.0f);
    p.prepareToPlay (SR, 512);
}
// Renders a sine, discards settleSeconds, returns the next
// captureSamples of channel 0.
std::vector<float> captureSine (Proc& p, double freq, double amp, double settleSeconds, int captureSamples)
{
    long long idx = 0;
    render (p, settleSeconds, freq, amp, idx);
    std::vector<float> out;
    out.reserve ((size_t) captureSamples);
    const int bs = 512;
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer m;
    while ((int) out.size() < captureSamples)
    {
        for (int n = 0; n < bs; ++n)
        {
            float s = (float) (amp * std::sin (2 * 3.141592653589793 * freq * idx / SR));
            buf.setSample (0, n, s); buf.setSample (1, n, s); ++idx;
        }
        p.processBlock (buf, m);
        for (int n = 0; n < bs && (int) out.size() < captureSamples; ++n)
            out.push_back (buf.getSample (0, n));
    }
    return out;
}
// Amplitude of one exact DFT bin (freq must complete whole cycles
// in the capture: capture length a multiple of SR/freq).
double binAmplitude (const std::vector<float>& x, double freq)
{
    double re = 0, im = 0;
    const double w = 2 * 3.141592653589793 * freq / SR;
    for (size_t n = 0; n < x.size(); ++n)
    {
        re += x[n] * std::cos (w * (double) n);
        im -= x[n] * std::sin (w * (double) n);
    }
    return 2.0 * std::sqrt (re * re + im * im) / (double) x.size();
}
double thdRatio (const std::vector<float>& x, double freq)
{
    const double fund = binAmplitude (x, freq);
    double harm = 0;
    for (int h = 2; h <= 5; ++h)
    {
        const double a = binAmplitude (x, freq * h);
        harm += a * a;
    }
    return fund > 0 ? std::sqrt (harm) / fund : 0.0;
}
double rmsOf (const std::vector<float>& x)
{
    double s = 0; for (float v : x) s += (double) v * v;
    return std::sqrt (s / (double) std::max<size_t> (1, x.size()));
}
double peakOf (const std::vector<float>& x)
{
    double pk = 0; for (float v : x) pk = std::max (pk, (double) std::abs (v));
    return pk;
}
} // namespace
int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    using P = ReviOpAmpAudioProcessor;
    // --- Factory preset count (standing rule: 10 or more) ---
    {
        P p;
        int count = 0;
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p.getValueTreeState().getParameter (P::presetParameterID))) count = choice->choices.size();
        check (count >= 10, "factory presets >= 10");
    }
    // --- Bypass is dry-only (after the crossfade settles) ---
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::bypassParameterID, 1.0f);
        long long idx = 0; render (p, 0.3, 1000.0, 0.5, idx); // settle
        // Build the reference input for the measured stretch.
        const int total = 5120; std::vector<float> ref ((size_t) total);
        long long refIdx = idx; for (int n = 0; n < total; ++n) { ref[(size_t) n] = (float) (0.5 * std::sin (2 * 3.141592653589793 * 1000.0 * refIdx / SR)); ++refIdx; }
        auto r = render (p, total / SR, 1000.0, 0.5, idx, ref.data());
        check (r.finite && r.maxDiff < 1.0e-4, "bypass output == dry input");
    }
    // --- Active path: finite, non-silent ---
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::bypassParameterID, 0.0f);
        long long idx = 0; auto r = render (p, 0.5, 1000.0, 0.5, idx);
        check (r.finite, "active path output is finite (no NaN/inf)");
        check (r.peak > 0.0, "active path output is not silent");
    }
    // --- Snapshot capture / apply round-trip ---
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::mixParameterID, 33.0f);
        auto snap = p.captureParameterSnapshot();
        setParam (p, P::mixParameterID, 77.0f);
        p.applyParameterSnapshot (snap);
        check (std::abs (getParam (p, P::mixParameterID) - 33.0f) < 0.01f, "snapshot round-trip restores values");
    }
    // --- A/B: copy A to B, switch slots ---
    {
        P p; p.prepareToPlay (SR, 512);
        setParam (p, P::mixParameterID, 25.0f);
        p.copyABSlotAToB();
        check (p.getABSlot (1).initialised, "A/B copy initialises slot B");
        setParam (p, P::mixParameterID, 60.0f);
        p.setActiveABSlot (1);
        check (std::abs (getParam (p, P::mixParameterID) - 25.0f) < 0.01f, "switching to B restores the copied values");
        p.setActiveABSlot (0);
        check (std::abs (getParam (p, P::mixParameterID) - 60.0f) < 0.01f, "switching back to A restores A's edits");
    }
    // --- User preset file round-trip (writes under the real user
    // preset folder with a clearly-marked name, then deletes it) ---
    {
        P p; p.prepareToPlay (SR, 512);
        const juce::String name = "Template Self Test";
        keisoplug::deleteUserPreset (name);
        setParam (p, P::mixParameterID, 42.0f);
        check (p.saveUserPreset (name), "user preset save");
        check (p.userPresetExists (name), "user preset exists after save");
        setParam (p, P::mixParameterID, 5.0f);
        check (p.loadUserPreset (name) && std::abs (getParam (p, P::mixParameterID) - 42.0f) < 0.01f, "user preset load restores values");
        check (p.deleteUserPreset (name), "user preset delete");
    }
    // === PLUGIN-SPECIFIC DSP TESTS (SPEC section 9) ===
    // --- Exactly 13 factory presets ---
    {
        P p; int count = 0;
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p.getValueTreeState().getParameter (P::presetParameterID))) count = choice->choices.size();
        check (count == 13, "factory presets == 13");
    }
    // --- Slew rate per type (DSP direct, OS off, 1.92 MHz) ---
    {
        const double expected[5] = { 9.0, 1.0, 13.0, 0.5, 0.3 };
        const char* names[5] = { "5532", "4558", "TL072", "741", "308" };
        double measured[5] = {};
        for (int type = 0; type < 5; ++type)
        {
            keisoplug::PluginDSP dsp;
            dsp.setType (type); dsp.setSupply (3); dsp.setDriveDb (0.0f);
            dsp.setBias (0.0f); dsp.setCharacter (100.0f);
            dsp.setNoiseOn (false); dsp.setCompOn (false);
            const double rate = 1920000.0;
            dsp.prepare (rate, 512);
            dsp.setOversamplingEnabledForTest (false);
            juce::AudioBuffer<float> buf (2, 512);
            for (int n = 0; n < 512; ++n)
            {
                const float s = n < 100 ? -0.5f : 0.5f;   // 10 V step
                buf.setSample (0, n, s); buf.setSample (1, n, s);
            }
            dsp.process (buf, 512);
            double maxDelta = 0;
            for (int n = 100; n < 512; ++n)
                maxDelta = std::max (maxDelta, (double) std::abs (buf.getSample (0, n) - buf.getSample (0, n - 1)));
            measured[type] = maxDelta * 10.0 * rate / 1.0e6;   // V/us
            std::printf ("  slew %s: measured %.2f V/us, expected %.2f\n", names[type], measured[type], expected[type]);
            char msg[80]; std::snprintf (msg, sizeof msg, "slew rate matches datasheet (%s)", names[type]);
            check (std::abs (measured[type] / expected[type] - 1.0) < 0.20, msg);
        }
        check (measured[4] < measured[3] && measured[3] < measured[1]
               && measured[1] < measured[0] && measured[0] < measured[2],
               "slew ordering 308 < 741 < 4558 < 5532 < TL072");
    }
    // --- Bandwidth follows GBW/gain (DSP direct, OS off) ---
    {
        auto gainAt = [] (int type, float driveDb, double freq)
        {
            keisoplug::PluginDSP dsp;
            dsp.setType (type); dsp.setSupply (3); dsp.setDriveDb (driveDb);
            dsp.setBias (0.0f); dsp.setCharacter (100.0f);
            dsp.setNoiseOn (false); dsp.setCompOn (false);
            const double rate = 1920000.0;
            dsp.prepare (rate, 4096);
            dsp.setOversamplingEnabledForTest (false);
            const double amp = 0.003;
            double sumSq = 0; long long counted = 0; long long idx = 0;
            juce::AudioBuffer<float> buf (2, 4096);
            for (int block = 0; block < 12; ++block)
            {
                for (int n = 0; n < 4096; ++n)
                {
                    const float s = (float) (amp * std::sin (2 * 3.141592653589793 * freq * idx / rate));
                    buf.setSample (0, n, s); buf.setSample (1, n, s); ++idx;
                }
                dsp.process (buf, 4096);
                if (block >= 4)
                    for (int n = 0; n < 4096; ++n) { const double v = buf.getSample (0, n); sumSq += v * v; ++counted; }
            }
            return std::sqrt (sumSq / (double) counted) * std::sqrt (2.0) / amp;   // linear gain
        };
        // Drive +36 dB = gain 63.1; fc = GBW/63.1.
        const struct { int type; double fc; const char* name; } cases[3] = {
            { 3, 1.0e6 / 63.1, "741" }, { 1, 3.0e6 / 63.1, "4558" }, { 0, 10.0e6 / 63.1, "5532" } };
        for (const auto& c : cases)
        {
            const double gRef = gainAt (c.type, 36.0f, 100.0);
            const double gFc = gainAt (c.type, 36.0f, c.fc);
            std::printf ("  bandwidth %s: fc %.0f Hz, gain ratio at fc %.3f (expect ~0.707)\n", c.name, c.fc, gFc / gRef);
            char msg[80]; std::snprintf (msg, sizeof msg, "-3 dB at GBW/gain (%s, Drive +36)", c.name);
            check (gFc / gRef > 0.55 && gFc / gRef < 0.85, msg);
        }
        const double g20 = gainAt (3, 20.0f, 1.0e6 / 63.1);
        const double g36 = gainAt (3, 36.0f, 1.0e6 / 63.1);
        check ((g20 / 10.0) > (g36 / 63.1) * 1.2, "more Drive lowers bandwidth (741 at 15.8 kHz)");
    }
    // --- Saturation ceiling follows Supply ---
    {
        double peak9 = 0, peak18 = 0;
        { P p; configure (p, 0, 0, 0.0f, 0.0f, 100.0f, false, false);
          peak9 = peakOf (captureSine (p, 1000.0, 1.0, 0.3, 4800)); }
        { P p; configure (p, 0, 3, 0.0f, 0.0f, 100.0f, false, false);
          peak18 = peakOf (captureSine (p, 1000.0, 1.0, 0.3, 4800)); }
        std::printf ("  ceiling: 9 V peak %.3f (swing 3.5 V), +/-18 V peak %.3f\n", peak9, peak18);
        check (peak9 > 0.28 && peak9 < 0.40, "9 V supply saturates near 3.5 V swing");
        check (peak18 > 0.90, "+/-18 V supply passes 10 V peak cleanly at Drive 0");
        P p; configure (p, 0, 2, 12.0f, 0.0f, 100.0f, false, false);
        const double peak15 = peakOf (captureSine (p, 1000.0, 0.5, 0.3, 4800));
        std::printf ("  ceiling: +/-15 V Drive +12 peak %.3f (swing 13 V = 1.30)\n", peak15);
        check (peak15 > 1.10 && peak15 < 1.38, "+/-15 V ceiling near 13 V swing at Drive +12");
    }
    // --- THD ordering between types (equal conditions) ---
    {
        double thd[5] = {};
        const char* names[5] = { "5532", "4558", "TL072", "741", "308" };
        for (int type = 0; type < 5; ++type)
        {
            P p; configure (p, type, 2, 20.0f, 0.0f, 100.0f, false, true);
            auto x = captureSine (p, 1000.0, 0.05, 0.3, 4800);
            thd[type] = thdRatio (x, 1000.0);
            std::printf ("  THD %s: %.4f %% (1 kHz, Drive +20, +/-15 V)\n", names[type], thd[type] * 100.0);
        }
        check (thd[4] > thd[3] && thd[3] > thd[1] && thd[1] > thd[0],
               "THD ordering 308 > 741 > 4558 > 5532");
        check (thd[0] < 0.005, "5532 THD below 0.5 % in clean conditions");
    }
    // --- Character 0 % near-ideal, 200 % exaggerates ---
    {
        double thd0 = 0, thd100 = 0, thd200 = 0;
        { P p; configure (p, 3, 2, 20.0f, 0.0f, 0.0f, false, true);
          thd0 = thdRatio (captureSine (p, 1000.0, 0.05, 0.3, 4800), 1000.0); }
        { P p; configure (p, 3, 2, 20.0f, 0.0f, 100.0f, false, true);
          thd100 = thdRatio (captureSine (p, 1000.0, 0.05, 0.3, 4800), 1000.0); }
        { P p; configure (p, 3, 2, 20.0f, 0.0f, 200.0f, false, true);
          thd200 = thdRatio (captureSine (p, 1000.0, 0.05, 0.3, 4800), 1000.0); }
        std::printf ("  Character THD (741): 0%% %.5f %%, 100%% %.4f %%, 200%% %.4f %%\n",
                     thd0 * 100.0, thd100 * 100.0, thd200 * 100.0);
        check (thd0 < thd100 * 0.2, "Character 0 % is near-ideal");
        check (thd200 > thd100, "Character 200 % exaggerates distortion");
    }
    // --- Bias: 2nd harmonic up, no DC at output ---
    {
        double second0 = 0, secondBias = 0, mean = 0;
        { P p; configure (p, 1, 0, 12.0f, 0.0f, 100.0f, false, true);
          auto x = captureSine (p, 500.0, 0.08, 0.4, 9600);
          second0 = binAmplitude (x, 1000.0) / binAmplitude (x, 500.0); }
        { P p; configure (p, 1, 0, 12.0f, 35.0f, 100.0f, false, true);
          auto x = captureSine (p, 500.0, 0.08, 0.4, 9600);
          secondBias = binAmplitude (x, 1000.0) / binAmplitude (x, 500.0);
          for (float v : x) mean += v;
          mean /= (double) x.size(); }
        std::printf ("  Bias 2nd harmonic: Bias 0 %.3f %%, Bias +35 %.3f %%, output mean %.6f\n",
                     second0 * 100.0, secondBias * 100.0, mean);
        check (secondBias > second0 * 2.0 && secondBias > 0.01, "Bias raises 2nd harmonic");
        check (std::abs (mean) < 0.002, "no DC at output with Bias (DC blocker)");
    }
    // --- Comp keeps small-signal level over Drive ---
    {
        double rms6 = 0, rms24 = 0, rms24Off = 0;
        { P p; configure (p, 0, 3, 6.0f, 0.0f, 100.0f, false, true);
          rms6 = rmsOf (captureSine (p, 1000.0, 0.01, 0.3, 4800)); }
        { P p; configure (p, 0, 3, 24.0f, 0.0f, 100.0f, false, true);
          rms24 = rmsOf (captureSine (p, 1000.0, 0.01, 0.3, 4800)); }
        { P p; configure (p, 0, 3, 24.0f, 0.0f, 100.0f, false, false);
          rms24Off = rmsOf (captureSine (p, 1000.0, 0.01, 0.3, 4800)); }
        std::printf ("  Comp: Drive +6 RMS %.5f, Drive +24 Comp on %.5f, Comp off %.5f\n", rms6, rms24, rms24Off);
        check (rms24 / rms6 > 0.85 && rms24 / rms6 < 1.18, "Comp level-matches Drive +6 vs +24");
        check (rms24Off / rms6 > 5.0, "Comp off: Drive +24 is much louder");
        // Saturated level match: crushed against 9 V rails, Comp
        // must bring RMS back near the dry RMS (static 1/gain
        // compensation would leave it ~27 dB down).
        P p; configure (p, 1, 0, 24.0f, 0.0f, 120.0f, false, true);
        const double rmsSat = rmsOf (captureSine (p, 1000.0, 0.5, 1.0, 4800));
        std::printf ("  Comp saturated: dry RMS %.4f, wet RMS %.4f\n", 0.5 / std::sqrt (2.0), rmsSat);
        check (rmsSat > 0.5 / std::sqrt (2.0) * 0.7 && rmsSat < 0.5 / std::sqrt (2.0) * 1.4,
               "Comp level-matches even when saturated");
    }
    // --- Mix 0 % is transparent dry ---
    {
        P p; configure (p, 4, 0, 30.0f, 20.0f, 150.0f, false, true, 0.0f);
        long long idx = 0; render (p, 0.3, 1000.0, 0.5, idx);
        const int total = 5120; std::vector<float> ref ((size_t) total);
        long long refIdx = idx;
        for (int n = 0; n < total; ++n) { ref[(size_t) n] = (float) (0.5 * std::sin (2 * 3.141592653589793 * 1000.0 * refIdx / SR)); ++refIdx; }
        auto r = render (p, total / SR, 1000.0, 0.5, idx, ref.data());
        check (r.finite && r.maxDiff < 1.0e-4, "Mix 0 % output == dry input");
    }
    // --- Noise: per-type level, off is silent ---
    {
        double rmsOff = 0, rms5532 = 0, rms308 = 0;
        { P p; configure (p, 4, 2, 36.0f, 0.0f, 100.0f, false, true);
          rmsOff = rmsOf (captureSine (p, 1000.0, 0.0, 0.3, 24000)); }
        { P p; configure (p, 0, 2, 36.0f, 0.0f, 100.0f, true, true);
          rms5532 = rmsOf (captureSine (p, 1000.0, 0.0, 0.3, 24000)); }
        { P p; configure (p, 4, 2, 36.0f, 0.0f, 100.0f, true, true);
          rms308 = rmsOf (captureSine (p, 1000.0, 0.0, 0.3, 24000)); }
        std::printf ("  Noise RMS (silence, Drive +36, Comp on): off %.2e, 5532 %.2e, 308 %.2e\n", rmsOff, rms5532, rms308);
        check (rmsOff < 1.0e-7, "Noise off: silence in, silence out");
        check (rms308 > rms5532 * 2.0 && rms308 > 1.0e-5, "Noise on: 308 hiss well above 5532");
    }
    // --- Type/Supply switching while playing does not click ---
    {
        P p; configure (p, 0, 2, 12.0f, 0.0f, 100.0f, false, true);
        long long idx = 0; render (p, 0.3, 1000.0, 0.2, idx);
        setParam (p, P::typeParameterID, 4.0f);
        setParam (p, P::supplyParameterID, 0.0f);
        auto x = captureSine (p, 1000.0, 0.2, 0.0, 4800);
        double maxDelta = 0;
        for (size_t n = 1; n < x.size(); ++n)
            maxDelta = std::max (maxDelta, (double) std::abs (x[n] - x[n - 1]));
        std::printf ("  switch click check: max sample delta %.4f\n", maxDelta);
        check (maxDelta < 0.15, "Type/Supply switch crossfades (no click)");
    }
    // --- Meter + Sat taps ---
    {
        P p; configure (p, 1, 0, 24.0f, 0.0f, 100.0f, false, true);
        p.consumeMeterPeak(); p.consumeSatDepth();
        long long idx = 0; render (p, 0.8, 1000.0, 0.5, idx);
        const float peak = p.consumeMeterPeak();
        const float depth = p.consumeSatDepth();
        std::printf ("  meter: peak %.3f, sat depth %.3f (4558 9V Drive +24)\n", peak, depth);
        check (peak > 0.05f, "output meter tap reads signal");
        check (depth > 0.3f, "Sat indicator reads deep saturation");
        P q; configure (q, 0, 3, 3.0f, 0.0f, 100.0f, false, true);
        q.consumeMeterPeak(); q.consumeSatDepth();
        long long idx2 = 0; render (q, 0.3, 1000.0, 0.05, idx2);
        check (q.consumeSatDepth() < 0.05f, "Sat indicator near zero when clean");
    }
    // --- Latency reported honestly ---
    {
        P p; p.prepareToPlay (SR, 512);
        std::printf ("  reported latency: %d samples at 48 kHz\n", p.getLatencySamples());
        check (p.getLatencySamples() > 0 && p.getLatencySamples() < 200, "4x OS latency reported");
    }
    // --- All factory presets finite and bounded ---
    {
        bool allFinite = true; double worstPeak = 0;
        for (int preset = 0; preset < 13; ++preset)
        {
            P p; p.prepareToPlay (SR, 512);
            long long idx = 0; render (p, 0.05, 1000.0, 0.3, idx);
            setParam (p, P::presetParameterID, (float) preset);
            auto r = render (p, 0.25, 1000.0, 0.3, idx);
            allFinite = allFinite && r.finite;
            worstPeak = std::max (worstPeak, r.peak);
        }
        std::printf ("  presets: worst peak %.3f over all 13\n", worstPeak);
        check (allFinite, "all 13 factory presets produce finite output");
        check (worstPeak < 4.0, "all 13 factory presets stay bounded");
    }
    // --- Extremes do not diverge (incl. other sample rates) ---
    {
        P p; configure (p, 4, 0, 36.0f, -50.0f, 200.0f, true, false);
        long long idx = 0; auto r = render (p, 0.5, 100.0, 1.0, idx);
        check (r.finite && r.peak < 2.0, "extremes finite and bounded (308/9V/+36/Bias-50/Char200/Noise)");
        for (double sr : { 44100.0, 96000.0, 192000.0 })
        {
            P q; configure (q, 3, 0, 30.0f, 30.0f, 180.0f, true, true);
            q.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m;
            bool finite = true;
            for (int block = 0; block < 50; ++block)
            {
                for (int n = 0; n < 512; ++n)
                {
                    const float s = (float) (0.8 * std::sin (2 * 3.141592653589793 * 440.0 * (block * 512 + n) / sr));
                    buf.setSample (0, n, s); buf.setSample (1, n, s);
                }
                q.processBlock (buf, m);
                for (int n = 0; n < 512; ++n)
                    if (! std::isfinite (buf.getSample (0, n))) finite = false;
            }
            char msg[64]; std::snprintf (msg, sizeof msg, "finite at %.0f Hz sample rate", sr);
            check (finite, msg);
        }
    }
    // --- State save/restore round-trip ---
    {
        P p; configure (p, 3, 1, 17.5f, -12.5f, 140.0f, true, false, 65.0f);
        juce::MemoryBlock state; p.getStateInformation (state);
        P q; q.prepareToPlay (SR, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        check ((int) getParam (q, P::typeParameterID) == 3
               && (int) getParam (q, P::supplyParameterID) == 1
               && std::abs (getParam (q, P::driveParameterID) - 17.5f) < 0.05f
               && std::abs (getParam (q, P::characterParameterID) - 140.0f) < 0.5f
               && getParam (q, P::noiseParameterID) > 0.5f
               && getParam (q, P::compParameterID) < 0.5f,
               "state round-trip restores plugin parameters");
    }
    // --- Editor sequences: preset menu open / select / edit /
    //     reselect restores / dismiss changes nothing / reopen ---
    {
        P p; p.prepareToPlay (SR, 512);
        long long idx = 0; render (p, 0.05, 1000.0, 0.2, idx);   // settle lastPreset
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto* editor = dynamic_cast<ReviOpAmpAudioProcessorEditor*> (ed.get());
        check (editor != nullptr, "editor created for sequence test");
        if (editor != nullptr)
        {
            std::function<void (int)> menuCallback;
            editor->setPresetMenuPresenter ([&menuCallback] (juce::PopupMenu, std::function<void (int)> cb) { menuCallback = std::move (cb); });
            // Open and choose "Pedal Push" (factory index 4, menu id 5).
            editor->openPresetMenu();
            check (menuCallback != nullptr, "preset menu opens (1st time)");
            if (menuCallback) menuCallback (5);
            render (p, 0.05, 1000.0, 0.2, idx);
            check ((int) getParam (p, P::typeParameterID) == 1
                   && (int) getParam (p, P::supplyParameterID) == 0
                   && std::abs (getParam (p, P::driveParameterID) - 24.0f) < 0.05f,
                   "menu selection applies Pedal Push values");
            // Edit Drive away, then reselect the same preset.
            setParam (p, P::driveParameterID, 10.0f);
            editor->openPresetMenu();
            if (menuCallback) menuCallback (5);
            render (p, 0.05, 1000.0, 0.2, idx);
            check (std::abs (getParam (p, P::driveParameterID) - 24.0f) < 0.05f,
                   "reselecting current preset restores its values");
            // Open again and dismiss: nothing changes.
            setParam (p, P::driveParameterID, 11.0f);
            editor->openPresetMenu();
            if (menuCallback) menuCallback (0);
            render (p, 0.05, 1000.0, 0.2, idx);
            check (std::abs (getParam (p, P::driveParameterID) - 11.0f) < 0.05f,
                   "dismissing preset menu changes nothing");
            check (editor->getPresetMenuOpenCount() == 3, "preset menu opens repeatedly (no latch)");
        }
    }
    // --- CPU bench (also runnable standalone with --bench) ---
    {
        const bool benchOnly = argc > 1 && juce::String (argv[1]) == "--bench";
        P p; configure (p, 1, 0, 18.0f, 10.0f, 120.0f, true, true);
        const int bs = 512;
        const int blocks = benchOnly ? (int) (SR * 20 / bs) : (int) (SR * 2 / bs);
        juce::AudioBuffer<float> source (2, bs), buf (2, bs);
        for (int n = 0; n < bs; ++n)
        {
            const float s = (float) (0.3 * std::sin (2 * 3.141592653589793 * 1000.0 * n / SR)
                                   + 0.1 * std::sin (2 * 3.141592653589793 * 5230.0 * n / SR));
            source.setSample (0, n, s); source.setSample (1, n, s * 0.9f);
        }
        juce::MidiBuffer m;
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
        {
            buf.makeCopyOf (source);
            p.processBlock (buf, m);
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli> (t1 - t0).count();
        const double audioSeconds = (double) blocks * bs / SR;
        std::printf ("  CPU: %.1f s of 48 kHz stereo in %.1f ms = %.2f %% of one core (%.1fx realtime)\n",
                     audioSeconds, ms, ms / (audioSeconds * 1000.0) * 100.0,
                     audioSeconds * 1000.0 / ms);
        check (ms < audioSeconds * 500.0, "CPU below 50 % of one core at 48 kHz stereo");
    }
    std::printf ("%d checks, %d failures\n", checks, failures);
    std::printf (failures == 0 ? "ALL CHECKS PASSED\n" : "SOME CHECKS FAILED\n");
    return failures == 0 ? 0 : 1;
}
