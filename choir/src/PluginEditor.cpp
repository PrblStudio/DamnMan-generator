// Sardine Choir
// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"

namespace
{
    const juce::Colour kDeep { 0xff0b2a3c }, kMid { 0xff12455c }, kPanel { 0xff0e3347 }, kFoam { 0xffeaf6f4 }, kDim { 0xff8fb8c4 },
                       kSilver { 0xffc9dde3 }, kGold { 0xffffc857 }, kCoral { 0xffff7a59 };

    juce::String zh (const char* s) { return juce::String::fromUTF8 (s); }

    /** Presets only touch what they list; output level, key and scale stay as they are. */
    struct Preset { int mode; const char* name; const char* tip; std::vector<std::pair<const char*, float>> values; };
    const std::vector<Preset>& allPresets()
    {
        auto choir = [] (float n, float pi, float ti, float ch, float vi, float co, float wi, float ro, float le)
        { return std::vector<std::pair<const char*, float>> { { "voices", n }, { "pitch", pi }, { "timing", ti }, { "character", ch }, { "vibrato", vi },
                                                              { "consonants", co }, { "width", wi }, { "room", ro }, { "lead", le } }; };
        auto shout = [] (float n, float gr, float ti, float ch, float wi, float ro, float le)
        { return std::vector<std::pair<const char*, float>> { { "voices", n }, { "grit", gr }, { "timing", ti }, { "character", ch }, { "width", wi }, { "room", ro }, { "lead", le } }; };
        auto harmony = [] (float up8, float up5, float up3, float dn3, float dn8, float lv)
        { return std::vector<std::pair<const char*, float>> { { "singers1", up8 }, { "singers2", up5 }, { "singers3", up3 }, { "singers4", dn3 }, { "singers5", dn8 },
              { "level1", lv - 4 }, { "level2", lv - 1 }, { "level3", lv }, { "level4", lv }, { "level5", lv - 1 },
              { "pan1", 0 }, { "pan2", 35 }, { "pan3", -45 }, { "pan4", 45 }, { "pan5", 0 },
              { "pitch", 30 }, { "timing", 30 }, { "character", 40 }, { "vibrato", 25 }, { "consonants", 35 }, { "width", 80 }, { "room", 18 }, { "lead", 0 } }; };
        static const std::vector<Preset> list
        {
            { 0, "疊唱小組", "4 人，貼近主唱，適合流行歌副歌", choir (4, 35, 35, 45, 20, 70, 85, 12, -4) },
            { 0, "合唱團",   "12 人，自然的合唱團",           choir (12, 45, 45, 50, 35, 45, 80, 25, -9) },
            { 0, "大合唱",   "24 人，站得比較遠，空間比較大",   choir (24, 55, 55, 65, 45, 35, 95, 50, -16) },
            { 1, "幫喊",     "4 人，緊跟主唱，適合饒舌疊字",   shout (4, 15, 20, 50, 90, 12, -3) },
            { 1, "兄弟團",   "10 人，粗一點、鬆一點",         shout (10, 30, 40, 75, 95, 30, -9) },
            { 1, "全場大喊", "28 人，不整齊的觀眾",           shout (28, 20, 90, 100, 100, 65, -24) },
            { 3, "每音 1 人", "最多跟著 5 個音，每個音 1 人", harmony (1, 1, 1, 1, 1, -5) },
            { 3, "每音 2 人", "最多跟著 5 個音，每個音 2 人", harmony (2, 2, 2, 2, 2, -6) },
            { 3, "每音 5 人", "最多跟著 5 個音，每個音 5 人", harmony (5, 5, 5, 5, 5, -6) },
            { 2, "上三度",   "主唱上面加一個三度",           harmony (0, 0, 2, 0, 0, -6) },
            { 2, "上下三度", "主唱上下各一個三度",           harmony (0, 0, 2, 2, 0, -7) },
            { 2, "厚和聲",   "三度、五度和低八度一起疊",       harmony (0, 2, 3, 3, 2, -9) },
        };
        return list;
    }
    constexpr const char* kPartNames[] = { "高八度", "上五度", "上三度", "下三度", "低八度" };
    const juce::Colour kPartColours[] = { juce::Colour (0xffffb3a0), juce::Colour (0xfff2a6d8), juce::Colour (0xff9be38f), juce::Colour (0xff7fd4e5), juce::Colour (0xff7fa5e5) };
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
    setColour (juce::ComboBox::backgroundColourId, kMid);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::textColourId, kFoam);
    setColour (juce::ComboBox::arrowColourId, kFoam);
    setColour (juce::PopupMenu::backgroundColourId, kDeep);
    setColour (juce::PopupMenu::textColourId, kFoam);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kMid);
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

    const ChoirParams p = proc.currentParams(); layoutOnly.setParams (p);
    const float room = p.room, drift = p.timing, singing = juce::jlimit (0.0f, 1.0f, glow * 2.5f);
    const bool harmony = p.mode == ChoirMode::harmony, shout = p.mode == ChoirMode::shout;
    std::vector<int> order; for (int i = 0; i < ChoirEngine::kMaxVoices; ++i) if (layoutOnly.look (i).on) order.push_back (i);
    std::sort (order.begin(), order.end(), [this] (int a, int c) { return layoutOnly.look (a).depth > layoutOnly.look (c).depth; });
    for (int i : order)
    {
        const auto v = layoutOnly.look (i);
        const float far = v.depth * (0.45f + 0.55f * room), size = 34.0f * (1.0f - 0.55f * far);
        const float wob = (float) std::sin (phase * (1.1 + 0.07 * i) + i * 2.4);
        const float x = b.getCentreX() + v.pan * (b.getWidth() / 2 - 48) + wob * 5 * drift;
        // choir: height is distance. Harmony: height is pitch, one shoal per part
        const float row = harmony ? 0.13f + 0.17f * (float) v.part + 0.07f * (v.depth - 0.5f) + (v.part > 2 ? 0.05f : 0.0f) : 0.80f - 0.62f * v.depth;
        const float y = b.getHeight() * row + (float) std::cos (phase * 0.9 + i * 1.7) * (2 + 5 * drift);
        const auto col = (v.part >= 0 ? kPartColours[v.part] : kSilver).withAlpha (1.0f - 0.6f * far);
        drawFish (g, { x, y }, size, x > b.getCentreX(), col, singing * (0.6f + 0.4f * wob) * (shout ? 1.8f : 1.0f), 0.10f * (float) std::sin (phase * (shout ? 13 : 7) + i));
    }
    const float lead = juce::jlimit (0.0f, 1.0f, (proc.value ("lead") + 40.0f) / 40.0f);
    if (lead > 0.0f)
        drawFish (g, { b.getCentreX(), b.getHeight() * (harmony ? 0.56f : 0.86f) }, 40.0f, true, kGold.withAlpha (0.25f + 0.75f * lead), singing, 0.08f * (float) std::sin (phase * 6));
}

// ------------------------------------------------------------------ AI line
void StudioLine::show (const juce::String& t, float p, bool w)
{
    if (t == text && juce::approximatelyEqual (p, progress) && w == warning) return;
    text = t; progress = p; warning = w; setTooltip (t); repaint();
}
void StudioLine::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (kDeep.withAlpha (0.6f)); g.fillRoundedRectangle (b, 6.0f);
    if (progress > 0)
    {
        juce::Path clip; clip.addRoundedRectangle (b, 6.0f); juce::Graphics::ScopedSaveState s (g); g.reduceClipRegion (clip);
        g.setColour (kCoral.withAlpha (0.55f)); g.fillRect (b.withWidth (b.getWidth() * std::min (1.0f, progress)));
    }
    g.setColour (warning ? kGold : kFoam); g.setFont (SardineLook::font (15));
    g.drawFittedText (text, getLocalBounds().reduced (12, 0), juce::Justification::centredLeft, 2, 0.85f);
}

// ------------------------------------------------------------------ editor
void SardineEditor::Content::paint (juce::Graphics& g)
{
    g.fillAll (kPanel);
    g.setColour (kFoam); g.setFont (SardineLook::font (24, true)); g.drawText (zh ("沙丁魚合唱團"), 24, 14, 170, 36, juce::Justification::centredLeft);
    if (mode != 2) return;
    for (int i = 0; i < ChoirEngine::kParts; ++i)
    {
        g.setColour (kDeep.withAlpha (0.45f)); g.fillRoundedRectangle (24.0f + 104 * (float) i, 312, 98, 312, 8);
        g.setColour (kPartColours[i]); g.setFont (SardineLook::font (16, true)); g.drawText (midi ? zh ("聲部 ") + juce::String (i + 1) : zh (kPartNames[i]), 24 + 104 * i, 318, 98, 24, juce::Justification::centred);
    }
}

SardineEditor::SardineEditor (SardineProcessor& p) : AudioProcessorEditor (p), proc (p), school (p)
{
    setLookAndFeel (&look);
    tips.setLookAndFeel (&look);
    addAndMakeVisible (content);
    content.addAndMakeVisible (school); school.setBounds (24, 60, 872, 178);

    for (int i = 0; i < (int) allPresets().size(); ++i)
    {
        auto* b = presets.add (new juce::TextButton (zh (allPresets()[(size_t) i].name)));
        b->setTooltip (zh (allPresets()[(size_t) i].tip));
        b->onClick = [this, i] { applyPreset (i); };
        content.addChildComponent (b); b->setBounds (602 + (i % 3) * 100, 16, 94, 32);
    }

    addKnob ("voices",     "人數", "有幾個人（2 到 32 人）");
    addKnob ("character",  "嗓音差異", "每個人嗓音粗細和明暗差多少。越高越像不同的人，太高會不自然");
    addKnob ("pitch",      "音準差異", "每個人的音準差多少，會隨時間慢慢飄");
    addKnob ("timing",     "進拍差異", "每個人早進或晚進多少");
    addKnob ("vibrato",    "抖音", "長音時每個人自己的抖音");
    addKnob ("consonants", "子音", "多少人把ㄙ、ㄊ、ㄎ唱清楚。太高時子音會散開變吵");
    addKnob ("grit",       "兇度", "嗓子有多用力：越高越粗、越破、越往前衝");
    addKnob ("width",      "寬度", "左右站開的範圍");
    addKnob ("room",       "空間", "站多遠，加上多少殘響");
    addKnob ("lead",       "主唱", "原本那一軌的音量，轉到底就是關掉");
    addKnob ("output",     "總音量", "外掛輸出的音量");
    for (int i = 0; i < ChoirEngine::kParts; ++i)
    {
        const juce::String n (i + 1);
        addKnob ("singers" + n, "人數", "這個聲部有幾個人，0 就是關掉");
        addKnob ("level" + n,   "音量", "這個聲部的音量");
        addKnob ("pan" + n,     "位置", "這個聲部站在左邊還是右邊");
    }

    addChoice (octaves, "octaves", { { "同音", "所有人唱同一個音" }, { "加低八度", "三分之一的人低八度唱" }, { "加高八度", "三分之一的人高八度唱" },
                                     { "高低都加", "高低八度各三分之一，像男女混聲" } });
    for (int i = 0; i < 4; ++i) octaves.buttons[i]->setBounds (626 + (i % 2) * 137, 476 + (i / 2) * 46, 131, 38);
    addChoice (scales, "scale", { { "大調", "用大調音階找和聲" }, { "小調", "用自然小調音階找和聲" } });
    for (int i = 0; i < 2; ++i) scales.buttons[i]->setBounds (786 + i * 56, 316, 52, 34);
    addChoice (sources, "source", { { "照調性", "照歌曲的調自動配和聲" }, { "MIDI", "聲部唱 MIDI 軌送來的和弦。在 Ableton 把 MIDI 軌的「MIDI To」指到這一軌，再選 Sardine Choir" } },
               [this] (int v) { content.source = v; showMode(); });
    for (int i = 0; i < 2; ++i) sources.buttons[i]->setBounds (556 + i * 68, 316, 64, 34);
    addChoice (types, "singertype", { { "男聲", "找男生來唱" }, { "混合", "大約兩男配一女" }, { "女聲", "找女生來唱。原聲很低時，齊唱會高八度" } });
    addChoice (engines, "engine", { { "AI 真人", "先收音再生成，每個人都是不同的嗓音，最像真的" }, { "即時", "掛上就有聲音，不用等，但比較像特效" } },
               [this] (int v) { content.ai = v == 0; showMode(); });
    for (int i = 0; i < 2; ++i) engines.buttons[i]->setBounds (24 + i * 84, 248, i == 0 ? 80 : 60, 44);
    content.addAndMakeVisible (record); record.setBounds (184, 248, 110, 44);
    record.setTooltip (zh ("按下後播放歌曲，停止播放就收好了。只要播要變成一群人的段落"));
    record.onClick = [this]
    {
        auto& s = proc.studio; using Rec = AiStudio::Rec;
        if (s.recState() == Rec::armed || s.recState() == Rec::recording) s.stopRecording(); else s.arm();
        showStudio();
    };
    content.addAndMakeVisible (make); make.setBounds (300, 248, 110, 44);
    make.setTooltip (zh ("把收到的聲音交給 AI，照現在的人數和設定唱一次。在你自己的電腦上算，不會上傳"));
    make.onClick = [this] { if (proc.studio.working()) proc.studio.cancel(); else proc.studio.generate (proc.currentOrder()); showStudio(); };
    content.addAndMakeVisible (line); line.setBounds (420, 248, 476, 44);
    chord.setFont (SardineLook::font (14)); content.addChildComponent (chord); chord.setBounds (696, 316, 200, 34);

    key.addItemList ({ "C", "C#/Db", "D", "D#/Eb", "E", "F", "F#/Gb", "G", "G#/Ab", "A", "A#/Bb", "B" }, 1);
    key.setTooltip (zh ("這首歌是什麼調。選錯調，和聲會不合"));
    keyLink = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "key", key);
    content.addChildComponent (key); key.setBounds (696, 316, 84, 34);

    addChoice (modes, "mode", { { "齊唱", "所有人唱同一個旋律" }, { "喊聲", "一群人一起喊，不看音高" }, { "和聲", "照歌曲的調自動配三度、五度、八度" } },
               [this] (int v) { content.mode = v; showMode(); });
    for (int i = 0; i < 3; ++i) modes.buttons[i]->setBounds (210 + i * 96, 14, 90, 36);

    setResizable (true, true);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) kW / kH);
    setResizeLimits (kW * 2 / 3, kH * 2 / 3, kW * 2, kH * 2);
    setSize (kW, kH);
    startTimerHz (15);
}

SardineEditor::~SardineEditor() { tips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }

void SardineEditor::addChoice (Choice& c, const char* id, std::initializer_list<std::pair<const char*, const char*>> items, std::function<void (int)> changed)
{
    for (const auto& [name, tip] : items)
    {
        auto* b = c.buttons.add (new juce::TextButton (zh (name)));
        b->setTooltip (zh (tip));
        content.addAndMakeVisible (b);
        b->onClick = [&c, i = c.buttons.size() - 1] { c.link->setValueAsCompleteGesture ((float) i); };
    }
    c.link = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter (id), [&c, changed] (float v)
    {
        const int now = juce::roundToInt (v);
        for (int i = 0; i < c.buttons.size(); ++i) c.buttons[i]->setToggleState (i == now, juce::dontSendNotification);
        if (changed) changed (now);
    });
    c.link->sendInitialUpdate();
}

void SardineEditor::addKnob (const juce::String& id, const char* name, const char* tip)
{
    auto* k = knobs.add (new Knob); k->id = id;
    k->slider.setLookAndFeel (&look);
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTooltip (zh (tip));
    if (id == "lead") k->slider.getProperties().set ("gold", true);
    if (id == "voices") k->slider.getProperties().set ("big", true);
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, id == "voices" ? 30 : 18);
    k->link = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->slider);
    k->slider.textFromValueFunction = [id] (double v) -> juce::String
    {
        if (id == "voices") return juce::String (juce::roundToInt (v)) + zh (" 人");
        if (id.startsWith ("singers")) return v < 0.5 ? zh ("關") : juce::String (juce::roundToInt (v)) + zh (" 人");
        if (id.startsWith ("pan")) return std::abs (v) < 0.5 ? zh ("中間") : zh (v < 0 ? "左 " : "右 ") + juce::String (juce::roundToInt (std::abs (v)));
        if (id == "lead" && v <= -39.9) return zh ("關");
        if (id == "lead" || id == "output" || id.startsWith ("level")) return (v > 0.04 ? "+" : "") + juce::String (v, 1) + " dB";
        return juce::String (juce::roundToInt (v)) + "%";
    };
    k->slider.updateText();
    k->name.setText (zh (name), juce::dontSendNotification);
    k->name.setJustificationType (juce::Justification::centred);
    k->name.setInterceptsMouseClicks (false, false);
    content.addChildComponent (k->name); content.addChildComponent (k->slider);
}

void SardineEditor::place (const juce::String& id, juce::Rectangle<int> area, float nameSize, const char* newName, const char* newTip)
{
    for (auto* k : knobs)
        if (k->id == id)
        {
            if (newName != nullptr) k->name.setText (zh (newName), juce::dontSendNotification);
            if (newTip != nullptr) k->slider.setTooltip (zh (newTip));
            k->name.setFont (SardineLook::font (nameSize, nameSize > 16));
            k->name.setBounds (area.removeFromTop ((int) nameSize + 6)); k->slider.setBounds (area);
            k->name.setVisible (true); k->slider.setVisible (true);
        }
}

void SardineEditor::timerCallback()
{
    if (content.ai) showStudio();
    if (! chord.isVisible()) return;
    juce::StringArray notes;
    for (int n = 0; n < 128; ++n) if ((proc.noteBits[n >> 6].load() >> (n & 63)) & 1) notes.add (juce::MidiMessage::getMidiNoteName (n, true, true, 3));   // Ableton calls note 60 C3
    chord.setText (notes.isEmpty() ? zh ("等待 MIDI 和弦") : notes.joinIntoString (" "), juce::dontSendNotification);
}

void SardineEditor::showStudio()
{
    auto& s = proc.studio; using Rec = AiStudio::Rec;
    const auto rec = s.recState(); const bool listening = rec == Rec::armed || rec == Rec::recording, busy = s.working();
    const int mode = content.mode;
    record.setButtonText (zh (rec == Rec::armed ? "取消" : rec == Rec::recording ? "停止收音" : rec == Rec::ready ? "重新收音" : "收音"));
    record.setToggleState (listening, juce::dontSendNotification); record.setEnabled (! busy);
    make.setButtonText (zh (busy ? "取消" : "生成")); make.setEnabled (busy || rec == Rec::ready);
    record.setAlpha (record.isEnabled() ? 1.0f : 0.4f); make.setAlpha (make.isEnabled() ? 1.0f : 0.4f);

    juce::String t; bool warning = false; const auto sec = juce::String (juce::roundToInt (s.recSeconds())) + zh (" 秒");
    if (busy)
    {
        t = s.stage == zh ("唱歌") ? zh ("AI 正在唱") : s.stage;
        if (s.secondsLeft >= 0) t << zh ("，大約還要 ") << (s.secondsLeft < 90 ? juce::String (juce::roundToInt (s.secondsLeft / 5) * 5 + 5) + zh (" 秒") : juce::String (juce::roundToInt (s.secondsLeft / 60)) + zh (" 分鐘"));
        t << zh ("。可以先做別的事");
    }
    else if (rec == Rec::armed)                       t = zh ("現在播放歌曲。停止播放就收好了");
    else if (rec == Rec::recording)                   t = zh ("收音中 ") + sec;
    else if (! s.installed())                         { t = zh ("AI 還沒安裝。請執行 Install-AI.bat，或先用「即時」"); warning = true; }
    else if (s.error.isNotEmpty())                    { t = s.error; warning = true; }
    else if (rec == Rec::empty)                       t = zh (proc.hostTellsPosition ? "按「收音」，再播放要變成一群人的段落" : "錄音軟體沒有提供歌曲位置，AI 沒辦法對準");
    else if (! s.hasTake (mode))                      t = zh ("收到 ") + sec + zh ("。選好人數，再按「生成」");
    else if (! s.takeOrder (mode).covers (proc.currentOrder())) { t = zh ("設定改過了，按「生成」才會套用"); warning = true; }
    else                                              t = zh ("完成，播放就能聽到。寬度、空間和音量可以隨時調");
    line.show (t, busy ? s.progress : 0.0f, warning);
}

void SardineEditor::showMode()
{
    // the values come from the callbacks: the parameter tree may not have caught up yet at this point
    const int mode = content.mode;
    const bool ai = content.ai, midi = mode == 2 && content.source == 1 && ! ai;
    record.setVisible (ai); make.setVisible (ai); line.setVisible (true);
    if (ai) showStudio(); else line.show (zh ("即時模式：掛上就有聲音，用移調做出來的，沒有 AI 自然"), 0, false);
    line.setBounds (ai ? 420 : 184, 248, ai ? 476 : 712, 44);
    for (int i = 0; i < types.buttons.size(); ++i) { types.buttons[i]->setVisible (ai); types.buttons[i]->setBounds (mode == 2 ? 556 + i * 46 : 214 + i * 100, mode == 2 ? 316 : 500, mode == 2 ? 44 : 94, mode == 2 ? 34 : 40); }
    content.midi = midi;
    for (auto* k : knobs) { k->name.setVisible (false); k->slider.setVisible (false); }
    for (int i = 0; i < presets.size(); ++i) presets[i]->setVisible (allPresets()[(size_t) i].mode == (midi ? 3 : mode));
    for (auto* b : octaves.buttons) b->setVisible (mode == 0 && ! ai);
    for (auto* b : scales.buttons) b->setVisible (mode == 2 && ! midi);
    for (auto* b : sources.buttons) b->setVisible (mode == 2 && ! ai);
    key.setVisible (mode == 2 && ! midi); chord.setVisible (midi); timerCallback();

    if (mode == 2)
    {
        for (int i = 0; i < ChoirEngine::kParts; ++i)
        {
            const juce::String n (i + 1); const int x = 28 + 104 * i;
            place ("singers" + n, { x, 344, 90, 92 }, 13); place ("level" + n, { x, 437, 90, 92 }, 13); place ("pan" + n, { x, 530, 90, 92 }, 13);
        }
        if (ai)
        {
            const std::pair<const char*, const char*> few[] = { { "pitch", "音準差異" }, { "timing", "進拍差異" }, { "width", "寬度" }, { "room", "空間" }, { "lead", "主唱" }, { "output", "總音量" } };
            for (int i = 0; i < 6; ++i) place (few[i].first, { 556 + (i % 3) * 114, 364 + (i / 3) * 130, 110, 118 }, 14, few[i].second);
            content.repaint();
            return;
        }
        const std::pair<const char*, const char*> shared[] = { { "character", "嗓音差異" }, { "pitch", "音準差異" }, { "timing", "進拍差異" }, { "vibrato", "抖音" },
                                                               { "width", "寬度" }, { "room", "空間" }, { "lead", "主唱" }, { "output", "總音量" } };
        for (int i = 0; i < 8; ++i) place (shared[i].first, { 556 + (i % 4) * 86, 364 + (i / 4) * 130, 82, 118 }, 14, shared[i].second);
        content.repaint();
        return;
    }

    const int kw = 98, y0 = 320, y1 = 470, h = 136;
    place ("voices", { 24, y0, 170, 260 }, 20);
    const bool shout = mode == 1;
    auto at = [&] (int col, int row) { return juce::Rectangle<int> (210 + col * kw, row == 0 ? y0 : y1, kw, h); };
    place ("lead", { 700, y0, kw, h }, 14, shout ? "原聲" : "主唱"); place ("output", { 700 + kw, y0, kw, h });
    if (ai)
    {
        place ("timing", at (0, 0), 14, shout ? "鬆散度" : "進拍差異", shout ? "轉小是整齊的口號，轉大是各喊各的觀眾。改了要重新生成" : "每個人早進或晚進多少。改了要重新生成");
        if (! shout) place ("pitch", at (1, 0), 14, "音準差異", "每個人的音準差多少。改了要重新生成");
        place ("width", at (shout ? 1 : 2, 0)); place ("room", at (shout ? 2 : 3, 0), 14, shout ? "房間大小" : "空間");
        content.repaint();
        return;
    }
    place ("character", at (0, 0), 14, shout ? "粗細差異" : "嗓音差異", shout ? "有人聲音粗、有人聲音細，差多少" : "每個人嗓音粗細和明暗差多少。越高越像不同的人，太高會不自然");
    place ("timing", at (2, 0), 14, shout ? "鬆散度" : "進拍差異", shout ? "轉小是整齊的口號，轉大是各喊各的觀眾" : "每個人早進或晚進多少");
    if (shout) place ("grit", at (1, 0));
    else { place ("pitch", at (1, 0)); place ("vibrato", at (3, 0)); place ("consonants", at (0, 1)); }
    place ("width", at (shout ? 0 : 1, 1)); place ("room", at (shout ? 1 : 2, 1), 14, shout ? "房間大小" : "空間");
    content.repaint();
}

void SardineEditor::applyPreset (int index)
{
    for (const auto& [id, v] : allPresets()[(size_t) index].values)
        if (auto* prm = proc.apvts.getParameter (id)) { prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 (v)); prm->endChangeGesture(); }
}

void SardineEditor::paint (juce::Graphics& g) { g.fillAll (kPanel); }
void SardineEditor::resized()
{
    content.setBounds (0, 0, kW, kH);
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / kW, (float) getHeight() / kH));
}
