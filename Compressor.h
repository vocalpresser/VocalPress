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

    void reset() { reductionDb = 0.0f; }

    void setParameters (float thresholdDb, float newRatio, float attackMs,
                        float releaseMs, float kneeDb)
    {
        threshold    = thresholdDb;
        ratio        = std::max (1.0f, newRatio);
        knee         = std::max (0.0f, kneeDb);
        attackCoeff  = timeToCoeff (attackMs);
        releaseCoeff = timeToCoeff (releaseMs);
    }

    // peak = loudest absolute sample across channels. Returns linear gain.
    float processSample (float peak)
    {
        const float inputDb = 20.0f * std::log10 (std::max (peak, 1.0e-6f));
        const float target  = staticReduction (inputDb);

        // Smooth the gain reduction: attack when it rises, release when it falls.
        const float coeff = target > reductionDb ? attackCoeff : releaseCoeff;
        reductionDb = target + coeff * (reductionDb - target);

        if (reductionDb < 1.0e-6f)
            reductionDb = 0.0f;   // avoids denormals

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
    float reductionDb = 0.0f;
};
