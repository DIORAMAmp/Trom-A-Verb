// MidiControl.h — MIDI Learn for every control, shared by every instance, every project
// and every future version (stored next to the presets, in MidiMap.xml).
//
//   * Right-click a control in the editor -> "MIDI Learn", then move a pedal / press a
//     footswitch: that CC (or note) now drives the control.
//   * Sliders follow a CC over their full range. Input Level is special: the pedal goes
//     from silence (-inf, heel) to 0 dB (toe) with a volume-pedal taper, never above 0 dB.
//   * Switches and menus toggle (latching): each press (CC value >= 64, or Note On)
//     flips On/Off or steps to the next menu item. Releases (CC < 64, Note Off) are ignored.
//   * MIDI channel: Omni or 1–16.
//   * Program Change n selects a preset: 0 = Default, 1.. = user presets (alphabetical).
//
// Thread use: handleMidi() runs on the audio thread and only touches atomics and
// parameters; file I/O and preset loading happen in tick() on the message thread.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PresetManager.h"

class MidiControl
{
public:
    static constexpr int kNone = -1;          // codes: 0..127 = CC number, 128..255 = note + 128
    static constexpr float kInputFloorDb = -60.0f;   // Input Level minimum = silence

    explicit MidiControl (juce::AudioProcessor& proc)
    {
        for (auto* p : proc.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const auto id = rp->getParameterID();
                if (id == "oversampling") continue;                 // not automatable (re-initialises the amp)
                params.push_back (rp);
                ids.add (id);
                isSwitch.push_back (dynamic_cast<juce::AudioParameterChoice*> (rp) != nullptr
                                    || dynamic_cast<juce::AudioParameterBool*> (rp) != nullptr);
            }
        codes = std::make_unique<std::atomic<int>[]> (params.size());
        for (size_t i = 0; i < params.size(); ++i) { codes[i] = kNone; }
        load();
    }

    static juce::File mapFile() { return PresetManager::rootFolder().getChildFile ("MidiMap.xml"); }

    // ---- queries / GUI actions (message thread) ----------------------------------
    int indexOf (const juce::String& id) const { return ids.indexOf (id); }
    int codeFor (int i) const { return juce::isPositiveAndBelow (i, (int) params.size()) ? codes[(size_t) i].load() : kNone; }
    bool isLearning (int i) const { return learning.load() == i && i >= 0; }
    void startLearn (int i) { learning = i; }
    void cancelLearn() { learning = -1; }
    void forget (int i) { if (codeFor (i) != kNone) { codes[(size_t) i] = kNone; dirty = true; } }
    int  numMapped() const { int n = 0; for (size_t i = 0; i < params.size(); ++i) n += codes[i].load() != kNone ? 1 : 0; return n; }
    void forgetAll() { for (size_t i = 0; i < params.size(); ++i) codes[i] = kNone; learning = -1; dirty = true; }
    int  channel() const { return chan.load(); }                     // 0 = Omni, 1..16
    void setChannel (int c) { if (c != chan.load()) { chan = juce::jlimit (0, 16, c); dirty = true; } }

    static juce::String describe (int code)
    {
        if (code < 0) return {};
        if (code < 128) return "CC " + juce::String (code);
        return "Note " + juce::MidiMessage::getMidiNoteName (code - 128, true, true, 3);
    }

    // ---- audio thread ------------------------------------------------------------
    void handleMidi (const juce::MidiBuffer& midi)
    {
        const int ch = chan.load();
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (ch != 0 && m.getChannel() != ch) continue;
            if (m.isController())                    onCode (m.getControllerNumber(), m.getControllerValue());
            else if (m.isNoteOn())                   onCode (128 + m.getNoteNumber(), 127);
            else if (m.isProgramChange())            requestProgram (m.getProgramChangeNumber(), true);
        }
    }
    // Program Change (from MIDI, or from the host's program list). force = reload even
    // if it's the current preset (a real MIDI message always acts).
    void requestProgram (int n, bool force) { pendingProgram = juce::jlimit (0, 127, n) | (force ? 0x100 : 0); }

    // ---- message thread, ~20 Hz: save/reload the shared map, run preset changes ---
    // returns the requested program (or -1) and whether it was forced
    int takeProgramRequest (bool& force)
    {
        const int v = pendingProgram.exchange (-1);
        if (v < 0) return -1;
        force = (v & 0x100) != 0;
        return v & 0xff;
    }
    void tick()
    {
        if (dirty.exchange (false)) save();
        if (++pollCount >= 20)                    // once a second: pick up changes from other instances
        {
            pollCount = 0;
            auto f = mapFile();
            if (f.existsAsFile() && f.getLastModificationTime() != fileTime) load();
        }
    }

private:
    std::vector<juce::RangedAudioParameter*> params;
    juce::StringArray ids;
    std::vector<bool> isSwitch;
    std::unique_ptr<std::atomic<int>[]> codes;
    std::atomic<int> learning { -1 }, chan { 0 }, pendingProgram { -1 };
    std::atomic<bool> dirty { false };
    juce::Time fileTime;
    int pollCount = 0;

    void onCode (int code, int value)
    {
        const int L = learning.load();
        if (L >= 0)
        {
            // learning: sliders take CCs only; switches take CCs or notes. Wait for a
            // "press" (value >= 64) on switches so a pedal at rest doesn't get learned.
            const bool isNote = code >= 128;
            if (isSwitch[(size_t) L] ? (value >= 64) : ! isNote)
            {
                for (size_t i = 0; i < params.size(); ++i) if (codes[i].load() == code) codes[i] = kNone;  // one control per CC/note
                codes[(size_t) L] = code;
                learning = -1;
                dirty = true;
            }
            return;
        }
        for (size_t i = 0; i < params.size(); ++i)
            if (codes[i].load() == code) apply (i, value);
    }

    void apply (size_t i, int value)
    {
        auto* p = params[i];
        if (isSwitch[i])
        {
            if (value < 64) return;                                   // release: ignored (latching)
            const int n = juce::jmax (2, p->getNumSteps());
            const int cur = juce::roundToInt (p->getValue() * (float) (n - 1));
            p->setValueNotifyingHost ((float) ((cur + 1) % n) / (float) (n - 1));
            return;
        }
        const float x = (float) value / 127.0f;
        float norm = x;
        if (ids[(int) i] == "inLevel")
        {
            // volume-pedal taper: gain = x^2  ->  heel = silence, toe = 0 dB, never above
            const float db = x <= 0.0f ? kInputFloorDb : juce::jmax (kInputFloorDb, 40.0f * std::log10 (x));
            norm = p->convertTo0to1 (db);
        }
        if (std::abs (p->getValue() - norm) > 1e-6f) p->setValueNotifyingHost (norm);
    }

    void load()
    {
        auto f = mapFile();
        fileTime = f.getLastModificationTime();
        auto xml = juce::XmlDocument::parse (f);
        if (xml == nullptr || ! xml->hasTagName ("TromAVerbMidiMap")) return;
        chan = juce::jlimit (0, 16, xml->getIntAttribute ("channel", 0));
        for (size_t i = 0; i < params.size(); ++i) codes[i] = kNone;
        for (auto* e : xml->getChildWithTagNameIterator ("Map"))
        {
            const int i = ids.indexOf (e->getStringAttribute ("param"));
            const int c = e->getIntAttribute ("code", kNone);
            if (i >= 0 && c >= 0 && c < 256) codes[(size_t) i] = c;     // unknown controls ignored
        }
    }
    void save()
    {
        juce::XmlElement xml ("TromAVerbMidiMap");
        xml.setAttribute ("channel", chan.load());
        for (size_t i = 0; i < params.size(); ++i)
            if (const int c = codes[i].load(); c != kNone)
            {
                auto* e = xml.createNewChildElement ("Map");
                e->setAttribute ("param", ids[(int) i]);
                e->setAttribute ("code", c);
                e->setAttribute ("what", describe (c));               // for humans reading the file
            }
        auto f = mapFile();
        f.getParentDirectory().createDirectory();
        xml.writeTo (f);
        fileTime = f.getLastModificationTime();
    }
};
