#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

struct AbissalLook : juce::LookAndFeel_V4
{
    AbissalLook();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
};

struct Knob : juce::Component
{
    Knob (juce::AudioProcessorValueTreeState&, const juce::String& id);
    void resized() override;
    juce::Slider slider;
    juce::Label name;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

struct Meters : juce::Component
{
    explicit Meters (AbissalProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { proc.resetMeters = true; }
    AbissalProcessor& proc;
};

// tudo e desenhado em 1100x560 e escalado junto com a janela
struct Panel : juce::Component
{
    explicit Panel (AbissalProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

    struct Section
    {
        juce::String title;
        juce::ToggleButton on;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
        juce::OwnedArray<Knob> knobs;
    };

    AbissalProcessor& proc;
    juce::OwnedArray<Section> sections;
    juce::ComboBox presets;
    juce::TextButton calibrate { "Calibrar entrada" };
    juce::ToggleButton bypass { "Bypass" }, match { "Volume igualado" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt, matchAtt;
    Meters meters;
};

class AbissalEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AbissalEditor (AbissalProcessor&);
    ~AbissalEditor() override;
    void resized() override;
private:
    void timerCallback() override { panel.meters.repaint(); }
    AbissalLook look;
    Panel panel;
};
