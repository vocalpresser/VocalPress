#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <vector>

// The visual panel. Depends only on juce_gui_basics.
class PressPanel : public juce::Component
{
public:
    static constexpr int numBars = 80;

    PressPanel()
    {
        setup (threshold, 0, "THRESHOLD", "lower = catches more", true);
        setup (compress,  1, "COMPRESS",  "higher = squeezes harder", true);
        setup (attack,    2, "ATTACK",    "grab speed (ms)", false);
        setup (release,   3, "RELEASE",   "let go (ms)", false);
        setup (makeup,    4, "MAKEUP",    "add volume (dB)", false);
        setup (mix,       5, "MIX",       "effect amount (%)", false);
        setup (lowCut, 6, "LOW CUT", "ignores thumps (Hz)", false);
        setup (deEss,  7, "DE-ESS",  "softens S sounds", false);

        const char* modeNames[] = { "SMOOTH", "PUNCHY", "AGGRESSIVE" };
        for (int i = 0; i < 3; ++i)
        {
            modes[(size_t) i].setButtonText (modeNames[i]);
            modes[(size_t) i].onClick = [this, i] { applyMode (i); };
            addAndMakeVisible (modes[(size_t) i]);
        }
        for (int i = 0; i < 2; ++i)
        {
            auto& b = slots[(size_t) i];
            b.setButtonText (i == 0 ? "A" : "B");
            b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff6a3d));
            b.onClick = [this, i] { showSlot (i); if (onSlot) onSlot (i); };
            addAndMakeVisible (b);
        }
        showSlot (0);

        autoGain.setButtonText ("Auto gain");
        autoRelease.setButtonText ("Auto release");
        lookahead.setButtonText ("Lookahead 5 ms");
        autoGain.onStateChange = [this] { makeup.setEnabled (! autoGain.getToggleState()); };
        autoRelease.onStateChange = [this] { release.setEnabled (! autoRelease.getToggleState()); };
        for (auto* t : { &autoGain, &autoRelease, &lookahead })
            addAndMakeVisible (*t);

        bars.fill (0.0f);
        cuts.fill (0.0f);
        setSize (720, 690);
    }

    juce::Slider lowCut, deEss;
    juce::ToggleButton autoGain, autoRelease, lookahead;
    std::function<void (int)> onSlot;       // A/B button pressed
    float deEssDb = 0.0f, autoGainDb = 0.0f;

    void showSlot (int slot)
    {
        for (int i = 0; i < 2; ++i)
            slots[(size_t) i].setToggleState (i == slot, juce::dontSendNotification);
    }

    // Starting points. Threshold is left alone because it depends on your level.
    void applyMode (int mode)
    {
        const double attackMs[]  = { 15.0, 30.0, 3.0 };
        const double releaseMs[] = { 150.0, 80.0, 60.0 };
        const double amount[]    = { 30.0, 50.0, 85.0 };
        attack.setValue (attackMs[mode], juce::sendNotificationSync);
        release.setValue (releaseMs[mode], juce::sendNotificationSync);
        compress.setValue (amount[mode], juce::sendNotificationSync);
        autoRelease.setToggleState (mode == 0, juce::sendNotificationSync);
    }

    juce::Slider threshold, compress, attack, release, makeup, mix;

    // Call about 30 times a second. level = input peak (0..1), reduction in dB.
    void update (float level, float newReductionDb)
    {
        std::move (bars.begin() + 1, bars.end(), bars.begin());
        std::move (cuts.begin() + 1, cuts.end(), cuts.begin());
        bars.back() = juce::jlimit (0.0f, 1.0f, std::sqrt (level));
        cuts.back() = newReductionDb;

        const float db = 20.0f * std::log10 (std::max (level, 0.001f));
        loudnessDb = std::max (db, loudnessDb - 1.5f);
        punch = std::max (juce::jlimit (0.0f, 1.0f, newReductionDb / 15.0f), punch * 0.8f);

        // Rise instantly, fall gently, so the number is readable.
        reductionDb = std::max (newReductionDb, reductionDb * 0.85f);
        if (reductionDb < 0.05f)
            reductionDb = 0.0f;

        // Keep the status message steady between words.
        quietFrames = level > 0.003f ? 0 : quietFrames + 1;
        heldDb = std::max (newReductionDb, heldDb * 0.93f);

        shownPress += 0.35f * (knob (compress) - shownPress);
        shownSize  += 0.35f * (knob (threshold) - shownSize);
        ++frame;
        moveSparks (newReductionDb);
        repaint();
    }

    // Jumps the press straight to the knob positions.
    void snapPress()
    {
        shownPress = knob (compress);
        shownSize  = knob (threshold);
    }

    void paint (juce::Graphics& g) override
    {
        using juce::Colour;
        const Colour white (0xffe8e8ec), grey (0xff8a8f99), yellow (0xffd99a1e),
                     orange (0xffff6a3d), cyan (0xff45d6e8), steel (0xff333843);

        g.setGradientFill (juce::ColourGradient (Colour (0xff1d2028), 0.0f, 0.0f,
                                                 Colour (0xff111216), 0.0f, 690.0f, false));
        g.fillAll();

        text (g, "VOCAL PRESS", { 20, 14, 260, 30 }, 24.0f, white, juce::Justification::centredLeft);

        // Plain-English status
        juce::String status;
        Colour statusColour = grey;
        if (quietFrames > 30)                 status = "Play your vocals";
        else if (compress.getValue() <= 0.0)  status = "Off: turn COMPRESS up";
        else if (heldDb < 0.5f)             { status = "Not squeezing: turn THRESHOLD down"; statusColour = yellow; }
        else if (heldDb < 4.0f)             { status = "Light squeeze"; statusColour = cyan; }
        else if (heldDb < 9.0f)             { status = "Solid squeeze"; statusColour = Colour (0xff6fe08a); }
        else                                { status = "Heavy squash!"; statusColour = orange; }
        text (g, status, { 20, 46, 400, 22 }, 15.0f, statusColour, juce::Justification::centredLeft);

        // Big gain reduction number, top right
        const juce::Rectangle<float> box (540.0f, 10.0f, 164.0f, 68.0f);
        g.setColour (Colour (0xff08090b));
        g.fillRoundedRectangle (box, 10.0f);
        g.setColour (orange.withAlpha (0.25f + 0.75f * punch));
        g.drawRoundedRectangle (box, 10.0f, 2.0f);
        const auto number = (reductionDb > 0.0f ? "-" : "") + juce::String (reductionDb, 1) + " dB";
        text (g, number, box.withTrimmedBottom (18.0f), 32.0f, orange);
        text (g, "TURNED DOWN BY", box.withTrimmedTop (44.0f), 11.0f, grey);

        const float bedY = 385.0f, centreX = 360.0f;

        // Left meter: how loud the vocal is, with the threshold marked on it
        const juce::Rectangle<float> in (38.0f, 125.0f, 24.0f, 260.0f);
        auto yFor = [&in] (float db) { return juce::jmap (juce::jlimit (-60.0f, 0.0f, db), -60.0f, 0.0f, in.getBottom(), in.getY()); };
        const float thresholdY = yFor ((float) threshold.getValue());
        const float levelY = yFor (loudnessDb);
        g.setColour (Colour (0xff08090b));
        g.fillRect (in);
        g.setColour (cyan);
        g.fillRect (in.withTop (levelY));
        if (levelY < thresholdY)
        {
            g.setColour (orange);          // the part above the threshold gets squeezed
            g.fillRect (in.withTop (levelY).withBottom (thresholdY));
        }
        g.setColour (white);
        g.fillRect (28.0f, thresholdY - 1.5f, 44.0f, 3.0f);
        text (g, "LOUDNESS", { 10, 100, 80, 16 }, 11.0f, white);
        text (g, "line = threshold", { 5, 391, 90, 14 }, 10.0f, grey);

        // Right meter: how much is being turned down right now
        const juce::Rectangle<float> out (658.0f, 125.0f, 24.0f, 260.0f);
        g.setColour (Colour (0xff08090b));
        g.fillRect (out);
        g.setColour (orange);
        g.fillRect (out.withHeight (out.getHeight() * juce::jlimit (0.0f, 1.0f, reductionDb / 24.0f)));
        text (g, "SQUEEZE", { 630, 100, 80, 16 }, 11.0f, white);
        text (g, "0 to 24 dB", { 625, 391, 90, 14 }, 10.0f, grey);

        // Frame and bed
        g.setColour (steel);
        g.fillRect (112.0f, 88.0f, 22.0f, bedY - 88.0f);
        g.fillRect (586.0f, 88.0f, 22.0f, bedY - 88.0f);
        g.fillRect (112.0f, 88.0f, 496.0f, 18.0f);
        g.fillRoundedRectangle (96.0f, bedY, 528.0f, 22.0f, 4.0f);

        // Compress sets how low the press sits; live squeezing makes it pump.
        const float plateY = 155.0f + shownPress * 135.0f + punch * 35.0f;
        const float shake = punch > 0.5f ? (frame % 2 == 0 ? 2.0f : -2.0f) * punch : 0.0f;
        const float sizeW = 0.35f + 0.65f * shownSize;   // lower threshold = smaller press
        const float sizeH = 0.60f + 0.40f * shownSize;
        const float plateH = 28.0f * sizeH;

        // Vocals: faded = before compression, bright = after
        const float room  = bedY - plateY - 4.0f;
        const float width = 300.0f + shownPress * 135.0f;
        const float step  = width / (float) numBars;
        const float midY  = bedY - 2.0f - room * 0.5f;

        for (int i = 0; i < numBars; ++i)
        {
            const float x = centreX - width * 0.5f + (float) i * step;
            const float before = juce::jlimit (0.02f, 1.0f, bars[(size_t) i]) * room;
            // sqrt display scale, so half the dB per step
            const float after = std::max (2.0f, before * std::pow (10.0f, -0.025f * cuts[(size_t) i]));
            const auto colour = cyan.interpolatedWith (orange, juce::jlimit (0.0f, 1.0f, cuts[(size_t) i] / 10.0f));

            g.setColour (white.withAlpha (0.2f));
            g.fillRoundedRectangle (x, midY - before * 0.5f, step * 0.7f, before, step * 0.3f);
            g.setColour (colour);
            g.fillRoundedRectangle (x, midY - after * 0.5f, step * 0.7f, after, step * 0.3f);
        }

        // The yellow press
        g.setColour (Colour (0xffc9ced8));
        g.fillRect (centreX - 16.0f * sizeW + shake, 105.0f, 32.0f * sizeW, plateY - plateH - 104.0f);
        g.setColour (yellow);
        g.fillRoundedRectangle (centreX - 38.0f * sizeW, 92.0f, 76.0f * sizeW, 34.0f * sizeH, 6.0f);

        const juce::Rectangle<float> plate (centreX - 220.0f * sizeW + shake, plateY - plateH,
                                            440.0f * sizeW, plateH);
        if (punch > 0.02f)
        {
            g.setColour (orange.withAlpha (0.35f * punch));
            g.fillRoundedRectangle (plate.expanded (8.0f * punch), 8.0f);
        }
        g.setColour (yellow);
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

        for (const auto& s : sparks)
        {
            g.setColour (yellow.brighter (0.6f).withAlpha (juce::jlimit (0.0f, 1.0f, s.life)));
            g.drawLine (s.x, s.y, s.x - s.vx * 1.5f, s.y - s.vy * 1.5f, 2.0f);
        }

        g.setColour (steel);
        g.fillRect (20.0f, 573.0f, 680.0f, 1.0f);
        text (g, "VOCAL MODES", { 20, 580, 270, 16 }, 11.0f, grey);
        text (g, "COMPARE", { 632, 580, 74, 16 }, 11.0f, grey);
        if (deEssDb > 0.1f)
            text (g, "de-ess -" + juce::String (deEssDb, 1) + " dB", { 540, 80, 164, 16 }, 11.0f, cyan);
        if (autoGain.getToggleState())
            text (g, "auto gain +" + juce::String (autoGainDb, 1) + " dB", { 400, 46, 132, 22 }, 11.0f, cyan);

        text (g, "YOUR VOCALS:   faded = before   |   bright = after",
              { 160, 412, 400, 18 }, 12.0f, white);
    }

    void resized() override
    {
        place (attack,    2, 12,  455, 90,  82);
        place (release,   3, 112, 455, 90,  82);
        place (threshold, 0, 220, 445, 130, 98);
        place (compress,  1, 380, 445, 130, 98);
        place (makeup,    4, 520, 455, 90,  82);
        place (mix,       5, 618, 455, 90,  82);

        modes[0].setBounds (20, 604, 80, 30);
        modes[1].setBounds (106, 604, 80, 30);
        modes[2].setBounds (192, 604, 98, 30);

        names[6].setBounds (300, 580, 90, 16);
        lowCut.setBounds (300, 598, 90, 68);
        hints[6].setBounds (290, 668, 110, 16);
        names[7].setBounds (395, 580, 90, 16);
        deEss.setBounds (395, 598, 90, 68);
        hints[7].setBounds (392, 668, 100, 16);

        autoGain.setBounds (500, 584, 130, 26);
        autoRelease.setBounds (500, 614, 130, 26);
        lookahead.setBounds (500, 644, 130, 26);

        slots[0].setBounds (636, 604, 30, 30);
        slots[1].setBounds (672, 604, 30, 30);
    }

private:
    struct Spark { float x, y, vx, vy, life; };

    static float knob (juce::Slider& s)
    {
        return (float) s.valueToProportionOfLength (s.getValue());
    }

    static void text (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r,
                      float size, juce::Colour c,
                      juce::Justification j = juce::Justification::centred)
    {
        g.setColour (c);
        g.setFont (juce::Font (juce::FontOptions (size, juce::Font::bold)));
        g.drawFittedText (t, r.toNearestInt(), j, 1);
    }

    void moveSparks (float db)
    {
        for (auto& s : sparks)
        {
            s.x += s.vx;  s.y += s.vy;  s.vy += 0.8f;  s.life -= 0.1f;
        }
        sparks.erase (std::remove_if (sparks.begin(), sparks.end(),
                          [] (const Spark& s) { return s.life <= 0.0f; }), sparks.end());

        // Sparks fly from the plate corners when squeezing hard.
        if (db < 6.0f || sparks.size() > 40)
            return;

        const float half = 220.0f * (0.35f + 0.65f * shownSize);
        const float y = 155.0f + shownPress * 135.0f + punch * 35.0f;
        for (float side : { -1.0f, 1.0f })
            sparks.push_back ({ 360.0f + side * half, y,
                                side * (2.0f + 5.0f * random.nextFloat()),
                                -6.0f * random.nextFloat(), 1.0f });
    }

    void setup (juce::Slider& s, int i, const char* name, const char* hint, bool main)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
        s.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (main ? 0xffff6a3d : 0xff45d6e8));
        s.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setTooltip (hint);

        auto style = [] (juce::Label& l, const char* t, float size, juce::Colour c)
        {
            l.setText (t, juce::dontSendNotification);
            l.setJustificationType (juce::Justification::centred);
            l.setFont (juce::Font (juce::FontOptions (size, juce::Font::bold)));
            l.setColour (juce::Label::textColourId, c);
            l.setBorderSize (juce::BorderSize<int> (0));
        };
        style (names[(size_t) i], name, main ? 15.0f : 12.0f, juce::Colours::white);
        style (hints[(size_t) i], hint, main ? 12.0f : 10.0f, juce::Colour (0xffaab0bb));

        addAndMakeVisible (s);
        addAndMakeVisible (names[(size_t) i]);
        addAndMakeVisible (hints[(size_t) i]);
    }

    // Centres a knob and its two labels in the given column.
    void place (juce::Slider& s, int i, int x, int y, int w, int h)
    {
        const bool main = i < 2;
        names[(size_t) i].setBounds (x - 10, 438, w + 20, 18);
        s.setBounds (x, main ? y + 12 : y + 4, w, main ? h - 4 : h);
        hints[(size_t) i].setBounds (x - (main ? 12 : 3), 548, w + (main ? 24 : 6), 18);
    }

    std::array<juce::Label, 8> names, hints;
    std::array<juce::TextButton, 3> modes;
    std::array<juce::TextButton, 2> slots;
    std::array<float, numBars> bars {}, cuts {};
    std::vector<Spark> sparks;
    juce::Random random;
    float reductionDb = 0.0f, heldDb = 0.0f, loudnessDb = -60.0f, punch = 0.0f;
    float shownPress = 0.0f, shownSize = 1.0f;
    int quietFrames = 100, frame = 0;
};
