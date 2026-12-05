// PluginEditor.h — Trom-A-Verb image-based editor (artwork by DIORAMAmp).
//
// The panel is the artwork at its native size (1800 x 900), shown at 75 / 100 / 125 %.
//   * Knobs: the knob bodies are part of the artwork; a 101-frame dot strip is drawn on
//     top (80 px strip on the big knobs, 67 px on the small ones).
//       hover            -> value in the centre of the knob
//       drag             -> change (vertical or horizontal)
//       Ctrl+drag (Win) / Cmd+drag (Mac) -> fine: 0.01 per pixel
//       Alt+click        -> default value
//       double-click     -> type a value
//       right-click      -> MIDI Learn / Forget MIDI
//   * Switches and the hand-written options: the "everything up / selected" artwork is
//     shown over the "all down / nothing selected" artwork where a switch is up or an
//     option is selected. Click to change; right-click for MIDI Learn.
//   * Preset, MIDI and Calibration Level boxes: click for the preset / MIDI menu; the
//     calibration box works like a knob (drag, Alt+click, double-click to type).
//   * The hand-drawn triangle (bottom right) resizes: 75 / 100 / 125 %. The size is saved
//     (Editor.xml next to the presets) and used by every new instance.
//   * Preamp Out greys out what isn't in that signal (Orange Presence, Sag, Tubes): its own base
//     artwork, and those controls don't respond.
//   * OUTPUT (Preamp Out / DI Out / Speaker): the output area of the panel is drawn from that
//     output's artwork. DI Out shows the DI Level slider and its value box (drag the slider, or
//     drag / double-click the box); Speaker shows Speaker Load and the 4 / 8 / 16 ohm jacks.
// Text (boxes, values) uses TeX Gyre Heros Cn Bold.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PresetManager.h"
#include "MidiControl.h"

namespace trom_gui
{
    constexpr int kW = 1800, kH = 900;
    struct Art
    {
        juce::Image down, downPre, up, spkNone, spkAll, diOut, handle, stripBig, stripSmall;
        juce::Typeface::Ptr face, faceRegular;   // TeX Gyre Heros Cn Bold (boxes, values); TeX Gyre Heros Regular (version)
        juce::Font font (float h) const;
        static const Art& get();
    };
}

//==============================================================================
// Preset box: shows the current preset ("*" when modified); click for the menu:
//   Save preset...  /  Save as default  /  Rename...  /  Delete current preset
//   Default  /  user presets (alphabetical)
class PresetBar : public juce::Component, private juce::Timer
{
public:
    explicit PresetBar (PresetManager& pm);
    ~PresetBar() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    PresetManager& presets;
    juce::String shown;
    void timerCallback() override { refresh(); }
    void refresh();
    void showMenu();
    void askName (const juce::String& title, const juce::String& initial, std::function<void (juce::String)> onOk);
    void confirm (const juce::String& title, const juce::String& msg, const juce::String& yes, std::function<void()> onYes);
    void error (const juce::String& msg);
    void doSaveAs();
    void doRename();
    void doDelete();
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetBar)
};

// MIDI box: shows the MIDI channel; click for the channel list and "Clear all MIDI mappings".
class MidiBox : public juce::Component, private juce::Timer
{
public:
    explicit MidiBox (MidiControl& m) : midi (m) { startTimerHz (10); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    ~MidiBox() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    MidiControl& midi;
    int shown = -2;
    void timerCallback() override { if (midi.channel() != shown) repaint(); }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiBox)
};

class TromAVerbEditor;

// A knob (strip != null) or a value box (strip == null) for one continuous parameter.
class ValueControl : public juce::Component
{
public:
    ValueControl (TromAVerbEditor&, juce::RangedAudioParameter&, const juce::Image* strip, bool alwaysShowValue);
    bool centred = false;                   // value box: text centred (DI Level) instead of left
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool hitTest (int x, int y) override;
    void refresh();                         // repaint if the value / MIDI state changed
    void setHover (bool h) { hover = h; repaint(); }   // (snapshot tool)
    juce::String valueText() const;
    void clickWhileEditing (const juce::MouseEvent&);
    ~ValueControl() override { if (watched != nullptr) watched->removeMouseListener (&outsideClick); }
    juce::RangedAudioParameter& param;
    int midiIndex = -1;

private:
    TromAVerbEditor& editor;
    const juce::Image* strip;
    bool alwaysShow, hover = false, dragging = false;
    float accNorm = 0.0f, shownValue = -1.0f;
    int lastX = 0, lastY = 0, shownMidi = -9;
    bool shownLearning = false;
    std::unique_ptr<juce::TextEditor> entry;
    // while a value is being typed: a click anywhere outside the box cancels it (like Esc)
    struct OutsideClick : juce::MouseListener
    {
        ValueControl& owner;
        explicit OutsideClick (ValueControl& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent& e) override { owner.clickWhileEditing (e); }
    } outsideClick { *this };
    juce::Component::SafePointer<juce::Component> watched;
    void setNorm (float v);
    void openEntry();
    void closeEntry (bool apply);
};

// DI Level slider: the hand-drawn line of the DI Out artwork with the handle image on it.
// Click / drag = position, Ctrl (Cmd) + drag = fine, Alt+click = default, wheel, right-click = MIDI.
class DiSlider : public juce::Component
{
public:
    DiSlider (TromAVerbEditor&, juce::RangedAudioParameter&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void refresh();
    static constexpr int kX0 = 1176, kX1 = 1389, kY = 557;     // line ends / centre (artwork pixels)
    static juce::Rectangle<int> area() { return { kX0 - 12, kY - 20, kX1 - kX0 + 24, 40 }; }
private:
    TromAVerbEditor& editor;
    juce::RangedAudioParameter& param;
    int midiIndex = -1, lastX = 0, shownMidi = -9;
    bool dragging = false, fine = false, shownLearning = false;
    float shownValue = -1.0f, accNorm = 0.0f;
    float normAt (float x) const;
    void setNorm (float v);
};

// The panel: artwork + overlays + all controls, in artwork coordinates (1800 x 900).
class TromPanel : public juce::Component, private juce::Timer
{
public:
    TromPanel (TromAVerbEditor&, juce::AudioProcessorValueTreeState&, PresetManager&, MidiControl&);
    ~TromPanel() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    struct Spot                      // a switch or a hand-written option
    {
        juce::RangedAudioParameter* param;
        int index;                   // choice index shown "up/selected" (bool: 1 = true)
        bool invert;                 // bypass: up = NOT bypassed
        juce::Rectangle<int> art, hit;
        int midiIndex;
        bool toggle;                 // a switch (click flips it) rather than an option (click selects it)
        const juce::Image* img;      // artwork with the mark (nullptr: the "everything up" artwork)
        int outMask;                 // Outputs it is shown / clickable with (bit 0 Speaker, 1 DI Out, 2 Preamp Out)
    };

    static constexpr int kVersionX = 22, kVersionBaseline = 895;   // "v1.00", bottom left
    static constexpr float kVersionH = 13.2f;
private:
    TromAVerbEditor& editor;
    juce::AudioProcessorValueTreeState& state;
    MidiControl& midi;
    PresetBar presetBox;
    MidiBox midiBox;
    std::vector<std::unique_ptr<ValueControl>> controls;
    std::unique_ptr<DiSlider> diSlider;
    ValueControl* diBox = nullptr;
    juce::RangedAudioParameter* outputParam = nullptr;
    int shownOutput = -1;
    static constexpr int kOutX = 965, kOutY = 504, kOutW = 790, kOutH = 231;   // output area of the artwork
    int outputIndex() const;
    std::vector<ValueControl*> powerAmpKnobs;      // Orange Presence, Sag: hidden (greyed in the artwork) with Preamp Out
    std::vector<Spot> spots;
    juce::Rectangle<int> led, triangle { 1740, 840, 60, 60 };
    juce::String lastState;
    bool resizing = false;

    void addKnob (const char* id, int x, int y, bool big);
    void addSwitch (const char* id, int upIndex, bool invert, juce::Rectangle<int> art, int pad = 12);
    void addOption (const char* id, int index, juce::Rectangle<int> art, juce::Rectangle<int> hit,
                    const juce::Image* img = nullptr, int outMask = 7);
    static int indexOf (const juce::RangedAudioParameter&);
    bool isUp (const Spot&) const;
    const Spot* spotAt (juce::Point<int>) const;
    void timerCallback() override;
};

//==============================================================================
// Sizes are in screen pixels: 100 % = 1800 x 900 pixels whatever the Windows display scaling
// (125 %, 150 %, ...), so the editor cancels the system / host scale (Windows, Linux). On macOS
// the sizes are in points, as for every Mac app (a Retina screen draws them with 2x pixels).
class TromAVerbEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    TromAVerbEditor (juce::AudioProcessor&, juce::AudioProcessorValueTreeState&, PresetManager&, MidiControl&);
    ~TromAVerbEditor() override { stopTimer(); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }
    void resized() override;
    void setScaleFactor (float) override;
    void parentHierarchyChanged() override { applyLayout(); }

    void showMidiMenu (int midiIndex, const juce::String& name);
    void setScaleIndex (int i, bool save);
    int scaleIndex() const { return scaleIdx; }
    static constexpr float kScales[3] = { 0.75f, 1.0f, 1.25f };
    static int nearestScale (float physicalWidth);
    float systemScale() const;           // screen pixels per editor unit (display scaling x host scale)
    MidiControl& midi;

private:
    struct Snap : juce::ComponentBoundsConstrainer
    {
        TromAVerbEditor* ed = nullptr;
        void checkBounds (juce::Rectangle<int>& b, const juce::Rectangle<int>&, const juce::Rectangle<int>&, bool, bool, bool, bool) override
        {
            const float sys = ed != nullptr ? ed->systemScale() : 1.0f;
            const float s = kScales[nearestScale ((float) b.getWidth() * sys)];
            b.setSize (juce::roundToInt (trom_gui::kW * s / sys), juce::roundToInt (trom_gui::kH * s / sys));
        }
    } snap;
    TromPanel panel;
    int scaleIdx = 1;
    float appliedSys = 0.0f;
    bool hostScaling = false;           // the host is applying a new display scale (its setBounds follows)
    void applyLayout();
    void timerCallback() override { if (std::abs (systemScale() - appliedSys) > 0.01f) applyLayout(); }
    static juce::File sizeFile() { return PresetManager::rootFolder().getChildFile ("Editor.xml"); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TromAVerbEditor)
};
