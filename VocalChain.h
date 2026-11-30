#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "Compressor.h"

// 12 dB/octave high-pass filter.
class HighPass
{
public:
    void set (float hz, double sampleRate)
    {
        const double w = 2.0 * 3.14159265358979 * std::min ((double) hz, sampleRate * 0.45) / sampleRate;
        const double c = std::cos (w), alpha = std::sin (w) / (2.0 * 0.7071);
        const double a0 = 1.0 + alpha;
        b0 = (float) ((1.0 + c) * 0.5 / a0);
        b1 = (float) (-(1.0 + c) / a0);
        a1 = (float) (-2.0 * c / a0);
        a2 = (float) ((1.0 - alpha) / a0);
    }

    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b0 * x - a2 * y;
        if (std::abs (z1) < 1.0e-15f) z1 = 0.0f;
        if (std::abs (z2) < 1.0e-15f) z2 = 0.0f;
        return y;
    }

    void reset() { z1 = z2 = 0.0f; }

private:
    float b0 = 1.0f, b1 = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
};

// De-esser, compressor, low-cut detector, lookahead and auto gain.
class VocalChain
{
public:
    struct Settings
    {
        float threshold = -18.0f, compress = 0.0f, attack = 10.0f, release = 120.0f;
        float makeupDb = 0.0f, mix = 1.0f, lowCutHz = 80.0f, deEss = 0.0f;
        bool autoGain = false, autoRelease = false, lookahead = false;
    };

    static int lookaheadSamples (double sampleRate) { return (int) std::lround (sampleRate * 0.005); }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        comp.prepare (sampleRate);
        size = lookaheadSamples (sampleRate);
        for (auto& d : delay) d.assign ((size_t) size, 0.0f);
        peaks.assign ((size_t) size + 1, 0.0f);
        for (auto& f : lowCut) f.reset();
        for (auto& f : essFilter) { f.reset(); f.set (5500.0f, sampleRate); }
        low = { 0.0f, 0.0f };
        splitCoeff = 1.0f - (float) std::exp (-2.0 * 3.14159265358979 * 5000.0 / sampleRate);
        essAttack = coeffFor (1.0f);
        essRelease = coeffFor (60.0f);
        autoCoeff = coeffFor (1000.0f);
        smoothCoeff = coeffFor (20.0f);
        essDb = averageDb = 0.0f;
        writePos = peakPos = 0;
        first = true;
    }

    void setSettings (const Settings& s)
    {
        settings = s;
        comp.setAutoRelease (s.autoRelease);
        comp.setParameters (s.threshold, 1.0f + 9.0f * s.compress, s.attack, s.release,
                            6.0f * s.compress);
        for (auto& f : lowCut) f.set (std::max (s.lowCutHz, 20.0f), sampleRate);
    }

    // Processes one sample per channel in place. Returns the input peak.
    float processFrame (float* x, int numChannels)
    {
        float inputPeak = 0.0f, detector = 0.0f, essPeak = 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            inputPeak = std::max (inputPeak, std::abs (x[ch]));
            const float filtered = lowCut[(size_t) ch].process (x[ch]);
            // At the bottom of the knob the low cut is off.
            detector = std::max (detector, std::abs (settings.lowCutHz > 20.5f ? filtered : x[ch]));
            essPeak = std::max (essPeak, std::abs (essFilter[(size_t) ch].process (x[ch])));
        }

        // With lookahead, hold each peak until the delayed audio has passed it.
        peaks[(size_t) peakPos] = detector;
        peakPos = (peakPos + 1) % (int) peaks.size();
        if (settings.lookahead)
            detector = *std::max_element (peaks.begin(), peaks.end());

        // De-esser: turns down the highs only when "s" sounds get loud.
        float essTarget = 0.0f;
        if (settings.deEss > 0.0f)
        {
            const float essLevel = 20.0f * std::log10 (std::max (essPeak, 1.0e-6f));
            const float essThreshold = -12.0f - 28.0f * settings.deEss;
            essTarget = std::min (12.0f, std::max (0.0f, essLevel - essThreshold) * 0.75f);
        }
        const float c = essTarget > essDb ? essAttack : essRelease;
        essDb = essTarget + c * (essDb - essTarget);
        if (essDb < 1.0e-6f) essDb = 0.0f;
        const float essGain = std::pow (10.0f, -essDb / 20.0f);

        const float compGain = comp.processSample (detector);

        // Auto gain gives back the average reduction, measured while there is signal.
        if (inputPeak > 0.003f)
            averageDb = comp.getReductionDb() + autoCoeff * (averageDb - comp.getReductionDb());

        const float makeupDb = settings.autoGain ? std::min (averageDb, 24.0f) : settings.makeupDb;
        const float targetMakeup = std::pow (10.0f, makeupDb / 20.0f);
        if (first) { makeup = targetMakeup; mix = settings.mix; first = false; }
        makeup = targetMakeup + smoothCoeff * (makeup - targetMakeup);
        mix = settings.mix + smoothCoeff * (mix - settings.mix);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& line = delay[(size_t) ch];
            const float delayed = line[(size_t) writePos];
            line[(size_t) writePos] = x[ch];
            const float dry = settings.lookahead ? delayed : x[ch];

            auto& l = low[(size_t) ch];
            l += splitCoeff * (dry - l);
            const float deEssed = dry + (essGain - 1.0f) * (dry - l);
            const float wet = deEssed * compGain * makeup;
            x[ch] = dry + mix * (wet - dry);
        }
        writePos = (writePos + 1) % size;
        return inputPeak;
    }

    float getReductionDb() const { return comp.getReductionDb(); }
    float getDeEssDb() const     { return essDb; }
    float getAutoGainDb() const  { return std::min (averageDb, 24.0f); }

private:
    float coeffFor (float ms) const { return (float) std::exp (-1.0 / (0.001 * ms * sampleRate)); }

    Compressor comp;
    Settings settings;
    std::array<HighPass, 2> lowCut, essFilter;
    std::array<std::vector<float>, 2> delay;
    std::vector<float> peaks;
    std::array<float, 2> low {};
    double sampleRate = 44100.0;
    int size = 1, writePos = 0, peakPos = 0;
    float splitCoeff = 0.0f, essAttack = 0.0f, essRelease = 0.0f, autoCoeff = 0.0f, smoothCoeff = 0.0f;
    float essDb = 0.0f, averageDb = 0.0f, makeup = 1.0f, mix = 1.0f;
    bool first = true;
};
