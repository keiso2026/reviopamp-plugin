#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>

// =====================================================================
// ReviOpAmp DSP - op-amp stage saturator (SPEC.md sections 2-4).
//
// One plain non-inverting gain stage; only the device changes.
// Behavioural model (not transistor-level SPICE), table-driven:
//
//   in -> Bias offset -> closed-loop gain (Drive)
//      -> bandwidth pole (fc = GBW / gain, capped)
//      -> distortion residue (cubic, HF-emphasised)
//      -> slew limiter (volts, stateful)
//      -> rail saturation (asymmetric soft knee)
//      -> saturation recovery smoothing
//      -> DC blocker -> level compensation (Comp) -> out
//   (noise, when ON, is injected at the stage input)
//   Mix / Output / bypass crossfade live in the processor skeleton.
//
// Level calibration (SPEC section 2): 0 dBFS peak = 10 V peak.
// Internal processing is in volts. 4x oversampling fixed around
// the whole stage; latency is reported to the host. Dual mono:
// channels are fully independent, noise is decorrelated.
//
// Parameter setters take TARGET values once per block. Drive /
// Bias / Character smooth over ~5 ms; Type / Supply / Comp /
// Noise model coefficients crossfade over ~20 ms, so switching
// while playing does not click. No file IO, no allocation in
// process().
// =====================================================================
namespace keisoplug
{

class PluginDSP
{
public:
    // Type indices: 0=5532, 1=4558, 2=TL072, 3=741, 4=308.
    // Supply indices: 0=9 V, 1=+/-12 V, 2=+/-15 V, 3=+/-18 V.
    void prepare (double newSampleRate, int maxBlockSize)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        // 4x oversampling FIXED (SPEC decision point 3): two
        // half-band stages, maximum quality, integer latency.
        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
            2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true);
        oversampling->initProcessing (static_cast<size_t> (juce::jmax (1, maxBlockSize)));
        latencySamples = static_cast<int> (std::lround (oversampling->getLatencyInSamples()));
        reset();
        snapToTargets();
    }

    void reset()
    {
        for (auto& ch : channels)
            ch = ChannelState {};
        channels[0].rngState = 22222u;
        channels[1].rngState = 55555u;
        meterPeak.store (0.0f);
        satDepthPeak.store (0.0f);
        dryMs = wetMs = 0.0;
    }

    // --- Parameter targets (called once per block) ---
    void setType (int index)
    {
        targetType = juce::jlimit (0, 4, index);
        const auto& t = typeTable[(size_t) targetType];
        target.slewVPerUs = t.slewVPerUs;
        target.gbwHz = t.gbwHz;
        target.kneeWidth = t.kneeWidth;
        target.asymmetry = t.asymmetry;
        target.residue = t.residue;
        target.noiseGainV = t.noiseDensityNv * noiseScaleVPerNv;
        target.recoveryTauUs = t.recoveryTauUs;
    }
    void setSupply (int index)
    {
        targetSupply = juce::jlimit (0, 3, index);
        target.swingV = supplySwingV[(size_t) targetSupply];
    }
    void setDriveDb (float db) { target.driveGain = juce::Decibels::decibelsToGain ((double) juce::jlimit (0.0f, 36.0f, db)); }
    void setBias (float pct)   { target.biasFrac = juce::jlimit (-50.0, 50.0, (double) pct) / 100.0; }
    void setCharacter (float pct) { target.character = juce::jlimit (0.0, 200.0, (double) pct) / 100.0; }
    void setNoiseOn (bool on)  { target.noiseAmount = on ? 1.0 : 0.0; }
    void setCompOn (bool on)   { target.compAmount = on ? 1.0 : 0.0; }

    // Initialise every smoothed value at its target (prepare time,
    // after the processor has pushed the current parameter values).
    void snapToTargets()
    {
        smoothed = target;
        // Auto-level starts at the static Drive compensation; the
        // RMS matcher then adapts from there (see processStage).
        agcLogGain = -std::log (target.driveGain);
        dryMs = wetMs = 0.0;
    }

    // --- Meter taps (editor timer reads these; audio thread only
    // does an abs/compare and a relaxed atomic store when larger) ---
    float consumeMeterPeak()  { return meterPeak.exchange (0.0f); }
    float consumeSatDepth()   { return satDepthPeak.exchange (0.0f); }

    // Test hook: run the stage at the base rate instead of 4x
    // oversampled, so the harness can measure slew rate and
    // bandwidth directly at a high sample rate. Not used in
    // normal operation. (Same pattern as ReviTape Lite.)
    void setOversamplingEnabledForTest (bool enabled) { oversamplingEnabled = enabled; }

    int getLatencySamples() const { return oversamplingEnabled ? latencySamples : 0; }

    void process (juce::AudioBuffer<float>& buffer, int numSamples)
    {
        if (numSamples <= 0)
            return;
        juce::dsp::AudioBlock<float> block (buffer);
        auto sub = block.getSubBlock (0, static_cast<size_t> (numSamples));
        if (oversamplingEnabled && oversampling != nullptr)
        {
            auto osBlock = oversampling->processSamplesUp (sub);
            processStage (osBlock, sampleRate * 4.0);
            oversampling->processSamplesDown (sub);
        }
        else
        {
            processStage (sub, sampleRate);
        }
    }

private:
    // -----------------------------------------------------------------
    // Device table. Slew / GBW / noise are datasheet typicals:
    //   5532:  NE5532 (TI)      9 V/us, 10 MHz, 5 nV/rtHz
    //   4558:  NJM4558 (JRC)    1.0 V/us, 3 MHz, 8 nV/rtHz
    //          (TI RC4558 slew is 1.7 V/us; the JRC part is the
    //          one the folklore is about, so 1.0 is used)
    //   TL072: TL072 (TI)       13 V/us, 3 MHz, 18 nV/rtHz
    //   741:   LM741 (TI)       0.5 V/us, 1 MHz, 20 nV/rtHz (approx.)
    //   308:   LM308 (TI)       0.3 V/us, 1 MHz, 30 nV/rtHz (approx.)
    // Knee width / asymmetry / residue / recovery are behavioural
    // voicing values (no datasheet gives them directly), ordered
    // by device age/speed and meant to be tuned by ear.
    // -----------------------------------------------------------------
    struct TypeParams
    {
        double slewVPerUs, gbwHz, noiseDensityNv;
        double kneeWidth;      // soft-knee width, fraction of swing
        double asymmetry;      // rail asymmetry, fraction of swing
        double residue;        // pre-clip cubic distortion amount
        double recoveryTauUs;  // saturation recovery time constant
    };
    static constexpr std::array<TypeParams, 5> typeTable {{
        {  9.0, 10.0e6,  5.0, 0.08, 0.010, 0.002,  2.0 },   // 5532
        {  1.0,  3.0e6,  8.0, 0.25, 0.030, 0.010, 20.0 },   // 4558
        { 13.0,  3.0e6, 18.0, 0.15, 0.015, 0.006,  5.0 },   // TL072
        {  0.5,  1.0e6, 20.0, 0.35, 0.050, 0.030, 50.0 },   // 741
        {  0.3,  1.0e6, 30.0, 0.40, 0.040, 0.040, 80.0 },   // 308
    }};
    // Usable output swing (peak volts) per supply. 9 V single
    // supply with a virtual ground swings about +/-3.5 V with
    // these parts; split supplies lose roughly 2 V to the rails.
    static constexpr std::array<double, 4> supplySwingV {{ 3.5, 10.5, 13.0, 16.0 }};
    // Noise voicing scale: input-referred RMS volts per nV/rtHz.
    // Physically integrated over 20 kHz this would be ~0.14 uV
    // per nV/rtHz (inaudible at line level even at Drive +36,
    // and Comp would divide it back down); 10 uV per nV/rtHz
    // puts the hiss around -90 dBFS for the noisiest type with
    // Comp on, so the per-type difference is audible in quiet
    // passages, which is the point of the toggle. Documented
    // exaggeration, same spirit as the Character knob.
    static constexpr double noiseScaleVPerNv = 1.0e-5;
    static constexpr double voltsPerFullScale = 10.0;  // SPEC calibration

    struct SmoothedParams
    {
        double slewVPerUs = 9.0, gbwHz = 10.0e6, kneeWidth = 0.08;
        double asymmetry = 0.010, residue = 0.002, noiseGainV = 10.0e-6;
        double recoveryTauUs = 2.0, swingV = 13.0;
        double driveGain = 2.0;        // +6 dB default
        double biasFrac = 0.0, character = 1.0;
        double noiseAmount = 0.0, compAmount = 1.0;
    };

    struct ChannelState
    {
        double poleY = 0.0;       // bandwidth pole
        double hfLpY = 0.0;       // residue HF-emphasis lowpass
        double slewY = 0.0;       // slew limiter output
        double recY = 0.0;        // recovery smoothing output
        double depthState = 0.0;  // smoothed saturation depth
        double dcXPrev = 0.0, dcYPrev = 0.0;  // DC blocker
        juce::uint32 rngState = 22222u;
    };

    static double nextUniform (juce::uint32& state)
    {
        state = state * 1664525u + 1013904223u;
        return (double) (state >> 8) / 16777216.0;   // [0,1)
    }
    // Approx. unit-RMS Gaussian from three uniforms.
    static double nextGaussian (juce::uint32& state)
    {
        return (nextUniform (state) + nextUniform (state) + nextUniform (state) - 1.5) * 2.0;
    }

    void processStage (juce::dsp::AudioBlock<float>& block, double rate)
    {
        const int numSamples = (int) block.getNumSamples();
        float* data[2] = { block.getChannelPointer (0), block.getChannelPointer (1) };

        // Smoothing coefficients at the stage rate: ~5 ms for the
        // knobs, ~20 ms for Type/Supply/Comp/Noise crossfades.
        const double knobCoef = 1.0 - std::exp (-1.0 / (0.005 * rate));
        const double fadeCoef = 1.0 - std::exp (-1.0 / (0.020 * rate));
        const double dcR = std::exp (-2.0 * juce::MathConstants<double>::pi * 10.0 / rate);
        const double hfLpCoef = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * 2000.0 / rate);
        const double detectorCoef = 1.0 - std::exp (-1.0 / (0.150 * rate));
        const double agcCoef = 1.0 - std::exp (-1.0 / (0.100 * rate));

        for (int n = 0; n < numSamples; ++n)
        {
            // --- smooth every audible scalar toward its target ---
            auto& s = smoothed;
            const auto& t = target;
            s.driveGain  += knobCoef * (t.driveGain - s.driveGain);
            s.biasFrac   += knobCoef * (t.biasFrac - s.biasFrac);
            s.character  += knobCoef * (t.character - s.character);
            s.slewVPerUs += fadeCoef * (t.slewVPerUs - s.slewVPerUs);
            s.gbwHz      += fadeCoef * (t.gbwHz - s.gbwHz);
            s.kneeWidth  += fadeCoef * (t.kneeWidth - s.kneeWidth);
            s.asymmetry  += fadeCoef * (t.asymmetry - s.asymmetry);
            s.residue    += fadeCoef * (t.residue - s.residue);
            s.noiseGainV += fadeCoef * (t.noiseGainV - s.noiseGainV);
            s.recoveryTauUs += fadeCoef * (t.recoveryTauUs - s.recoveryTauUs);
            s.swingV     += fadeCoef * (t.swingV - s.swingV);
            s.noiseAmount += fadeCoef * (t.noiseAmount - s.noiseAmount);
            s.compAmount  += fadeCoef * (t.compAmount - s.compAmount);

            // --- derived coefficients for this sample ---
            // Character scales the non-idealities: 0 % is near-ideal
            // (slew/bandwidth x50, no residue, hard knee, no
            // recovery), 200 % halves slew/bandwidth and doubles
            // residue/recovery. Rail saturation itself always stays.
            const double c = s.character;
            const double cEff = juce::jmax (c, 0.02);
            const double maxDeltaV = (s.slewVPerUs / cEff) * 1.0e6 / rate;
            const double fc = juce::jmin (s.gbwHz / s.driveGain / cEff, rate * 0.45);
            const double poleCoef = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * fc / rate);
            const double swingPos = s.swingV * (1.0 + s.asymmetry);
            const double swingNeg = s.swingV * (1.0 - s.asymmetry);
            const double kneeW = juce::jlimit (0.02, 0.7, s.kneeWidth * (0.3 + 0.7 * c));
            // Bias is an operating-point shift expressed as a
            // fraction of the rail swing at the output, injected at
            // the input scaled by 1/gain so its effect is consistent
            // across Drive settings.
            const double biasOffsetV = s.biasFrac * 0.6 * s.swingV / s.driveGain;
            // Comp is a slow RMS auto-level (see below), not a
            // static 1/gain: static compensation would make the
            // saturated ceiling fall as Drive rises (9 V / Drive
            // +24 would peak at 0.022), so presets would vanish.
            // The AGC matches wet RMS to dry RMS instead, which
            // equals 1/gain when clean and boosts back up when
            // the stage is crushed against the rails.
            const double compGain = std::exp (agcLogGain * s.compAmount);
            const double noiseAmpV = s.noiseGainV * s.noiseAmount;
            const double residueAmt = s.residue * c;
            const double recoveryTau = s.recoveryTauUs * 1.0e-6 * c;
            const double recCoefTau = recoveryTau > 0.0
                ? 1.0 - std::exp (-1.0 / (rate * recoveryTau)) : 1.0;
            const double depthReleaseCoef = recoveryTau > 0.0
                ? 1.0 - std::exp (-1.0 / (rate * recoveryTau * 4.0)) : 1.0;

            double drySample[2], wetPreComp[2], depthCh[2];
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& st = channels[(size_t) ch];
                drySample[ch] = (double) data[ch][n];
                double x = drySample[ch] * voltsPerFullScale + biasOffsetV;
                if (noiseAmpV > 0.0)
                    x += nextGaussian (st.rngState) * noiseAmpV;
                x *= s.driveGain;

                // Bandwidth pole (closed-loop rolloff).
                st.poleY += poleCoef * (x - st.poleY);
                x = st.poleY;

                // Distortion residue: cubic, with the HF component
                // weighted x2 extra so it rises with frequency as
                // loop gain falls. Cubic input clamped so extreme
                // Drive cannot invert the waveform.
                st.hfLpY += hfLpCoef * (x - st.hfLpY);
                if (residueAmt > 0.0)
                {
                    const double xn = juce::jlimit (-1.5, 1.5, x / s.swingV);
                    const double hfn = juce::jlimit (-1.5, 1.5, (x - st.hfLpY) / s.swingV);
                    x -= residueAmt * s.swingV * (xn * xn * xn + 2.0 * hfn * hfn * hfn);
                }

                // Slew limiter (stateful, volts per sample).
                const double delta = juce::jlimit (-maxDeltaV, maxDeltaV, x - st.slewY);
                st.slewY += delta;
                x = st.slewY;

                // Rail saturation: linear to the knee, then a
                // derivative-continuous approach to the swing
                // asymptote. Asymmetric rails per type.
                const double rail = x >= 0.0 ? swingPos : swingNeg;
                const double ax = std::abs (x);
                const double knee = rail * (1.0 - kneeW);
                double y;
                double depth = 0.0;
                if (ax <= knee)
                {
                    y = x;
                }
                else
                {
                    const double d = rail - knee;
                    y = (x >= 0.0 ? 1.0 : -1.0) * (rail - d * d / (ax - knee + d));
                    depth = juce::jmin (1.0, (ax - knee) / rail);
                }

                // Saturation recovery ("sticking"): while deep in
                // saturation the output follows with the type's
                // recovery time constant; the depth state releases
                // slowly so there is no snap when leaving the rail.
                st.depthState += (depth > st.depthState ? 0.5 : depthReleaseCoef)
                                 * (depth - st.depthState);
                const double recCoef = 1.0 - st.depthState * (1.0 - recCoefTau);
                st.recY += recCoef * (y - st.recY);
                y = st.recY;

                // DC blocker (Bias offset must not reach the output).
                const double outV = y - st.dcXPrev + dcR * st.dcYPrev;
                st.dcXPrev = y;
                st.dcYPrev = outV;

                wetPreComp[ch] = outV / voltsPerFullScale;
                depthCh[ch] = depth;
            }

            // Auto-level detectors (linked stereo, ~150 ms RMS,
            // ~100 ms gain smoothing; held during silence).
            const double dryMeanSq = 0.5 * (drySample[0] * drySample[0] + drySample[1] * drySample[1]);
            const double wetMeanSq = 0.5 * (wetPreComp[0] * wetPreComp[0] + wetPreComp[1] * wetPreComp[1]);
            dryMs += detectorCoef * (dryMeanSq - dryMs);
            wetMs += detectorCoef * (wetMeanSq - wetMs);
            if (dryMs > 1.0e-8 && wetMs > 1.0e-12)
            {
                const double targetLog = juce::jlimit (std::log (0.01), std::log (4.0),
                                                       0.5 * (std::log (dryMs) - std::log (wetMs)));
                agcLogGain += agcCoef * (targetLog - agcLogGain);
            }

            for (int ch = 0; ch < 2; ++ch)
            {
                const double out = wetPreComp[ch] * compGain;
                data[ch][n] = (float) out;
                const float peak = (float) std::abs (out);
                if (peak > meterPeak.load (std::memory_order_relaxed))
                    meterPeak.store (peak, std::memory_order_relaxed);
                const float dep = (float) depthCh[ch];
                if (dep > satDepthPeak.load (std::memory_order_relaxed))
                    satDepthPeak.store (dep, std::memory_order_relaxed);
            }
        }
    }

    double sampleRate = 44100.0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    bool oversamplingEnabled = true;
    int latencySamples = 0;
    int targetType = 0, targetSupply = 2;
    SmoothedParams target, smoothed;
    std::array<ChannelState, 2> channels;
    double dryMs = 0.0, wetMs = 0.0, agcLogGain = -0.6931471805599453;
    std::atomic<float> meterPeak { 0.0f }, satDepthPeak { 0.0f };
};

} // namespace keisoplug
