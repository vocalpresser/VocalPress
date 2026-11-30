#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include "VocalChain.h"
#include "PressPanel.h"

class CompProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    CompProcessor()
        : AudioProcessor (BusesProperties()
              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "PARAMS", createLayout())
    {
        otherSlot = params.copyState();
    }

    ~CompProcessor() override { cancelPendingUpdate(); }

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
        add ("lowcut",    "Low Cut (Hz)",   { 20.0f, 300.0f, 1.0f, 0.6f },    80.0f);
        add ("deess",     "De-ess (%)",     { 0.0f, 100.0f, 1.0f },            0.0f);

        auto addSwitch = [&layout] (const char* id, const char* name)
        {
            layout.add (std::make_unique<juce::AudioParameterBool> (
                juce::ParameterID { id, 1 }, name, false));
        };
        addSwitch ("autogain",    "Auto Gain");
        addSwitch ("autorelease", "Auto Release");
        addSwitch ("lookahead",   "Lookahead");
        return layout;
    }

    void prepareToPlay (double sampleRate, int) override
    {
        chain.prepare (sampleRate);
        lookaheadOn = get ("lookahead") > 0.5f;
        handleAsyncUpdate();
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

        VocalChain::Settings s;
        s.threshold   = get ("threshold");
        s.compress    = get ("compress") * 0.01f;   // ratio 1:1 to 10:1, knee 0 to 6 dB
        s.attack      = get ("attack");
        s.release     = get ("release");
        s.makeupDb    = get ("makeup");
        s.mix         = get ("mix") * 0.01f;
        s.lowCutHz    = get ("lowcut");
        s.deEss       = get ("deess") * 0.01f;
        s.autoGain    = get ("autogain") > 0.5f;
        s.autoRelease = get ("autorelease") > 0.5f;
        s.lookahead   = get ("lookahead") > 0.5f;
        chain.setSettings (s);

        if (lookaheadOn.exchange (s.lookahead) != s.lookahead)
            triggerAsyncUpdate();   // tell the host about the new latency

        const int numChannels = std::min (buffer.getNumChannels(), 2);
        auto* const* data = buffer.getArrayOfWritePointers();
        float blockPeak = 0.0f, blockReduction = 0.0f, blockDeEss = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float frame[2] = { 0.0f, 0.0f };
            for (int ch = 0; ch < numChannels; ++ch)
                frame[ch] = data[ch][i];

            blockPeak = std::max (blockPeak, chain.processFrame (frame, numChannels));
            blockReduction = std::max (blockReduction, chain.getReductionDb());
            blockDeEss = std::max (blockDeEss, chain.getDeEssDb());

            for (int ch = 0; ch < numChannels; ++ch)
                data[ch][i] = frame[ch];
        }

        storeMax (meterPeak, blockPeak);
        storeMax (meterReduction, blockReduction);
        storeMax (meterDeEss, blockDeEss);
        meterAutoGain = chain.getAutoGainDb();
    }

    juce::AudioProcessorEditor* createEditor() override;

    // Loudest values since the editor last asked.
    std::atomic<float> meterPeak { 0.0f }, meterReduction { 0.0f };
    std::atomic<float> meterDeEss { 0.0f }, meterAutoGain { 0.0f };

    int getSlot() const { return slot; }

    // A/B compare: keeps the current settings and loads the other set.
    void selectSlot (int newSlot)
    {
        if (newSlot == slot)
            return;

        auto next = otherSlot.createCopy();
        otherSlot = params.copyState();
        slot = newSlot;
        params.replaceState (next);
    }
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

    // Saves and restores both A/B sets with the FL project.
    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement root ("VOCALPRESS");
        root.setAttribute ("slot", slot);
        if (auto current = params.copyState().createXml()) root.addChildElement (current.release());
        if (auto other = otherSlot.createXml())            root.addChildElement (other.release());
        copyXmlToBinary (root, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr)
            return;

        if (xml->hasTagName (params.state.getType()))   // saved by an older version
        {
            params.replaceState (juce::ValueTree::fromXml (*xml));
            otherSlot = params.copyState();
            slot = 0;
        }
        else if (xml->hasTagName ("VOCALPRESS") && xml->getNumChildElements() == 2)
        {
            slot = xml->getIntAttribute ("slot");
            otherSlot = juce::ValueTree::fromXml (*xml->getChildElement (1));
            params.replaceState (juce::ValueTree::fromXml (*xml->getChildElement (0)));
        }
    }

private:
    static void storeMax (std::atomic<float>& target, float value)
    {
        auto current = target.load();
        while (value > current && ! target.compare_exchange_weak (current, value)) {}
    }

    void handleAsyncUpdate() override
    {
        setLatencySamples (lookaheadOn ? VocalChain::lookaheadSamples (getSampleRate()) : 0);
    }

    float get (const char* id) const { return params.getRawParameterValue (id)->load(); }

    juce::AudioProcessorValueTreeState params;
    VocalChain chain;
    juce::ValueTree otherSlot;
    int slot = 0;
    std::atomic<bool> lookaheadOn { false };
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
        attach ("lowcut", panel.lowCut);
        attach ("deess",  panel.deEss);
        attachSwitch ("autogain",    panel.autoGain);
        attachSwitch ("autorelease", panel.autoRelease);
        attachSwitch ("lookahead",   panel.lookahead);
        panel.onSlot = [this] (int s) { processor.selectSlot (s); };
        panel.showSlot (processor.getSlot());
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

    void attachSwitch (const char* id, juce::Button& button)
    {
        switches.add (new juce::AudioProcessorValueTreeState::ButtonAttachment (
            processor.getParams(), id, button));
    }

    void timerCallback() override
    {
        panel.showSlot (processor.getSlot());
        panel.deEssDb = processor.meterDeEss.exchange (0.0f);
        panel.autoGainDb = processor.meterAutoGain.load();
        panel.update (processor.meterPeak.exchange (0.0f),
                      processor.meterReduction.exchange (0.0f));
    }

    CompProcessor& processor;
    PressPanel panel;
    juce::OwnedArray<Attachment> attachments;   // destroyed before the panel
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> switches;
};

juce::AudioProcessorEditor* CompProcessor::createEditor() { return new CompEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CompProcessor(); }
