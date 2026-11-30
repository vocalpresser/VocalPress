#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

// The visual panel. Depends only on juce_gui_basics.
class PressPanel : public juce::Component
{
public:
    static constexpr int numBars = 96;

    PressPanel()
    {
        setup (threshold, thresholdLabel, "THRESHOLD");
        setup (compress, compressLabel, "COMPRESS");
        threshold.onValueChange = [this] { repaint(); };
        setup (attack,   attackLabel,   "ATTACK");
        setup (release,  releaseLabel,  "RELEASE");
        setup (makeup,   makeupLabel,   "MAKEUP");
        setup (mix,      mixLabel,      "MIX");
        compress.onValueChange = [this] { repaint(); };
        bars.fill (0.0f);
        setSize (720, 520);
    }

    juce::Slider threshold, compress, attack, release, makeup, mix;

    // Call about 30 times a second. level = input peak (0..1), reduction in dB.
    void update (float level, float newReductionDb)
    {
        std::move (bars.begin() + 1, bars.end(), bars.begin());
        bars.back() = juce::jlimit (0.0f, 1.0f, std::sqrt (level));

        // Rise instantly, fall gently, so the number is readable.
        reductionDb = std::max (newReductionDb, reductionDb * 0.85f);
        if (reductionDb < 0.05f)
            reductionDb = 0.0f;

        shownPress += 0.35f * ((float) compress.valueToProportionOfLength (compress.getValue()) - shownPress);
        shownSize += 0.35f * (sizeTarget() - shownSize);
        repaint();
    }

    // Jumps the press straight to the knob position (used for previews).
    void snapPress()
    {
        shownPress = (float) compress.valueToProportionOfLength (compress.getValue());
        shownSize = sizeTarget();
    }

    void paint (juce::Graphics& g) override
    {
        using juce::Colour;
        g.fillAll (Colour (0xff16181d));

        g.setColour (Colour (0xffe8e8ec));
        g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));
        g.drawText ("VOCAL PRESS", 20, 16, 250, 30, juce::Justification::centredLeft);

        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText ("VOCALS", 300, 391, 120, 16, juce::Justification::centred);

        // Gain reduction readout, top right
        const juce::Rectangle<float> box (554.0f, 12.0f, 150.0f, 62.0f);
        g.setColour (Colour (0xff0a0b0d));
        g.fillRoundedRectangle (box, 8.0f);
        g.setColour (Colour (0xffff6a3d));
        g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::bold)));
        const auto text = (reductionDb > 0.0f ? "-" : "") + juce::String (reductionDb, 1) + " dB";
        g.drawText (text, box.withTrimmedBottom (18.0f), juce::Justification::centred);
        g.setColour (Colour (0xff8a8f99));
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("GAIN REDUCTION", box.withTrimmedTop (40.0f), juce::Justification::centred);

        const float bedY    = 365.0f;
        const float topY    = 150.0f;                        // plate bottom, knob at 0
        const float plateY  = topY + shownPress * 160.0f;    // plate bottom, now
        const float centreX = 360.0f;

        // Frame columns and bed
        g.setColour (Colour (0xff333843));
        g.fillRect (112.0f, 82.0f, 22.0f, bedY - 82.0f);
        g.fillRect (586.0f, 82.0f, 22.0f, bedY - 82.0f);
        g.fillRect (112.0f, 82.0f, 496.0f, 18.0f);
        g.fillRoundedRectangle (90.0f, bedY, 540.0f, 24.0f, 4.0f);

        // Cylinder and piston rod
        g.setColour (Colour (0xffc9ced8));
        // Threshold sizes the yellow press only: lower = smaller and narrower.
        const float sizeW = 0.35f + 0.65f * shownSize;
        const float sizeH = 0.60f + 0.40f * shownSize;
        const float plateH = 28.0f * sizeH;
        g.fillRect (centreX - 16.0f * sizeW, 99.0f, 32.0f * sizeW, plateY - plateH - 98.0f);
        g.setColour (Colour (0xffd99a1e));
        g.fillRoundedRectangle (centreX - 38.0f * sizeW, 86.0f, 76.0f * sizeW, 34.0f * sizeH, 6.0f * sizeH);

        // Vocals: live waveform squeezed between the plate and the bed
        const float room  = bedY - plateY;
        const float width = 280.0f + shownPress * 150.0f;    // squashed things spread out
        const float step  = width / (float) numBars;
        const float midY  = plateY + room * 0.5f;

        g.setColour (Colour (0xff45d6e8));
        for (int i = 0; i < numBars; ++i)
        {
            const float t = (float) i / (float) (numBars - 1);
            const float envelope = std::sin (t * juce::MathConstants<float>::pi);
            // A resting shape keeps the vocals visible during silence.
            const float resting = envelope * (0.35f + 0.25f * std::abs (std::sin ((float) i * 0.47f)));
            const float amount = juce::jlimit (0.04f, 1.0f, std::max (bars[(size_t) i], resting));
            const float h = amount * room;
            g.fillRoundedRectangle (centreX - width * 0.5f + (float) i * step,
                                    midY - h * 0.5f, step * 0.65f, h, step * 0.3f);
        }

        // Press plate with hazard stripes
        const juce::Rectangle<float> plate (centreX - 220.0f * sizeW, plateY - plateH, 440.0f * sizeW, plateH);
        g.setColour (Colour (0xffd99a1e));
        g.fillRect (plate);
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (plate.toNearestInt());
            g.setColour (Colour (0xff202228));
            for (float x = plate.getX() - 30.0f; x < plate.getRight(); x += 36.0f)
            {
                juce::Path stripe;
                stripe.addQuadrilateral (x, plate.getBottom(), x + 16.0f, plate.getBottom(),
                                         x + 40.0f, plate.getY(), x + 24.0f, plate.getY());
                g.fillPath (stripe);
            }
        }
    }

    void resized() override
    {
        threshold.setBounds (230, 408, 120, 92);
        thresholdLabel.setBounds (230, 498, 120, 18);
        compress.setBounds (370, 408, 120, 92);
        compressLabel.setBounds (370, 498, 120, 18);
        place (attack, attackLabel, 20);
        place (release, releaseLabel, 105);
        place (makeup, makeupLabel, 530);
        place (mix, mixLabel, 615);
    }

private:
    float sizeTarget()
    {
        return (float) threshold.valueToProportionOfLength (threshold.getValue());
    }

    void setup (juce::Slider& s, juce::Label& l, const char* name)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
        s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffff6a3d));
        s.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        l.setText (name, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        addAndMakeVisible (s);
        addAndMakeVisible (l);
    }

    void place (juce::Slider& s, juce::Label& l, int x)
    {
        l.setBounds (x, 418, 85, 18);
        s.setBounds (x, 436, 85, 76);
    }

    juce::Label thresholdLabel, compressLabel, attackLabel, releaseLabel, makeupLabel, mixLabel;
    std::array<float, numBars> bars {};
    float reductionDb = 0.0f, shownPress = 0.0f, shownSize = 1.0f;
};
