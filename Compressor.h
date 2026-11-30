#pragma once
#include <algorithm>
#include <cmath>

// Feed-forward, stereo-linked compressor with soft knee.
// Plain C++ (no JUCE), so it can be tested or reused on its own.
class Compressor
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        reset();
    }

    void reset() { reductionDb = fastDb = slowDb = 0.0f; }

    // Auto release: short peaks recover fast, long loud phrases recover slowly.
    void setAutoRelease (bool shouldBeOn) { autoRelease = shouldBeOn; }

    void setParameters (float thresholdDb, float newRatio, float attackMs,
                        float releaseMs, float kneeDb)
    {
        threshold    = thresholdDb;
        ratio        = std::max (1.0f, newRatio);
        knee         = std::max (0.0f, kneeDb);
        attackCoeff  = timeToCoeff (attackMs);
        releaseCoeff = timeToCoeff (releaseMs);
        fastCoeff    = timeToCoeff (60.0f);
        slowUpCoeff  = timeToCoeff (300.0f);
        slowDownCoeff = timeToCoeff (900.0f);
    }

    // peak = loudest absolute sample across channels. Returns linear gain.
    float processSample (float peak)
    {
        const float inputDb = 20.0f * std::log10 (std::max (peak, 1.0e-6f));
        const float target  = staticReduction (inputDb);

        // Smooth the gain reduction: attack when it rises, release when it falls.
        const float release = autoRelease ? fastCoeff : releaseCoeff;
        const float coeff = target > fastDb ? attackCoeff : release;
        fastDb = target + coeff * (fastDb - target);

        const float slowCoeff = fastDb > slowDb ? slowUpCoeff : slowDownCoeff;
        slowDb = fastDb + slowCoeff * (slowDb - fastDb);

        if (fastDb < 1.0e-6f) fastDb = 0.0f;   // avoids denormals
        if (slowDb < 1.0e-6f) slowDb = 0.0f;

        reductionDb = autoRelease ? std::max (fastDb, slowDb) : fastDb;

        return std::pow (10.0f, -reductionDb / 20.0f);
    }

    float getReductionDb() const { return reductionDb; }

    // How many dB to turn down for a steady input level.
    float staticReduction (float inputDb) const
    {
        const float over  = inputDb - threshold;
        const float slope = 1.0f - 1.0f / ratio;

        if (2.0f * over <= -knee)
            return 0.0f;

        if (2.0f * over < knee)   // inside the soft knee
        {
            const float x = over + knee * 0.5f;
            return slope * x * x / (2.0f * knee);
        }

        return slope * over;
    }

private:
    float timeToCoeff (float ms) const
    {
        return std::exp (-1.0f / (0.001f * std::max (ms, 0.01f) * (float) sampleRate));
    }

    double sampleRate = 44100.0;
    float threshold = -18.0f, ratio = 4.0f, knee = 6.0f;
    float attackCoeff = 0.0f, releaseCoeff = 0.0f;
    float reductionDb = 0.0f, fastDb = 0.0f, slowDb = 0.0f;
    float fastCoeff = 0.0f, slowUpCoeff = 0.0f, slowDownCoeff = 0.0f;
    bool autoRelease = false;
};
