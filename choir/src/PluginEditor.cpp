// Sardine Choir
// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"

namespace
{
    const juce::Colour kDeep { 0xff0b2a3c }, kMid { 0xff12455c }, kPanel { 0xff0e3347 }, kFoam { 0xffeaf6f4 }, kDim { 0xff8fb8c4 },
                       kSilver { 0xffc9dde3 }, kGold { 0xffffc857 }, kCoral { 0xffff7a59 };

    juce::String zh (const char* s) { return juce::String::fromUTF8 (s); }

    struct Preset { const char* name; const char* tip; float voices, pitch, timing, character, vibrato, consonants, width, room, lead; };
    const Preset kPresets[] =
    {
        { "疊唱小組", "4 人，貼近主唱，適合流行歌副歌",   4, 35, 35, 45, 20, 70, 85, 12,  -4 },
        { "合唱團",   "12 人，自然的合唱團",             12, 45, 45, 50, 35, 45, 80, 25,  -9 },
        { "大合唱",   "24 人，站得比較遠，空間比較大",     24, 55, 55, 65, 45, 35, 95, 50, -16 },
        { "全場大喊", "32 人，不整齊的觀眾齊唱",         32, 95, 95, 90, 15, 60, 100, 60, -30 },
    };
}

// ------------------------------------------------------------------ look
juce::Font SardineLook::font (float size, bool bold)
{
   #if JUCE_WINDOWS
    const char* face = "Microsoft JhengHei UI";
   #elif JUCE_MAC
    const char* face = "PingFang TC";
   #else
    const char* face = "WenQuanYi Zen Hei";
   #endif
    return juce::Font (juce::FontOptions (face, size, bold ? juce::Font::bold : juce::Font::plain));
}

SardineLook::SardineLook()
{
    setColour (juce::Slider::textBoxTextColourId, kFoam);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, kDim);
    setColour (juce::TextEditor::backgroundColourId, kDeep);
    setColour (juce::TextEditor::textColourId, kFoam);
    setColour (juce::TextEditor::highlightColourId, kCoral.withAlpha (0.5f));
    setColour (juce::TextButton::textColourOffId, kFoam);
    setColour (juce::TextButton::textColourOnId, kDeep);
    setColour (juce::TooltipWindow::backgroundColourId, kFoam);
    setColour (juce::TooltipWindow::textColourId, kDeep);
    setDefaultSansSerifTypeface (font (14).getTypefacePtr());
}
juce::Font SardineLook::getTextButtonFont (juce::TextButton&, int) { return font (15.0f); }
juce::Font SardineLook::getLabelFont (juce::Label& l) { return l.getFont(); }
juce::Label* SardineLook::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (font (s.getProperties().contains ("big") ? 24.0f : 14.0f, s.getProperties().contains ("big")));
    return l;
}

void SardineLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto b = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float r = std::min (b.getWidth(), b.getHeight()) / 2, a = a0 + pos * (a1 - a0), t = r * 0.13f;
    const auto c = b.getCentre();
    juce::Path back, arc;
    back.addCentredArc (c.x, c.y, r - t, r - t, 0, a0, a1, true);
    arc.addCentredArc (c.x, c.y, r - t, r - t, 0, a0, a, true);
    const juce::PathStrokeType st (t, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (kDeep); g.strokePath (back, st);
    g.setColour (s.getProperties().contains ("gold") ? kGold : kCoral); g.strokePath (arc, st);
    const float k = r - t * 2.4f;
    g.setGradientFill (juce::ColourGradient (kSilver, c.x, c.y - k, juce::Colour (0xff6f97a5), c.x, c.y + k, false));
    g.fillEllipse (c.x - k, c.y - k, 2 * k, 2 * k);
    juce::Path tick; tick.addRoundedRectangle (-t * 0.35f, -k * 0.88f, t * 0.7f, k * 0.45f, t * 0.35f);
    g.setColour (kDeep); g.fillPath (tick, juce::AffineTransform::rotation (a).translated (c));
}

void SardineLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (b.getToggleState() ? kGold : (down ? kDeep : over ? kMid.brighter (0.15f) : kMid));
    g.fillRoundedRectangle (r, 6.0f);
}

// ------------------------------------------------------------------ fish
SchoolView::SchoolView (SardineProcessor& p) : proc (p)
{
    layoutOnly.prepare (8000.0);      // only asked where each singer stands
    startTimerHz (30);
}

void SchoolView::timerCallback()
{
    phase += 1.0 / 30.0;
    glow = std::max (glow * 0.88f, std::min (1.0f, proc.level.exchange (0.0f)));
    if (isShowing()) repaint();
}

static void drawFish (juce::Graphics& g, juce::Point<float> at, float size, bool faceLeft, juce::Colour body, float mouth, float wag)
{
    juce::Path p;
    p.startNewSubPath (-1.0f, 0.0f);
    p.quadraticTo (-0.35f, -0.42f, 0.55f, -0.07f);
    p.lineTo (1.0f, -0.32f + wag); p.lineTo (0.88f, wag * 0.6f); p.lineTo (1.0f, 0.32f + wag); p.lineTo (0.55f, 0.07f);
    p.quadraticTo (-0.35f, 0.42f, -1.0f, 0.0f); p.closeSubPath();
    const auto t = juce::AffineTransform::scale (faceLeft ? size : -size, size).translated (at);
    g.setColour (body); g.fillPath (p, t);
    juce::Path dots;
    for (int i = 0; i < 4; ++i) dots.addEllipse (-0.32f + 0.2f * (float) i, -0.13f, 0.08f, 0.08f);
    g.setColour (kDeep.withAlpha (0.45f * body.getFloatAlpha())); g.fillPath (dots, t);
    juce::Path eye; eye.addEllipse (-0.74f, -0.12f, 0.12f, 0.12f);
    g.setColour (kDeep.withAlpha (body.getFloatAlpha())); g.fillPath (eye, t);
    if (mouth > 0.02f) { juce::Path m; m.addEllipse (-1.02f, -0.02f - 0.13f * mouth, 0.2f, 0.06f + 0.24f * mouth); g.fillPath (m, t); }
}

void SchoolView::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    juce::Path clip; clip.addRoundedRectangle (b, 10.0f); g.reduceClipRegion (clip);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d6f86), 0, 0, juce::Colour (0xff0a2736), 0, b.getHeight(), false));
    g.fillRect (b);

    ChoirParams p; p.octaves = (int) proc.value ("octaves"); layoutOnly.setParams (p);
    const int n = (int) proc.value ("voices");
    const float width = proc.value ("width") / 100, room = proc.value ("room") / 100, drift = proc.value ("timing") / 100, singing = juce::jlimit (0.0f, 1.0f, glow * 2.5f);
    std::vector<int> order ((size_t) n); std::iota (order.begin(), order.end(), 0);
    std::sort (order.begin(), order.end(), [this] (int a, int c) { return layoutOnly.look (a).depth > layoutOnly.look (c).depth; });
    for (int i : order)
    {
        const auto v = layoutOnly.look (i);
        const float far = v.depth * (0.45f + 0.55f * room), size = 34.0f * (1.0f - 0.55f * far);
        const float wob = (float) std::sin (phase * (1.1 + 0.07 * i) + i * 2.4);
        const float x = b.getCentreX() + v.pan * width * (b.getWidth() / 2 - 48) + wob * 5 * drift;
        const float y = b.getHeight() * (0.80f - 0.62f * v.depth) + (float) std::cos (phase * 0.9 + i * 1.7) * (2 + 5 * drift);
        const auto col = (v.semis < 0 ? juce::Colour (0xff7fb2e5) : v.semis > 0 ? juce::Colour (0xffffb3a0) : kSilver).withAlpha (1.0f - 0.6f * far);
        drawFish (g, { x, y }, size, x > b.getCentreX(), col, singing * (0.6f + 0.4f * wob), 0.10f * (float) std::sin (phase * 7 + i));
    }
    const float lead = juce::jlimit (0.0f, 1.0f, (proc.value ("lead") + 40.0f) / 40.0f);
    if (lead > 0.0f)
        drawFish (g, { b.getCentreX(), b.getHeight() * 0.86f }, 40.0f, true, kGold.withAlpha (0.25f + 0.75f * lead), singing, 0.08f * (float) std::sin (phase * 6));
}

// ------------------------------------------------------------------ editor
void SardineEditor::Content::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setColour (kFoam); g.setFont (SardineLook::font (26, true)); g.drawText (zh ("沙丁魚合唱團"), 24, 14, 190, 36, juce::Justification::centredLeft);
    g.setColour (kDim); g.setFont (SardineLook::font (14)); g.drawText ("Sardine Choir", 208, 20, 120, 28, juce::Justification::centredLeft);
}

SardineEditor::SardineEditor (SardineProcessor& p) : AudioProcessorEditor (p), proc (p), school (p)
{
    setLookAndFeel (&look);
    tips.setLookAndFeel (&look);
    addAndMakeVisible (content);
    content.addAndMakeVisible (school); school.setBounds (24, 62, 872, 236);

    for (int i = 0; i < (int) std::size (kPresets); ++i)
    {
        auto* b = presets.add (new juce::TextButton (zh (kPresets[i].name)));
        b->setTooltip (zh (kPresets[i].tip));
        b->onClick = [this, i] { applyPreset (i); };
        content.addAndMakeVisible (b); b->setBounds (496 + i * 101, 16, 95, 32);
    }

    addKnob ("voices", "人數", "有幾個人一起唱（2 到 32 人）", { 24, 318, 170, 220 }, 20);
    const int x0 = 210, kw = 98;
    addKnob ("character",  "嗓音差異", "每個人嗓音粗細和明暗差多少。越高越像不同的人，太高會不自然", { x0, 318, kw, 122 }, 14);
    addKnob ("pitch",      "音準差異", "每個人的音準差多少，會隨時間慢慢飄", { x0 + kw, 318, kw, 122 }, 14);
    addKnob ("timing",     "進拍差異", "每個人早進或晚進多少", { x0 + kw * 2, 318, kw, 122 }, 14);
    addKnob ("vibrato",    "抖音", "長音時每個人自己的抖音", { x0 + kw * 3, 318, kw, 122 }, 14);
    addKnob ("consonants", "子音", "多少人把ㄙ、ㄊ、ㄎ唱清楚。太高時子音會散開變吵", { x0, 446, kw, 122 }, 14);
    addKnob ("width",      "寬度", "左右站開的範圍", { x0 + kw, 446, kw, 122 }, 14);
    addKnob ("room",       "空間", "站多遠，加上多少殘響", { x0 + kw * 2, 446, kw, 122 }, 14);
    addKnob ("lead",       "主唱", "原本那一軌的音量，轉到底就是關掉", { 700, 318, 98, 122 }, 14);
    addKnob ("output",     "總音量", "外掛輸出的音量", { 798, 318, 98, 122 }, 14);
    for (auto* k : knobs) if (k->name.getText() == zh ("主唱")) k->slider.getProperties().set ("gold", true);

    const char* names[] = { "同音", "加低八度", "加高八度", "高低都加" };
    const char* octTips[] = { "所有人唱同一個音", "三分之一的人低八度唱", "三分之一的人高八度唱", "高低八度各三分之一，像男女混聲" };
    octaveLink = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter ("octaves"), [this] (float v)
        { for (int i = 0; i < octaves.size(); ++i) octaves[i]->setToggleState (i == juce::roundToInt (v), juce::dontSendNotification); });
    for (int i = 0; i < 4; ++i)
    {
        auto* b = octaves.add (new juce::TextButton (zh (names[i])));
        b->setTooltip (zh (octTips[i]));
        b->onClick = [this, i] { octaveLink->setValueAsCompleteGesture ((float) i); };
        content.addAndMakeVisible (b); b->setBounds (626 + (i % 2) * 137, 462 + (i / 2) * 44, 131, 36);
    }
    octaveLink->sendInitialUpdate();

    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / kH);
    setResizeLimits (kW * 2 / 3, kH * 2 / 3, kW * 2, kH * 2);
    setSize (kW, kH);
}

SardineEditor::~SardineEditor() { tips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }

void SardineEditor::addKnob (const char* id, const char* name, const char* tip, juce::Rectangle<int> area, float nameSize)
{
    auto* k = knobs.add (new Knob);
    if (nameSize > 16) k->slider.getProperties().set ("big", true);
    k->slider.setLookAndFeel (&look);
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, area.getWidth(), nameSize > 16 ? 30 : 20);
    k->slider.setTooltip (zh (tip));
    k->link = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->slider);
    const juce::String key (id);
    k->slider.textFromValueFunction = [key] (double v) -> juce::String
    {
        if (key == "voices") return juce::String (juce::roundToInt (v)) + zh (" 人");
        if (key == "lead" && v <= -39.9) return zh ("關");
        if (key == "lead" || key == "output") return (v > 0.04 ? "+" : "") + juce::String (v, 1) + " dB";
        return juce::String (juce::roundToInt (v)) + "%";
    };
    k->slider.updateText();
    k->name.setText (zh (name), juce::dontSendNotification);
    k->name.setFont (SardineLook::font (nameSize, nameSize > 16));
    k->name.setJustificationType (juce::Justification::centred);
    k->name.setInterceptsMouseClicks (false, false);
    content.addAndMakeVisible (k->name); content.addAndMakeVisible (k->slider);
    k->name.setBounds (area.removeFromTop ((int) nameSize + 8));
    k->slider.setBounds (area);
}

void SardineEditor::applyPreset (int index)
{
    const auto& s = kPresets[index];
    const std::pair<const char*, float> values[] = { { "voices", s.voices }, { "pitch", s.pitch }, { "timing", s.timing }, { "character", s.character },
        { "vibrato", s.vibrato }, { "consonants", s.consonants }, { "width", s.width }, { "room", s.room }, { "lead", s.lead } };
    for (const auto& [id, v] : values)
        if (auto* prm = proc.apvts.getParameter (id)) { prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); prm->endChangeGesture(); }
}

void SardineEditor::paint (juce::Graphics& g) { g.fillAll (kPanel); }
void SardineEditor::resized()
{
    content.setBounds (0, 0, kW, kH);
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / kW, (float) getHeight() / kH));
}
