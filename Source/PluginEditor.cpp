#include "PluginEditor.h"
#include "TromArt.h"           // generated: artwork, knob strips, font (juce_add_binary_data)

using namespace trom_gui;

//==============================================================================
const Art& Art::get()
{
    static const Art a = []
    {
        Art r;
        auto img = [] (const void* d, int n) { return juce::ImageCache::getFromMemory (d, n); };
        // all switches down / nothing selected, and all up / everything selected (both with the
        // Preamp Out output area); the output area for Speaker (unmarked / marked) and DI Out
        r.down    = img (TromArt::Nothing_selected_all_switches_down_png, TromArt::Nothing_selected_all_switches_down_pngSize);
        r.up      = img (TromArt::Preamp_Out_png, TromArt::Preamp_Out_pngSize);
        r.downPre = img (TromArt::Preamp_Out_nothing_selected_greyed_png, TromArt::Preamp_Out_nothing_selected_greyed_pngSize);
        r.spkNone = img (TromArt::Speaker_Out_Nothing_selected_png, TromArt::Speaker_Out_Nothing_selected_pngSize);
        r.spkAll  = img (TromArt::Speaker_Out_Everything_selected_png, TromArt::Speaker_Out_Everything_selected_pngSize);
        r.diOut   = img (TromArt::DI_Out_png, TromArt::DI_Out_pngSize);
        r.handle  = img (TromArt::DI_Out_Slider_overlay_png, TromArt::DI_Out_Slider_overlay_pngSize);
        r.stripBig   = img (TromArt::black_dot_big_knob_strip_png, TromArt::black_dot_big_knob_strip_pngSize);
        r.stripSmall = img (TromArt::black_dot_small_knob_strip_png, TromArt::black_dot_small_knob_strip_pngSize);
        r.face = juce::Typeface::createSystemTypefaceFor (TromArt::TeXGyreHerosCn_Bold_otf, TromArt::TeXGyreHerosCn_Bold_otfSize);
        r.faceRegular = juce::Typeface::createSystemTypefaceFor (TromArt::TeXGyreHeros_Regular_otf, TromArt::TeXGyreHeros_Regular_otfSize);
        return r;
    }();
    return a;
}

juce::Font Art::font (float h) const
{
    if (face != nullptr) return juce::Font (juce::FontOptions (face).withHeight (h));
    return juce::Font (juce::FontOptions (h, juce::Font::bold));
}

namespace
{
    const juce::Colour kText (0xffeeeeee), kLearn (0xffff9a1f);
    void drawPart (juce::Graphics& g, const juce::Image& src, juce::Rectangle<int> r)
    {
        r = r.getIntersection (src.getBounds());
        g.drawImage (src, r.getX(), r.getY(), r.getWidth(), r.getHeight(), r.getX(), r.getY(), r.getWidth(), r.getHeight());
    }
    // text in a box of the artwork (preset / MIDI / calibration)
    void boxText (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, bool arrow, bool centred = false)
    {
        g.setFont (Art::get().font (17.0f));
        g.setColour (kText);
        auto inner = r.reduced (10, 0);
        if (arrow)
        {
            auto a = inner.removeFromRight (14).toFloat().withSizeKeepingCentre (10.0f, 6.0f);
            juce::Path p; p.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
            g.fillPath (p);
            inner.removeFromRight (6);
        }
        g.drawFittedText (t, inner, centred ? juce::Justification::centred : juce::Justification::centredLeft, 1, 0.8f);   // left, like "Default" / "Omni"
    }
}

//==============================================================================
PresetBar::PresetBar (PresetManager& pm) : presets (pm)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    refresh();
    startTimerHz (10);
}

void PresetBar::paint (juce::Graphics& g) { boxText (g, getLocalBounds(), shown, true); }
void PresetBar::mouseDown (const juce::MouseEvent&) { showMenu(); }

void PresetBar::refresh()
{
    auto text = presets.currentName() + (presets.isModified() ? " *" : "");
    if (text != shown) { shown = text; repaint(); }
}

void PresetBar::showMenu()
{
    const auto cur = presets.currentName();
    const bool isUser = cur != PresetManager::kDefaultName && PresetManager::exists (cur);
    const auto list = PresetManager::listPresets();
    juce::PopupMenu m;
    m.addItem (1, "Save preset...");
    m.addItem (2, "Save as default");
    m.addItem (3, "Rename...", isUser);
    m.addItem (4, "Delete current preset", isUser);
    m.addSeparator();
    m.addItem (10, PresetManager::kDefaultName, true, cur == PresetManager::kDefaultName);
    for (int i = 0; i < list.size(); ++i) m.addItem (100 + i, list[i], true, list[i] == cur);
    juce::Component::SafePointer<PresetBar> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, list] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& self = *safe;
        if (r == 1) self.doSaveAs();
        else if (r == 2) { if (! self.presets.saveAsDefault()) self.error ("Couldn't write the Default preset."); }
        else if (r == 3) self.doRename();
        else if (r == 4) self.doDelete();
        else if (r == 10) self.presets.loadDefault();
        else if (r >= 100 && r - 100 < list.size())
        { if (! self.presets.loadPreset (list[r - 100])) self.error ("Couldn't read preset \"" + list[r - 100] + "\"."); }
        self.refresh();
    });
}

void PresetBar::askName (const juce::String& t, const juce::String& initial, std::function<void (juce::String)> onOk)
{
    auto* w = new juce::AlertWindow (t, "Preset name:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", initial);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<PresetBar> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, onOk] (int r)
    {
        if (safe != nullptr && r == 1) onOk (w->getTextEditorContents ("name"));
    }), true);
}

void PresetBar::confirm (const juce::String& t, const juce::String& msg, const juce::String& yes, std::function<void()> onYes)
{
    juce::Component::SafePointer<PresetBar> safe (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle (t).withMessage (msg).withButton (yes).withButton ("Cancel")
                                      .withAssociatedComponent (this),
                                  [safe, onYes] (int r) { if (safe != nullptr && r == 1) onYes(); });
}

void PresetBar::error (const juce::String& msg)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Presets").withMessage (msg).withButton ("OK").withAssociatedComponent (this),
                                  nullptr);
}

void PresetBar::doSaveAs()
{
    const auto cur = presets.currentName();
    askName ("Save preset", cur == PresetManager::kDefaultName ? juce::String() : cur, [this] (juce::String raw)
    {
        const auto name = PresetManager::cleanName (raw);
        if (name.isEmpty()) { error ("Please enter a name (\"Default\" is reserved)."); return; }
        auto save = [this, name] { if (! presets.savePreset (name)) error ("Couldn't save preset \"" + name + "\"."); refresh(); };
        if (PresetManager::exists (name)) confirm ("Save preset", "A preset named \"" + name + "\" already exists. Replace it?", "Replace", save);
        else save();
    });
}

void PresetBar::doRename()
{
    const auto cur = presets.currentName();
    askName ("Rename preset", cur, [this, cur] (juce::String raw)
    {
        const auto name = PresetManager::cleanName (raw);
        if (name.isEmpty()) { error ("Please enter a name (\"Default\" is reserved)."); return; }
        if (name == cur) return;
        if (PresetManager::exists (name) && ! name.equalsIgnoreCase (cur)) { error ("A preset named \"" + name + "\" already exists."); return; }
        if (! presets.renamePreset (cur, name)) error ("Couldn't rename the preset.");
        refresh();
    });
}

void PresetBar::doDelete()
{
    const auto cur = presets.currentName();
    confirm ("Delete preset", "Delete the preset \"" + cur + "\"? This can't be undone.", "Delete", [this, cur]
    {
        if (! presets.deletePreset (cur)) error ("Couldn't delete the preset.");
        refresh();
    });
}

//==============================================================================
void MidiBox::paint (juce::Graphics& g)
{
    shown = midi.channel();
    boxText (g, getLocalBounds(), shown == 0 ? juce::String ("Omni") : "Ch " + juce::String (shown), true);
}

void MidiBox::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu m;
    m.addSectionHeader ("MIDI channel");
    m.addItem (1, "Omni", true, midi.channel() == 0);
    for (int c = 1; c <= 16; ++c) m.addItem (1 + c, "Channel " + juce::String (c), true, midi.channel() == c);
    m.addSeparator();
    m.addItem (100, "Clear all MIDI mappings", midi.numMapped() > 0);
    m.addSeparator();
    m.addItem (101, "Right-click a control for MIDI Learn", false);
    juce::Component::SafePointer<MidiBox> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r >= 1 && r <= 17) safe->midi.setChannel (r - 1);
        else if (r == 100) safe->midi.forgetAll();
        safe->repaint();
    });
}

//==============================================================================
ValueControl::ValueControl (TromAVerbEditor& ed, juce::RangedAudioParameter& p, const juce::Image* s, bool always)
    : param (p), editor (ed), strip (s), alwaysShow (always)
{
    midiIndex = ed.midi.indexOf (p.getParameterID());
}

bool ValueControl::hitTest (int x, int y)
{
    if (strip == nullptr) return true;
    const float r = getWidth() * 0.5f;                      // round knob
    return juce::Point<float> ((float) x, (float) y).getDistanceFrom ({ r, r }) <= r;
}

juce::String ValueControl::valueText() const
{
    auto t = param.getCurrentValueAsText();
    if (alwaysShow || t == "-inf") return t;
    const auto unit = param.getLabel();
    return unit.isNotEmpty() ? t + " " + unit : t;
}

void ValueControl::paint (juce::Graphics& g)
{
    const float v = param.getValue();
    shownValue = v;
    shownMidi = midiIndex >= 0 ? editor.midi.codeFor (midiIndex) : -1;
    shownLearning = midiIndex >= 0 && editor.midi.isLearning (midiIndex);
    auto b = getLocalBounds().toFloat();

    if (strip != nullptr)
    {
        const int sz = strip->getWidth(), frames = strip->getHeight() / sz;
        const int f = juce::jlimit (0, frames - 1, juce::roundToInt (v * (float) (frames - 1)));
        g.drawImage (*strip, 0, 0, sz, sz, 0, f * sz, sz, sz);
        if (shownLearning)
        {
            g.setColour (kLearn);
            g.drawEllipse (b.reduced (1.5f), 3.0f);
        }
        if ((hover || dragging) && entry == nullptr)
        {
            const float h = sz >= 80 ? 17.0f : 14.0f;
            const auto font = Art::get().font (h);
            auto txt = valueText();
            juce::String sub = shownLearning ? juce::String ("learning...") : MidiControl::describe (shownMidi);
            const float w = juce::jmax (juce::GlyphArrangement::getStringWidth (font, txt), 20.0f) + 12.0f;
            auto pill = juce::Rectangle<float> (w, h + 8.0f).withCentre (b.getCentre());
            g.setColour (juce::Colours::black.withAlpha (0.78f));
            g.fillRoundedRectangle (pill, 5.0f);
            g.setColour (kText);
            g.setFont (font);
            g.drawText (txt, pill, juce::Justification::centred, false);
            if (sub.isNotEmpty())
            {
                auto sr = juce::Rectangle<float> (b.getWidth(), 12.0f).withCentre ({ b.getCentreX(), pill.getBottom() + 9.0f });
                g.setFont (Art::get().font (10.0f));
                g.setColour (shownLearning ? kLearn : kText);
                g.drawText (sub, sr, juce::Justification::centred, false);
            }
        }
    }
    else if (entry == nullptr)
    {
        if (shownLearning) { g.setColour (kLearn); g.drawRect (b, 2.0f); }
        boxText (g, getLocalBounds(), valueText(), false, centred);
    }
}

void ValueControl::refresh()
{
    const int code = midiIndex >= 0 ? editor.midi.codeFor (midiIndex) : -1;
    const bool learn = midiIndex >= 0 && editor.midi.isLearning (midiIndex);
    if (param.getValue() != shownValue || code != shownMidi || learn != shownLearning) repaint();
}

void ValueControl::setNorm (float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    if (v != param.getValue()) param.setValueNotifyingHost (v);
    repaint();
}

void ValueControl::mouseDown (const juce::MouseEvent& e)
{
    if (entry != nullptr) closeEntry (false);
    if (e.mods.isPopupMenu())
    {
        if (midiIndex >= 0) editor.showMidiMenu (midiIndex, param.getName (64));
        return;
    }
    if (e.mods.isAltDown())                                 // Alt+click: default value
    {
        param.beginChangeGesture(); setNorm (param.getDefaultValue()); param.endChangeGesture();
        return;
    }
    dragging = true;
    accNorm = param.getValue();
    lastX = e.getScreenX(); lastY = e.getScreenY();
    param.beginChangeGesture();
    repaint();
}

void ValueControl::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    // screen pixels (independent of the 75/100/125 % size); up / right = more
    const int d = (lastY - e.getScreenY()) + (e.getScreenX() - lastX);
    lastX = e.getScreenX(); lastY = e.getScreenY();
    if (d == 0) return;
    const auto& range = param.getNormalisableRange();
    if (e.mods.isCommandDown())                             // Ctrl (Windows/Linux) / Cmd (Mac): 0.01 per pixel
    {
        const float real = juce::jlimit (range.start, range.end, range.convertFrom0to1 (accNorm) + 0.01f * (float) d);
        accNorm = range.convertTo0to1 (real);
    }
    else
        accNorm = juce::jlimit (0.0f, 1.0f, accNorm + (float) d / 250.0f);
    setNorm (accNorm);
}

void ValueControl::mouseUp (const juce::MouseEvent&)
{
    if (dragging) { dragging = false; param.endChangeGesture(); repaint(); }
}

void ValueControl::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float d = (w.deltaY != 0.0f ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    if (d == 0.0f) return;
    const auto& range = param.getNormalisableRange();
    float nv;
    if (e.mods.isCommandDown())
        nv = range.convertTo0to1 (juce::jlimit (range.start, range.end, range.convertFrom0to1 (param.getValue()) + (d > 0 ? 0.01f : -0.01f)));
    else
        nv = param.getValue() + d * 0.08f;
    param.beginChangeGesture(); setNorm (nv); param.endChangeGesture();
}

void ValueControl::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isAltDown()) return;
    openEntry();
}

void ValueControl::openEntry()
{
    auto* parent = getParentComponent();
    if (parent == nullptr) return;
    entry = std::make_unique<juce::TextEditor>();
    entry->setFont (Art::get().font (strip != nullptr && strip->getWidth() < 80 ? 15.0f : 17.0f));
    entry->setJustification (juce::Justification::centred);
    entry->setColour (juce::TextEditor::backgroundColourId, juce::Colours::black.withAlpha (0.9f));
    entry->setColour (juce::TextEditor::textColourId, kText);
    entry->setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff777777));
    entry->setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xffbbbbbb));
    entry->setText (param.getCurrentValueAsText(), false);
    entry->selectAll();
    const int w = juce::jmax (getWidth(), 86), h = 28;
    entry->setBounds (juce::Rectangle<int> (w, h).withCentre (getBounds().getCentre()));
    entry->onReturnKey = [this] { closeEntry (true); };
    entry->onEscapeKey = [this] { closeEntry (false); };
    entry->onFocusLost = [this] { closeEntry (false); };     // clicked outside the plugin window: cancel
    watched = getTopLevelComponent();                        // clicks anywhere in the editor
    if (watched != nullptr) watched->addMouseListener (&outsideClick, true);
    parent->addAndMakeVisible (*entry);
    entry->grabKeyboardFocus();
    repaint();
}

void ValueControl::clickWhileEditing (const juce::MouseEvent& e)
{
    if (entry == nullptr) return;
    auto* c = e.eventComponent;
    if (c == entry.get() || entry->isParentOf (c)) return;   // a click inside the box: keep typing
    closeEntry (false);
}

void ValueControl::closeEntry (bool apply)
{
    if (entry == nullptr) return;
    auto e = std::move (entry);                             // entry == nullptr from here (re-entrancy safe)
    if (watched != nullptr) { watched->removeMouseListener (&outsideClick); watched = nullptr; }
    if (apply)
    {
        const auto t = e->getText().trim();
        if (t.isNotEmpty())
        {
            param.beginChangeGesture();
            setNorm (param.getValueForText (t));
            param.endChangeGesture();
        }
    }
    e->onFocusLost = nullptr;
    juce::MessageManager::callAsync ([p = e.release()] { delete p; });   // not inside its own callback
    repaint();
}

//==============================================================================
DiSlider::DiSlider (TromAVerbEditor& ed, juce::RangedAudioParameter& p) : editor (ed), param (p)
{
    midiIndex = ed.midi.indexOf (p.getParameterID());
    setBounds (area());
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

float DiSlider::normAt (float x) const
{
    const float ax = x + (float) getX();                     // artwork x
    return juce::jlimit (0.0f, 1.0f, (ax - (float) kX0) / (float) (kX1 - kX0));
}

void DiSlider::setNorm (float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    if (v != param.getValue()) param.setValueNotifyingHost (v);
    repaint();
}

void DiSlider::paint (juce::Graphics& g)
{
    shownValue = param.getValue();
    shownMidi = midiIndex >= 0 ? editor.midi.codeFor (midiIndex) : -1;
    shownLearning = midiIndex >= 0 && editor.midi.isLearning (midiIndex);
    const auto& h = Art::get().handle;
    const float cx = (float) (kX0 - getX()) + shownValue * (float) (kX1 - kX0);
    const float cy = (float) (kY - getY());
    g.drawImageAt (h, juce::roundToInt (cx - h.getWidth() * 0.5f), juce::roundToInt (cy - h.getHeight() * 0.5f));
    if (shownLearning)
    {
        g.setColour (kLearn);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f, 2.0f);
    }
}

void DiSlider::refresh()
{
    const int code = midiIndex >= 0 ? editor.midi.codeFor (midiIndex) : -1;
    const bool learn = midiIndex >= 0 && editor.midi.isLearning (midiIndex);
    if (param.getValue() != shownValue || code != shownMidi || learn != shownLearning) repaint();
}

void DiSlider::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (midiIndex >= 0) editor.showMidiMenu (midiIndex, param.getName (64)); return; }
    param.beginChangeGesture();
    if (e.mods.isAltDown()) { setNorm (param.getDefaultValue()); param.endChangeGesture(); return; }
    dragging = true; fine = e.mods.isCommandDown();
    lastX = e.getScreenX(); accNorm = param.getValue();
    if (! fine) setNorm (normAt (e.position.x));             // click = jump to that point of the line
}

void DiSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    if (e.mods.isCommandDown())                              // fine: 0.01 per screen pixel
    {
        const auto& range = param.getNormalisableRange();
        const int d = e.getScreenX() - lastX; lastX = e.getScreenX();
        accNorm = range.convertTo0to1 (juce::jlimit (range.start, range.end, range.convertFrom0to1 (accNorm) + 0.01f * (float) d));
        setNorm (accNorm);
    }
    else { lastX = e.getScreenX(); accNorm = normAt (e.position.x); setNorm (accNorm); }
}

void DiSlider::mouseUp (const juce::MouseEvent&)
{
    if (dragging) { dragging = false; param.endChangeGesture(); }
}

void DiSlider::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float d = (w.deltaY != 0.0f ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    if (d == 0.0f) return;
    const auto& range = param.getNormalisableRange();
    const float nv = e.mods.isCommandDown()
        ? range.convertTo0to1 (juce::jlimit (range.start, range.end, range.convertFrom0to1 (param.getValue()) + (d > 0 ? 0.01f : -0.01f)))
        : param.getValue() + d * 0.08f;
    param.beginChangeGesture(); setNorm (nv); param.endChangeGesture();
}

//==============================================================================
TromPanel::TromPanel (TromAVerbEditor& ed, juce::AudioProcessorValueTreeState& s, PresetManager& pm, MidiControl& mc)
    : editor (ed), state (s), midi (mc), presetBox (pm), midiBox (mc)
{
    setSize (kW, kH);
    setOpaque (true);

    // ---- knobs (top row = Orange, bottom row = Red), columns as printed on the panel
    const char* orange[] = { "orMaster", "orReverb", "orPresence", "orBass", "orMid", "orTreble", "orGain" };
    const char* red[]    = { "rdMaster", "rdReverb", "rdPresence", "rdBass", "rdMid", "rdTreble", "rdGain" };
    const int colX[] = { 724, 860, 996, 1131, 1267, 1402, 1538 };
    for (int i = 0; i < 7; ++i) { addKnob (orange[i], colX[i], 101, true); addKnob (red[i], colX[i], 229, true); }
    addKnob ("tremSpeed", 363, 174, false);  addKnob ("tremDepth", 470, 174, false);
    addKnob ("sag", 760, 777, false);        addKnob ("inLevel", 867, 777, false);  addKnob ("outLevel", 974, 777, false);
    addKnob ("gateThresh", 1580, 777, false); addKnob ("gateHold", 1687, 777, false);

    // ---- calibration level box
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter ("calDbu")))
    {
        auto c = std::make_unique<ValueControl> (editor, *p, nullptr, true);
        c->setBounds (88, 824, 118, 34);
        c->setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        addAndMakeVisible (*c);
        controls.push_back (std::move (c));
    }
    presetBox.setBounds (141, 454, 388, 34);  addAndMakeVisible (presetBox);
    midiBox.setBounds (544, 454, 119, 34);    addAndMakeVisible (midiBox);

    // ---- switches: "up" artwork where the switch is up
    addSwitch ("bypass",     0, true,  { 82, 163, 32, 87 });
    addSwitch ("tremOrange", 1, false, { 287, 111, 27, 70 });
    addSwitch ("tremRed",    1, false, { 287, 239, 27, 70 });
    addSwitch ("channel",    0, false, { 631, 163, 33, 84 });   // up = Orange
    addSwitch ("orangeMode", 0, false, { 1686, 111, 27, 70 });  // up = Clean
    addSwitch ("redMode",    0, false, { 1686, 239, 27, 70 });  // up = Blues
    addSwitch ("calOn",      1, false, { 42, 782, 27, 60 });
    addSwitch ("gateOn",     1, false, { 1405, 782, 27, 61 });
    led = { 153, 178, 56, 56 };                                  // lit when the plugin is on (not bypassed)

    // ---- hand-written options: the selected one shows its mark (circle / box / underline / star)
    const auto& A = Art::get();
    addOption ("power", 0,       { 71, 645, 89, 22 },    { 66, 615, 100, 58 });       // Bold
    addOption ("power", 1,       { 172, 599, 139, 61 },  { 172, 599, 139, 61 });      // Spongy
    addOption ("rectifier", 0,   { 388, 613, 92, 51 },   { 388, 610, 100, 56 });      // Tube
    addOption ("rectifier", 1,   { 501, 630, 118, 24 },  { 496, 606, 126, 50 });      // Diodes
    addOption ("tubes", 0,       { 678, 584, 51, 48 },   { 674, 556, 92, 78 }, nullptr, 3);   // 6L6  (not with Preamp Out)
    addOption ("tubes", 1,       { 771, 605, 121, 23 },  { 771, 578, 121, 52 }, nullptr, 3);  // EL34
    addOption ("oversampling", 0, { 1573, 444, 67, 59 }, { 1573, 444, 67, 59 });      // 1x
    addOption ("oversampling", 1, { 1640, 444, 52, 59 }, { 1640, 444, 52, 59 });      // 2x
    addOption ("oversampling", 2, { 1692, 444, 52, 59 }, { 1692, 444, 52, 59 });      // 4x
    // OUTPUT: the arrow comes with that output's artwork (drawn in paint)
    addOption ("output", 2,      {}, { 962, 500, 268, 38 });                          // preamp only
    addOption ("output", 1,      {}, { 962, 540, 170, 38 });                          // DI out
    addOption ("output", 0,      {}, { 962, 578, 212, 38 });                          // speaker
    // Speaker only: Speaker Load and the 4 / 8 / 16 ohm jacks (marks from the Speaker artwork)
    addOption ("load", 0,        { 1250, 590, 100, 60 }, { 1250, 590, 100, 60 }, &A.spkAll, 1);    // 4x12
    addOption ("load", 1,        { 1350, 585, 100, 72 }, { 1350, 585, 100, 72 }, &A.spkAll, 1);    // 2x12
    addOption ("jack", 0,        { 1285, 707, 28, 18 },  { 1280, 688, 38, 40 }, &A.spkAll, 1);     // 4
    addOption ("jack", 1,        { 1322, 707, 28, 18 },  { 1318, 688, 38, 40 }, &A.spkAll, 1);     // 8
    addOption ("jack", 2,        { 1364, 707, 30, 18 },  { 1358, 688, 42, 40 }, &A.spkAll, 1);     // 16
    outputParam = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter ("output"));

    // ---- DI Out: DI Level slider on the hand-drawn line, value in the box at its end
    if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter ("diLevel")))
    {
        diSlider = std::make_unique<DiSlider> (editor, *p);
        addChildComponent (*diSlider);
        auto c = std::make_unique<ValueControl> (editor, *p, nullptr, true);
        c->centred = true;
        c->setBounds (1412, 544, 65, 28);
        c->setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        addChildComponent (*c);
        diBox = c.get();
        controls.push_back (std::move (c));
    }

    startTimerHz (30);
}

void TromPanel::addKnob (const char* id, int x, int y, bool big)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter (id));
    if (p == nullptr) return;                                // not in this plugin (Preamp)
    const auto& img = big ? Art::get().stripBig : Art::get().stripSmall;
    auto c = std::make_unique<ValueControl> (editor, *p, &img, false);
    c->setBounds (x, y, img.getWidth(), img.getWidth());
    addAndMakeVisible (*c);
    if (juce::String (id) == "orPresence" || juce::String (id) == "sag") powerAmpKnobs.push_back (c.get());
    controls.push_back (std::move (c));
}

void TromPanel::addSwitch (const char* id, int upIndex, bool invert, juce::Rectangle<int> art, int pad)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter (id));
    if (p == nullptr) return;
    spots.push_back ({ p, upIndex, invert, art, art.expanded (pad), midi.indexOf (id), true, nullptr, 7 });
}

void TromPanel::addOption (const char* id, int index, juce::Rectangle<int> art, juce::Rectangle<int> hit,
                           const juce::Image* img, int outMask)
{
    auto* p = dynamic_cast<juce::RangedAudioParameter*> (state.getParameter (id));
    if (p == nullptr) return;
    spots.push_back ({ p, index, false, art, hit, midi.indexOf (id), false, img, outMask });
}

int TromPanel::outputIndex() const
{
    return outputParam != nullptr ? indexOf (*outputParam) : 2;
}

int TromPanel::indexOf (const juce::RangedAudioParameter& p)
{
    const int n = juce::jmax (2, p.getNumSteps());
    return juce::roundToInt (p.getValue() * (float) (n - 1));
}

bool TromPanel::isUp (const Spot& s) const
{
    if (s.invert) return indexOf (*s.param) == 0;            // bypass off = switch up
    return indexOf (*s.param) == s.index;
}

const TromPanel::Spot* TromPanel::spotAt (juce::Point<int> pt) const
{
    const int out = outputIndex();
    for (auto& s : spots) if (((s.outMask >> out) & 1) != 0 && s.hit.contains (pt)) return &s;
    return nullptr;
}

void TromPanel::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    const auto& art = Art::get();
    // output area: Preamp Out is the base artwork's (its own base: Orange Presence, Sag and Tubes
    // greyed out); Speaker and DI Out have their own
    const int out = outputIndex();
    g.drawImageAt (out == 2 ? art.downPre : art.down, 0, 0);
    const juce::Rectangle<int> outArea { kOutX, kOutY, kOutW, kOutH };
    if (out == 0) drawPart (g, art.spkNone, outArea);
    else if (out == 1) drawPart (g, art.diOut, outArea);
    for (auto& s : spots)
        if (((s.outMask >> out) & 1) != 0 && isUp (s))
        {
            drawPart (g, s.img != nullptr ? *s.img : art.up, s.art);
            if (s.invert) drawPart (g, art.up, led);         // power LED follows the bypass switch
        }
    for (auto& s : spots)
        if (((s.outMask >> out) & 1) != 0 && s.midiIndex >= 0 && midi.isLearning (s.midiIndex))
        {
            g.setColour (kLearn);
            g.drawRoundedRectangle (s.hit.toFloat().reduced (1.0f), 6.0f, 2.0f);
        }
    // version number, bottom left (TROM_VERSION in CMakeLists.txt)
    if (art.faceRegular != nullptr)
    {
        g.setFont (juce::Font (juce::FontOptions (art.faceRegular).withHeight (kVersionH)));
        g.setColour (juce::Colour (229, 230, 231));
        g.drawSingleLineText ("v" TROM_VERSION_STRING, kVersionX, kVersionBaseline);
    }
}

void TromPanel::timerCallback()
{
    juce::String st;
    for (auto& s : spots) st << (isUp (s) ? '1' : '0') << (s.midiIndex >= 0 && midi.isLearning (s.midiIndex) ? 'L' : '-');
    if (st != lastState) { lastState = st; repaint(); }
    const int out = outputIndex();
    if (out != shownOutput)
    {
        shownOutput = out;
        if (diSlider != nullptr) diSlider->setVisible (out == 1);
        if (diBox != nullptr) diBox->setVisible (out == 1);
        for (auto* k : powerAmpKnobs) k->setVisible (out != 2);
        repaint();
    }
    for (auto& c : controls) c->refresh();
    if (diSlider != nullptr && diSlider->isVisible()) diSlider->refresh();
}

void TromPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto pt = e.getPosition();
    if (triangle.contains (pt)) setMouseCursor (juce::MouseCursor::BottomRightCornerResizeCursor);
    else if (spotAt (pt) != nullptr) setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else setMouseCursor (juce::MouseCursor::NormalCursor);
}

void TromPanel::mouseDown (const juce::MouseEvent& e)
{
    const auto pt = e.getPosition();
    if (triangle.contains (pt) && ! e.mods.isPopupMenu()) { resizing = true; return; }
    const auto* s = spotAt (pt);
    if (s == nullptr) return;
    if (e.mods.isPopupMenu())
    {
        if (s->midiIndex >= 0) editor.showMidiMenu (s->midiIndex, s->param->getName (64));
        return;
    }
    auto& p = *s->param;
    const int target = s->toggle ? 1 - indexOf (p)          // a switch: flip it
                                 : s->index;                // an option: select it
    if (target == indexOf (p)) return;
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 ((float) target));
    p.endChangeGesture();
    repaint();
}

void TromPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (! resizing) return;
    // the editor's width follows the mouse; it snaps to 75 / 100 / 125 %. e.x is in artwork
    // units (1800 = the current width), so the wanted width in screen pixels is x * current scale.
    const float w = e.position.x * TromAVerbEditor::kScales[editor.scaleIndex()];
    const int i = TromAVerbEditor::nearestScale (w);
    if (i != editor.scaleIndex()) editor.setScaleIndex (i, true);
}

void TromPanel::mouseUp (const juce::MouseEvent&) { resizing = false; }

//==============================================================================
constexpr float TromAVerbEditor::kScales[3];

int TromAVerbEditor::nearestScale (float width)
{
    int best = 1; float bd = 1e9f;
    for (int i = 0; i < 3; ++i)
    {
        const float d = std::abs (width - (float) kW * kScales[i]);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

TromAVerbEditor::TromAVerbEditor (juce::AudioProcessor& p, juce::AudioProcessorValueTreeState& s, PresetManager& pm, MidiControl& mc)
    : AudioProcessorEditor (p), midi (mc), panel (*this, s, pm, mc)
{
    addAndMakeVisible (panel);
    if (auto xml = juce::XmlDocument::parse (sizeFile()))
        scaleIdx = juce::jlimit (0, 2, xml->getIntAttribute ("size", 1));
    snap.ed = this;
    setConstrainer (&snap);
    setResizable (true, false);                 // host resizing snaps too; no JUCE corner (the artwork has one)
    applyLayout();
    startTimer (300);                           // follows a move to a screen with other display scaling
}

float TromAVerbEditor::systemScale() const
{
   #if JUCE_MAC
    return 1.0f;
   #else
    // total scale from this editor's units to screen pixels: the host's content scale (applied to
    // the editor as a transform) and the window's display scaling (Windows per-monitor DPI)
    const float s = juce::Component::getApproximateScaleFactorForComponent (this);
    return s > 0.2f && s < 8.0f ? s : 1.0f;
   #endif
}

void TromAVerbEditor::setScaleFactor (float f)
{
    // The VST3 wrapper calls this when the display scale changes (Windows 150 %, a move to another
    // monitor), then sets the editor back to its previous size in editor units. That size isn't a
    // user resize: keep the chosen 75 / 100 / 125 % and re-fit afterwards.
    hostScaling = true;
    AudioProcessorEditor::setScaleFactor (f);
    applyLayout();
    juce::Component::SafePointer<TromAVerbEditor> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->hostScaling = false; safe->applyLayout(); } });
}

void TromAVerbEditor::applyLayout()
{
    setScaleIndex (scaleIdx, false);
}

void TromAVerbEditor::setScaleIndex (int i, bool save)
{
    i = juce::jlimit (0, 2, i);
    const float sc = kScales[i];
    if (save && i != scaleIdx)
    {
        juce::XmlElement xml ("TromAVerbEditor");
        xml.setAttribute ("size", i);
        sizeFile().getParentDirectory().createDirectory();
        xml.writeTo (sizeFile());
    }
    scaleIdx = i;
    appliedSys = systemScale();
    const float u = sc / appliedSys;            // editor units per artwork pixel
    panel.setTransform (juce::AffineTransform::scale (u));
    panel.setTopLeftPosition (0, 0);
    setSize ((int) std::ceil (kW * u - 0.01f), (int) std::ceil (kH * u - 0.01f));
}

void TromAVerbEditor::resized()
{
    // a size set by the host (or anyone) snaps to the nearest of 75 / 100 / 125 % (screen pixels)
    const float sys = systemScale();
    if (hostScaling)
    {
        panel.setTransform (juce::AffineTransform::scale (kScales[scaleIdx] / sys));
        panel.setTopLeftPosition (0, 0);
        return;
    }
    const int i = nearestScale ((float) getWidth() * sys);
    const float u = kScales[i] / sys;
    if (i != scaleIdx || std::abs (getWidth() - (int) std::ceil (kW * u - 0.01f)) > 1 || std::abs (getHeight() - (int) std::ceil (kH * u - 0.01f)) > 1)
    {
        juce::Component::SafePointer<TromAVerbEditor> safe (this);
        if (i != scaleIdx) setScaleIndex (i, true);
        else juce::MessageManager::callAsync ([safe, i] { if (safe != nullptr) safe->setScaleIndex (i, false); });
        return;
    }
    panel.setTransform (juce::AffineTransform::scale (u));
    panel.setTopLeftPosition (0, 0);
}

void TromAVerbEditor::showMidiMenu (int i, const juce::String& name)
{
    const int code = midi.codeFor (i);
    juce::PopupMenu m;
    m.addSectionHeader (name);
    if (midi.isLearning (i)) m.addItem (2, "Cancel MIDI Learn");
    else m.addItem (1, "MIDI Learn");
    m.addItem (3, code >= 0 ? "Forget MIDI (" + MidiControl::describe (code) + ")" : juce::String ("Forget MIDI"), code >= 0);
    juce::Component::SafePointer<TromAVerbEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, i] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1) safe->midi.startLearn (i);
        else if (r == 2) safe->midi.cancelLearn();
        else if (r == 3) safe->midi.forget (i);
    });
}
