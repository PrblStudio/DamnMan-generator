// Sardine Choir
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PluginProcessor.h"

/** The school of fish: one fish per singer, placed where that singer stands (left-right, near-far). */
class SchoolView : public juce::Component, private juce::Timer
{
public:
    explicit SchoolView (SardineProcessor&);
    void paint (juce::Graphics&) override;
private:
    void timerCallback() override;
    SardineProcessor& proc; ChoirEngine layoutOnly; double phase = 0; float glow = 0;
};

class SardineLook : public juce::LookAndFeel_V4
{
public:
    SardineLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    static juce::Font font (float size, bool bold = false);
};

class SardineEditor : public juce::AudioProcessorEditor
{
public:
    explicit SardineEditor (SardineProcessor&);
    ~SardineEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int kW = 920, kH = 580;
    struct Knob { juce::Slider slider; juce::Label name; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> link; };
    struct Content : juce::Component { void paint (juce::Graphics&) override; };

    void addKnob (const char* id, const char* name, const char* tip, juce::Rectangle<int> area, float nameSize);
    void applyPreset (int index);

    SardineProcessor& proc;
    SardineLook look;
    Content content;            // laid out at a fixed size and scaled as a whole
    SchoolView school;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<juce::TextButton> presets, octaves;
    std::unique_ptr<juce::ParameterAttachment> octaveLink;
    juce::TooltipWindow tips { this, 500 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SardineEditor)
};
