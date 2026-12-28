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

/** One line about the AI singers, with a bar while they work. */
class StudioLine : public juce::Component, public juce::SettableTooltipClient
{
public:
    void show (const juce::String& text, float progress, bool warning);
    void paint (juce::Graphics&) override;
private:
    juce::String text; float progress = 0; bool warning = false;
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

class SardineEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SardineEditor (SardineProcessor&);
    ~SardineEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int kW = 920, kH = 640;
    struct Knob { juce::String id; juce::Slider slider; juce::Label name; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> link; };
    struct Content : juce::Component { void paint (juce::Graphics&) override; int mode = 0, source = 0; bool midi = false, ai = true; };
    /** A row of buttons, one per value of a choice parameter. */
    struct Choice { juce::OwnedArray<juce::TextButton> buttons; std::unique_ptr<juce::ParameterAttachment> link; };

    void addKnob (const juce::String& id, const char* name, const char* tip);
    void place (const juce::String& id, juce::Rectangle<int> area, float nameSize = 14, const char* newName = nullptr, const char* newTip = nullptr);
    void addChoice (Choice&, const char* id, std::initializer_list<std::pair<const char*, const char*>> namesAndTips, std::function<void (int)> changed = {});
    void showMode();
    void showStudio();
    void timerCallback() override;
    void applyPreset (int index);

    SardineProcessor& proc;
    SardineLook look;
    Content content;            // laid out at a fixed size and scaled as a whole
    SchoolView school;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<juce::TextButton> presets;
    Choice modes, octaves, scales, sources, engines, types;
    juce::TextButton record, make; StudioLine line;
    juce::Label chord;          // which MIDI notes arrive
    juce::ComboBox key; std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyLink;
    juce::TooltipWindow tips { this, 500 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SardineEditor)
};
