#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include "Compressor.h"
#include "PressPanel.h"

class CompProcessor : public juce::AudioProcessor
{
public:
    CompProcessor()
        : AudioProcessor (BusesProperties()
              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "PARAMS", createLayout())
    {
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        auto add = [&layout] (const char* id, const char* name,
                              juce::NormalisableRange<float> range, float def)
        {
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { id, 1 }, name, range, def));
        };

        add ("threshold", "Threshold (dB)", { -60.0f, 0.0f, 0.1f },          -18.0f);
        add ("compress",  "Compress (%)",   { 0.0f, 100.0f, 1.0f },            0.0f);
        add ("attack",    "Attack (ms)",    { 0.1f, 200.0f, 0.1f, 0.4f },     10.0f);
        add ("release",   "Release (ms)",   { 10.0f, 1000.0f, 1.0f, 0.4f },  120.0f);
        add ("makeup",    "Makeup (dB)",    { 0.0f, 24.0f, 0.1f },             0.0f);
        add ("mix",       "Mix (%)",        { 0.0f, 100.0f, 1.0f },          100.0f);
        return layout;
    }

    void prepareToPlay (double sampleRate, int) override
    {
        comp.prepare (sampleRate);
        makeup.reset (sampleRate, 0.02);
        mix.reset (sampleRate, 0.02);
        makeup.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("makeup")));
        mix.setCurrentAndTargetValue (get ("mix") * 0.01f);
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto out = layouts.getMainOutputChannelSet();
        return out == layouts.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    using juce::AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;

        // Compress drives ratio (1:1 to 10:1) and knee (0 to 6 dB).
        const float amount = get ("compress") * 0.01f;
        comp.setParameters (get ("threshold"), 1.0f + 9.0f * amount, get ("attack"),
                            get ("release"), 6.0f * amount);
        makeup.setTargetValue (juce::Decibels::decibelsToGain (get ("makeup")));
        mix.setTargetValue (get ("mix") * 0.01f);

        const int numChannels = buffer.getNumChannels();
        auto* const* data = buffer.getArrayOfWritePointers();
        float blockPeak = 0.0f, blockReduction = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                peak = std::max (peak, std::abs (data[ch][i]));

            const float wet = comp.processSample (peak) * makeup.getNextValue();
            blockPeak = std::max (blockPeak, peak);
            blockReduction = std::max (blockReduction, comp.getReductionDb());
            const float m = mix.getNextValue();
            const float gain = (1.0f - m) + m * wet;

            for (int ch = 0; ch < numChannels; ++ch)
                data[ch][i] *= gain;
        }

        storeMax (meterPeak, blockPeak);
        storeMax (meterReduction, blockReduction);
    }

    juce::AudioProcessorEditor* createEditor() override;

    // Loudest values since the editor last asked.
    std::atomic<float> meterPeak { 0.0f }, meterReduction { 0.0f };
    juce::AudioProcessorValueTreeState& getParams() { return params; }

    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Simple Compressor"; }
    bool acceptsMidi() const override           { return false; }
    bool producesMidi() const override          { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override               { return 1; }
    int getCurrentProgram() override            { return 0; }
    void setCurrentProgram (int) override       {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    // Saves and restores settings with the FL project.
    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (auto xml = params.copyState().createXml())
            copyXmlToBinary (*xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            if (xml->hasTagName (params.state.getType()))
                params.replaceState (juce::ValueTree::fromXml (*xml));
    }

private:
    static void storeMax (std::atomic<float>& target, float value)
    {
        auto current = target.load();
        while (value > current && ! target.compare_exchange_weak (current, value)) {}
    }

    float get (const char* id) const { return params.getRawParameterValue (id)->load(); }

    juce::AudioProcessorValueTreeState params;
    Compressor comp;
    juce::SmoothedValue<float> makeup, mix;
};

class CompEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CompEditor (CompProcessor& p) : AudioProcessorEditor (p), processor (p)
    {
        addAndMakeVisible (panel);
        attach ("threshold", panel.threshold);
        attach ("compress", panel.compress);
        attach ("attack",   panel.attack);
        attach ("release",  panel.release);
        attach ("makeup",   panel.makeup);
        attach ("mix",      panel.mix);
        panel.snapPress();
        setSize (panel.getWidth(), panel.getHeight());
        startTimerHz (30);
    }

    void resized() override { panel.setBounds (getLocalBounds()); }

private:
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    void attach (const char* id, juce::Slider& slider)
    {
        attachments.add (new Attachment (processor.getParams(), id, slider));
    }

    void timerCallback() override
    {
        panel.update (processor.meterPeak.exchange (0.0f),
                      processor.meterReduction.exchange (0.0f));
    }

    CompProcessor& processor;
    PressPanel panel;
    juce::OwnedArray<Attachment> attachments;   // destroyed before the panel
};

juce::AudioProcessorEditor* CompProcessor::createEditor() { return new CompEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CompProcessor(); }
