#include "PluginEditor.h"

namespace col
{
    const juce::Colour bg (0xff0b0d10), card (0xff14181d), line (0xff262d35),
                       text (0xffd9dee3), dim (0xff7d8893), accent (0xff3fd0b6), hot (0xffe0574f);
}

AbissalLook::AbissalLook()
{
    setColour (juce::Slider::textBoxTextColourId, col::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, col::dim);
    setColour (juce::ToggleButton::textColourId, col::text);
    setColour (juce::ToggleButton::tickColourId, col::accent);
    setColour (juce::ToggleButton::tickDisabledColourId, col::dim);
    setColour (juce::ComboBox::backgroundColourId, col::card);
    setColour (juce::ComboBox::outlineColourId, col::line);
    setColour (juce::ComboBox::textColourId, col::text);
    setColour (juce::PopupMenu::backgroundColourId, col::card);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, col::line);
}

void AbissalLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                                    float pos, float a0, float a1, juce::Slider&)
{
    const float r = (float) juce::jmin (w, h) * 0.5f - 4.0f;
    const float cx = (float) x + (float) w * 0.5f, cy = (float) y + (float) h * 0.5f;
    const float a = a0 + pos * (a1 - a0);
    juce::Path back, val;
    back.addCentredArc (cx, cy, r, r, 0, a0, a1, true);
    val.addCentredArc (cx, cy, r, r, 0, a0, a, true);
    const juce::PathStrokeType st (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (col::line);   g.strokePath (back, st);
    g.setColour (col::accent); g.strokePath (val, st);
    g.setColour (col::card.brighter (0.12f)); g.fillEllipse (cx - r + 6, cy - r + 6, 2 * r - 12, 2 * r - 12);
    g.setColour (col::text);
    g.drawLine (cx, cy, cx + (r - 7) * std::sin (a), cy - (r - 7) * std::cos (a), 2.0f);
}

Knob::Knob (juce::AudioProcessorValueTreeState& s, const juce::String& id)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
    auto* p = s.getParameter (id);
    name.setText (p->getName (40), juce::dontSendNotification);
    name.setJustificationType (juce::Justification::centred);
    name.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (slider); addAndMakeVisible (name);
    att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    slider.setTextValueSuffix (" " + p->getLabel());
    slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (15));
    slider.setBounds (r);
}

Panel::Panel (AbissalProcessor& p) : proc (p), meters (p)
{
    struct Def { const char* title; const char* on; juce::StringArray ids; };
    const Def defs[] = {
        { "1  LIMPEZA",      "cleanOn", { "input", "hpf", "mud", "lowdyn", "harsh" } },
        { "2  TOM",          "eqOn",    { "low", "mid", "pres", "air" } },
        { "3  COLA",         "compOn",  { "thresh", "ratio", "attack", "release", "compmix" } },
        { "4  COR E IMAGEM", "colorOn", { "sat", "width", "monobass" } },
        { "5  VOLUME",       "loudOn",  { "push", "shave", "soft", "ceiling" } } };

    for (auto& d : defs)
    {
        auto* s = sections.add (new Section());
        s->title = d.title;
        s->on.setTooltip ("Liga / desliga o modulo");
        addAndMakeVisible (s->on);
        s->att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, d.on, s->on);
        for (auto& id : d.ids) addAndMakeVisible (s->knobs.add (new Knob (p.apvts, id)));
    }

    presets.addItemList (AbissalProcessor::presetNames(), 1);
    presets.setTextWhenNothingSelected ("Escolher preset...");
    presets.onChange = [this] { if (presets.getSelectedId() > 0) proc.applyPreset (presets.getSelectedId() - 1); };
    addAndMakeVisible (presets); addAndMakeVisible (bypass); addAndMakeVisible (match); addAndMakeVisible (meters);
    calibrate.setColour (juce::TextButton::buttonColourId, col::accent);
    calibrate.setColour (juce::TextButton::textColourOffId, col::bg);
    calibrate.onClick = [this]
    {
        calibrate.setButtonText (proc.calibrateInput() ? "Calibrar entrada"
                                                       : juce::String::fromUTF8 ("Toque a música antes"));
    };
    addAndMakeVisible (calibrate);
    bypassAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "bypass", bypass);
    matchAtt  = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, "match", match);
}

static juce::Rectangle<int> cardBounds (int i) { return { 12 + i * 176, 62, 168, 486 }; }

void Panel::paint (juce::Graphics& g)
{
    g.fillAll (col::bg);
    g.setColour (col::accent);
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.drawText ("ABISSAL MASTER", 16, 10, 260, 40, juce::Justification::centredLeft);
    g.setColour (col::dim); g.setFont (juce::FontOptions (13.0f));
    g.drawText ("v1.1", 262, 14, 40, 34, juce::Justification::centredLeft);

    for (int i = 0; i < sections.size(); ++i)
    {
        auto r = cardBounds (i);
        g.setColour (col::card); g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (col::line); g.drawRoundedRectangle (r.toFloat(), 8.0f, 1.0f);
        g.setColour (col::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (sections[i]->title, r.getX() + 12, r.getY() + 8, 130, 20, juce::Justification::centredLeft);
    }
}

void Panel::resized()
{
    presets.setBounds (356, 17, 240, 28);
    calibrate.setBounds (608, 17, 130, 28);
    match.setBounds (750, 17, 160, 28);
    bypass.setBounds (920, 17, 90, 28);

    for (int i = 0; i < sections.size(); ++i)
    {
        auto r = cardBounds (i);
        auto* s = sections[i];
        s->on.setBounds (r.getRight() - 32, r.getY() + 6, 26, 24);
        r.removeFromTop (34);
        for (int k = 0; k < s->knobs.size(); ++k)
            s->knobs[k]->setBounds (r.getX() + 24, r.getY() + k * 89, 120, 87);
    }
    meters.setBounds (892, 62, 196, 486);
}

void Meters::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (col::card); g.fillRoundedRectangle (r, 8.0f);
    g.setColour (col::line); g.drawRoundedRectangle (r, 8.0f, 1.0f);

    int y = 10;
    auto value = [&] (const juce::String& label, float v, const juce::String& unit, bool warn)
    {
        g.setColour (col::dim); g.setFont (juce::FontOptions (12.0f));
        g.drawText (label, 14, y, 170, 14, juce::Justification::centredLeft);
        g.setColour (warn ? col::hot : col::text); g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
        g.drawText (v <= -99.0f ? juce::String ("--") : juce::String (v, 1) + " " + unit,
                    14, y + 15, 170, 26, juce::Justification::centredLeft);
        y += 48;
    };
    value ("LUFS entrada (3 s)",  proc.mIn,   "",   false);
    value ("LUFS saida (3 s)",    proc.mOut,  "",   false);
    value ("LUFS integrado",      proc.mInt,  "",   false);
    value ("True peak (estimado)", proc.mPeak, "dB", proc.mPeak > -0.1f);

    y += 8;
    auto bar = [&] (const juce::String& label, float v, float max)
    {
        g.setColour (col::dim); g.setFont (juce::FontOptions (12.0f));
        g.drawText (label, 14, y, 120, 14, juce::Justification::centredLeft);
        g.drawText (juce::String (v, 1), 120, y, 62, 14, juce::Justification::centredRight);
        g.setColour (col::line); g.fillRect (14, y + 17, 168, 6);
        g.setColour (v > max * 0.66f ? col::hot : col::accent);
        g.fillRect (14, y + 17, (int) (168.0f * juce::jlimit (0.0f, 1.0f, v / max)), 6);
        y += 34;
    };
    bar ("Grave domado",  proc.mLow,   8);
    bar ("Aspereza",      proc.mHarsh, 8);
    bar ("Compressor",    proc.mComp,  6);
    bar ("Clipper",       proc.mClip,  6);
    bar ("Limiter",       proc.mLim,   4);

    // avisa quando a cadeia esta recebendo pouco sinal para atuar
    const float in = proc.mIn.load();
    const float after = in + proc.apvts.getRawParameterValue ("input")->load();
    if (in > -50.0f && after < AbissalProcessor::targetLufs - 3.0f)
    {
        g.setColour (col::hot); g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawFittedText ("Entrada baixa: clique em\nCalibrar entrada", 10, y + 4, 176, 40, juce::Justification::centred, 2);
    }

    g.setColour (col::dim); g.setFont (juce::FontOptions (11.0f));
    g.drawText ("Clique aqui para zerar", 14, getHeight() - 24, 170, 16, juce::Justification::centred);
}

AbissalEditor::AbissalEditor (AbissalProcessor& p) : AudioProcessorEditor (p), panel (p)
{
    setLookAndFeel (&look);
    panel.setSize (1100, 560);
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (770, 392, 1650, 840);
    getConstrainer()->setFixedAspectRatio (1100.0 / 560.0);
    setSize (1100, 560);
    startTimerHz (24);
}

AbissalEditor::~AbissalEditor() { stopTimer(); setLookAndFeel (nullptr); }

void AbissalEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / 1100.0f));
}
