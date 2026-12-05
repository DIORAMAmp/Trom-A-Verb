// Renders the plugin editor to PNGs (artwork/overlay check, no host needed).
//   snapshot <out-prefix>  ->  <prefix>_default.png (default settings),
//                              <prefix>_flipped.png (every switch and option changed, knobs at 0 / 10 / mid),
//                              <prefix>_di.png / _preamp.png (the other Outputs)
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>
static void save (juce::Component& c, const juce::String& path)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    juce::File out { path }; out.deleteFile();
    juce::FileOutputStream os (out); juce::PNGImageFormat().writeImageToStream (img, os);
    std::printf ("%s  %d x %d\n", path.toRawUTF8(), img.getWidth(), img.getHeight());
}
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String prefix = argc > 1 ? juce::String (argv[1]) : juce::String ("editor");
    TromAVerbProcessor proc;
    proc.prepareToPlay (96000.0, 256);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    save (*ed, prefix + "_default.png");
    auto set = [&] (const char* id, float norm) { if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (norm); };
    for (auto* id : { "bypass", "channel", "orangeMode", "redMode", "tremOrange", "tremRed", "calOn", "gateOn", "power", "rectifier", "tubes", "load", "jack" })
        if (auto* p = proc.apvts.getParameter (id)) p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
    set ("oversampling", 0.5f);                                    // 2x (default 1x)
    set ("orGain", 0.0f); set ("orTreble", 1.0f); set ("rdGain", 0.25f); set ("rdMaster", 0.75f); set ("tremSpeed", 0.0f); set ("tremDepth", 1.0f);
    set ("inLevel", 0.0f); set ("outLevel", 1.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);   // timers repaint the overlays
    save (*ed, prefix + "_flipped.png");
    set ("output", 0.5f); set ("diLevel", 0.5f);                   // DI Out, DI Level 5.00
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    save (*ed, prefix + "_di.png");
    set ("output", 1.0f);                                          // Preamp Out
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    save (*ed, prefix + "_preamp.png");
    set ("output", 0.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    // hover values on every knob (normally one at a time)
    std::function<void (juce::Component&)> hov = [&] (juce::Component& c)
    { for (auto* ch : c.getChildren()) { if (auto* v = dynamic_cast<ValueControl*> (ch)) v->setHover (true); hov (*ch); } };
    hov (*ed);
    save (*ed, prefix + "_hover.png");
    // size: a host resize snaps to 75 / 100 / 125 %, is saved, and a new editor opens at that size
    ed->setBounds (0, 0, 1400, 700);
    std::printf ("host asks 1400 x 700 -> %d x %d\n", ed->getWidth(), ed->getHeight());
    { std::unique_ptr<juce::AudioProcessorEditor> ed2 (proc.createEditor()); std::printf ("new editor opens at %d x %d\n", ed2->getWidth(), ed2->getHeight()); }
    ed->setBounds (0, 0, 2300, 1100);
    std::printf ("host asks 2300 x 1100 -> %d x %d\n", ed->getWidth(), ed->getHeight());
    save (*ed, prefix + "_125.png");
    ed->setBounds (0, 0, 1800, 900);

    // ---- mouse behaviour (synthesised events)
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    auto ev = [&] (juce::Component& c, juce::Point<float> pos, juce::ModifierKeys m, int clicks = 1, bool dragged = false)
    { return juce::MouseEvent (src, pos, m, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, juce::Time::getCurrentTime(), pos, juce::Time::getCurrentTime(), clicks, dragged); };
    ValueControl* gain = nullptr; TromPanel* panel = nullptr;
    std::function<void (juce::Component&)> find = [&] (juce::Component& c)
    { for (auto* ch : c.getChildren()) { if (auto* v = dynamic_cast<ValueControl*> (ch)) if (v->param.getParameterID() == "orGain") gain = v;
                                         if (auto* p = dynamic_cast<TromPanel*> (ch)) panel = p; find (*ch); } };
    find (*ed);
    auto val = [&] (const char* id) { return proc.apvts.getParameter (id)->getCurrentValueAsText(); };
    const auto none = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
    const auto alt = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
    const auto fine = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
    gain->mouseDown (ev (*gain, { 40, 40 }, alt)); gain->mouseUp (ev (*gain, { 40, 40 }, alt));
    std::printf ("Orange Gain at 0, Alt+click -> %s (default 5.00)\n", val ("orGain").toRawUTF8());
    gain->mouseDown (ev (*gain, { 40, 40 }, fine)); gain->mouseDrag (ev (*gain, { 40, 33 }, fine, 1, true)); gain->mouseUp (ev (*gain, { 40, 33 }, fine));
    std::printf ("Ctrl/Cmd-drag up 7 px -> %s (5.07 expected)\n", val ("orGain").toRawUTF8());
    gain->mouseDown (ev (*gain, { 40, 40 }, none)); gain->mouseDrag (ev (*gain, { 40, 15 }, none, 1, true)); gain->mouseUp (ev (*gain, { 40, 15 }, none));
    std::printf ("plain drag up 25 px -> %s (6.07 expected: 250 px = full range)\n", val ("orGain").toRawUTF8());
    gain->mouseDoubleClick (ev (*gain, { 40, 40 }, none, 2));
    juce::TextEditor* te = nullptr;
    for (auto* ch : panel->getChildren()) if (auto* t = dynamic_cast<juce::TextEditor*> (ch)) te = t;
    std::printf ("double-click -> value entry %s, showing '%s'\n", te ? "open" : "MISSING", te ? te->getText().toRawUTF8() : "");
    if (te) { te->setText ("7.25"); te->onReturnKey(); }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    std::printf ("typed 7.25 + Enter -> %s\n", val ("orGain").toRawUTF8());
    auto typeThen = [&] (const char* how)
    {
        gain->mouseDoubleClick (ev (*gain, { 40, 40 }, none, 2));
        juce::TextEditor* t = nullptr;
        for (auto* ch : panel->getChildren()) if (auto* x = dynamic_cast<juce::TextEditor*> (ch)) t = x;
        if (t == nullptr) { std::printf ("  value entry MISSING\n"); return; }
        t->setText ("9.5");
        if (juce::String (how) == "click") gain->clickWhileEditing (ev (*panel, { 300, 300 }, none));
        else if (juce::String (how) == "focus") t->onFocusLost();
        else t->onEscapeKey();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        std::printf ("typed 9.5, then %s -> %s (7.25 expected: cancelled)\n", how, val ("orGain").toRawUTF8());
    };
    typeThen ("Esc"); typeThen ("click"); typeThen ("focus");
    for (auto* id : { "inLevel", "outLevel" })
    {
        auto* rp = proc.apvts.getParameter (id);
        std::printf ("%s: knob position at -0.01 / 0 / +0.01 dB = %.5f / %.5f / %.5f; min %s, noon %s, max %s\n", id,
                     rp->convertTo0to1 (-0.01f), rp->convertTo0to1 (0.0f), rp->convertTo0to1 (0.01f),
                     rp->getText (0.0f, 16).toRawUTF8(), rp->getText (0.5f, 16).toRawUTF8(), rp->getText (1.0f, 16).toRawUTF8());
    }
    const auto ch0 = val ("channel");
    panel->mouseDown (ev (*panel, { 647, 204 }, none)); panel->mouseUp (ev (*panel, { 647, 204 }, none));
    std::printf ("click Channel switch: %s -> %s\n", ch0.toRawUTF8(), val ("channel").toRawUTF8());
    panel->mouseDown (ev (*panel, { 560, 632 }, none));
    std::printf ("click 'Diodes': rectifier -> %s\n", val ("rectifier").toRawUTF8());
    panel->mouseDown (ev (*panel, { 1610, 470 }, none));
    std::printf ("click '1x' -> oversampling %s\n", val ("oversampling").toRawUTF8());
    // ---- Output: the hand-written lines, Speaker Load / jacks only with Speaker, DI Level slider
    panel->mouseDown (ev (*panel, { 1300, 620 }, none));
    std::printf ("Speaker: click '4x12' -> Speaker Load %s\n", val ("load").toRawUTF8());
    panel->mouseDown (ev (*panel, { 1298, 700 }, none));
    std::printf ("Speaker: click '4' -> Speaker Jack %s\n", val ("jack").toRawUTF8());
    panel->mouseDown (ev (*panel, { 1060, 520 }, none));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    std::printf ("click 'preamp only' -> Output %s\n", val ("output").toRawUTF8());
    panel->mouseDown (ev (*panel, { 1400, 620 }, none));
    std::printf ("Preamp Out: click where '2x12' is on the Speaker artwork -> Speaker Load %s (unchanged: hidden)\n", val ("load").toRawUTF8());
    panel->mouseDown (ev (*panel, { 1060, 560 }, none));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    std::printf ("click 'DI out' -> Output %s\n", val ("output").toRawUTF8());
    DiSlider* sl = nullptr;
    std::function<void (juce::Component&)> findS = [&] (juce::Component& c)
    { for (auto* ch : c.getChildren()) { if (auto* x = dynamic_cast<DiSlider*> (ch)) sl = x; findS (*ch); } };
    findS (*ed);
    if (sl != nullptr)
    {
        std::printf ("DI slider visible: %s\n", sl->isVisible() ? "yes" : "NO");
        auto at = [&] (int ax) { return juce::Point<float> ((float) (ax - sl->getX()), 20.0f); };
        sl->mouseDown (ev (*sl, at (DiSlider::kX1), none)); sl->mouseUp (ev (*sl, at (DiSlider::kX1), none));
        std::printf ("click the right end of the line -> DI Level %s\n", val ("diLevel").toRawUTF8());
        sl->mouseDown (ev (*sl, at (DiSlider::kX0 + (DiSlider::kX1 - DiSlider::kX0) / 4), none));
        sl->mouseDrag (ev (*sl, at (DiSlider::kX0), none, 1, true)); sl->mouseUp (ev (*sl, at (DiSlider::kX0), none));
        std::printf ("click at a quarter, drag to the left end -> DI Level %s\n", val ("diLevel").toRawUTF8());
        sl->mouseDown (ev (*sl, at (DiSlider::kX0), alt)); sl->mouseUp (ev (*sl, at (DiSlider::kX0), alt));
        std::printf ("Alt+click -> DI Level %s (default 5.00)\n", val ("diLevel").toRawUTF8());
    }
    else std::printf ("DI slider MISSING\n");
    panel->mouseDown (ev (*panel, { 1060, 595 }, none));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    std::printf ("click 'speaker' -> Output %s; DI slider visible: %s\n", val ("output").toRawUTF8(), sl != nullptr && sl->isVisible() ? "YES" : "no");
    panel->mouseDown (ev (*panel, { 1780, 885 }, none));
    panel->mouseDrag (ev (*panel, { 1340, 670 }, none, 1, true));
    std::printf ("drag the triangle to x 1340 -> editor %d x %d\n", ed->getWidth(), ed->getHeight());
    panel->mouseUp (ev (*panel, { 1340, 670 }, none));
    ed->setBounds (0, 0, 1800, 900);

    // ---- display scaling: the host / Windows scale the editor by 1.5 (Windows "150 %")
    auto* te2 = dynamic_cast<TromAVerbEditor*> (ed.get());
    te2->setScaleIndex (1, false);
    { auto old = ed->getBounds(); ed->setScaleFactor (1.5f); ed->setBounds (old); }   // what the VST3 wrapper does
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    auto px = [&] { const float s = te2->systemScale(); return juce::String (juce::roundToInt (ed->getWidth() * s)) + " x " + juce::String (juce::roundToInt (ed->getHeight() * s)); };
    std::printf ("display scale 1.5, size 100 %%: editor %d x %d units = %s screen pixels\n", ed->getWidth(), ed->getHeight(), px().toRawUTF8());
    panel->mouseDown (ev (*panel, { 1780, 885 }, none));
    panel->mouseDrag (ev (*panel, { 1340, 670 }, none, 1, true));
    panel->mouseUp (ev (*panel, { 1340, 670 }, none));
    std::printf ("  drag the triangle to 75 %%: %s screen pixels\n", px().toRawUTF8());
    panel->mouseDown (ev (*panel, { 1780, 885 }, none));
    panel->mouseDrag (ev (*panel, { 2990, 1490 }, none, 1, true));
    panel->mouseUp (ev (*panel, { 2990, 1490 }, none));
    std::printf ("  drag the triangle to 125 %%: %s screen pixels\n", px().toRawUTF8());
    ed->setBounds (0, 0, 1300, 650);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    std::printf ("  host asks 1300 x 650 units (1950 px) -> %s screen pixels\n", px().toRawUTF8());
    ed->setScaleFactor (1.0f);
    te2->setScaleIndex (1, false);
    std::printf ("bypass=%s channel=%s power=%s os=%s\n", proc.apvts.getParameter ("bypass")->getCurrentValueAsText().toRawUTF8(),
                 proc.apvts.getParameter ("channel")->getCurrentValueAsText().toRawUTF8(), proc.apvts.getParameter ("power")->getCurrentValueAsText().toRawUTF8(),
                 proc.apvts.getParameter ("oversampling")->getCurrentValueAsText().toRawUTF8());
    return 0;
}
