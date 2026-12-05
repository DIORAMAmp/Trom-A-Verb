// PresetManager.h — user presets stored as files, shared by every instance, every
// project and every future version of the plugin.
//
//   Windows : %APPDATA%\DIORAMAmp\Trom-A-Verb  (folder)
//   macOS   : ~/Library/Application Support/DIORAMAmp/Trom-A-Verb/
//   Linux   : ~/.config/DIORAMAmp/Trom-A-Verb/
//   (the Preamp plugin uses its own "Trom-A-Verb Preamp" folder: its own presets, Default
//   and MIDI mappings)
//       Default.trompreset          the "Default" preset (loaded by every new instance)
//       Presets/<name>.trompreset   user presets
//
// A preset stores every parameter except Bypass, as plain (real-world) values keyed
// by parameter ID, so presets made by one version load in later ones: parameters a
// preset doesn't contain take their default value, unknown ones are ignored.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

#ifndef TROM_PREAMP_ONLY
 #define TROM_PREAMP_ONLY 0
#endif

class PresetManager
{
public:
    static constexpr const char* kDefaultName = "Default";
    static constexpr const char* kExt = ".trompreset";

    explicit PresetManager (juce::AudioProcessorValueTreeState& s) : apvts (s) {}

    // ---- folders ------------------------------------------------------------
    static juce::File rootFolder()
    {
       #if JUCE_MAC
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
       #else
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #endif
        if (auto env = juce::SystemStats::getEnvironmentVariable ("TROMAVERB_PRESET_DIR", {}); env.isNotEmpty())
            return juce::File (env);                                  // test hook
        auto dir = base.getChildFile ("DIORAMAmp").getChildFile (TROM_PREAMP_ONLY ? "Trom-A-Verb Preamp" : "Trom-A-Verb");
        // one-time migration: presets saved by v5 under the previous company folder
        auto old = base.getChildFile ("TromAudio").getChildFile ("Trom-A-Verb");
        if (! TROM_PREAMP_ONLY && ! dir.exists() && old.isDirectory()) old.copyDirectoryTo (dir);
        return dir;
    }
    static juce::File presetFolder() { return rootFolder().getChildFile ("Presets"); }
    static juce::File defaultFile()  { return rootFolder().getChildFile (juce::String (kDefaultName) + kExt); }
    static juce::File fileFor (const juce::String& name) { return presetFolder().getChildFile (name + kExt); }

    // user presets, alphabetical (case-insensitive, natural number order)
    static juce::StringArray listPresets()
    {
        juce::StringArray names;
        for (auto& f : presetFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + kExt))
            names.add (f.getFileNameWithoutExtension());
        names.sortNatural();
        return names;
    }

    // ---- names ---------------------------------------------------------------
    // returns an empty string if the name is unusable
    static juce::String cleanName (const juce::String& raw)
    {
        auto n = juce::File::createLegalFileName (raw.trim()).trim();
        if (n.isEmpty() || n.equalsIgnoreCase (kDefaultName)) return {};
        return n;
    }
    static bool exists (const juce::String& name) { return fileFor (name).existsAsFile(); }

    // ---- current preset ------------------------------------------------------
    juce::String currentName() const { return apvts.state.getProperty ("presetName", kDefaultName).toString(); }

    // true when any parameter differs from the values the current preset was loaded/saved with
    bool isModified() const
    {
        auto ref = apvts.state.getChildWithName ("PresetRef");
        for (auto* p : apvts.processor.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const auto id = rp->getParameterID();
                if (id == "bypass") continue;
                const float now = rp->convertFrom0to1 (rp->getValue());
                const float was = ref.isValid() && ref.hasProperty (id) ? (float) ref.getProperty (id)
                                                                         : rp->convertFrom0to1 (rp->getDefaultValue());
                const float span = rp->getNormalisableRange().end - rp->getNormalisableRange().start;
                if (std::abs (now - was) > 1e-4f * juce::jmax (1.0f, span)) return true;
            }
        return false;
    }

    // ---- actions (message thread) --------------------------------------------
    bool savePreset (const juce::String& name)            // name already cleaned
    {
        if (! writeFile (fileFor (name))) return false;
        markCurrent (name);
        return true;
    }
    bool saveAsDefault()
    {
        if (! writeFile (defaultFile())) return false;
        markCurrent (kDefaultName);
        return true;
    }
    bool loadPreset (const juce::String& name)
    {
        if (name == kDefaultName) { loadDefault(); return true; }
        if (! readFile (fileFor (name))) return false;
        markCurrent (name);
        return true;
    }
    // "Default": the saved default file, or the factory settings if none was saved
    void loadDefault()
    {
        if (! readFile (defaultFile())) applyValues ({});
        markCurrent (kDefaultName);
    }
    bool renamePreset (const juce::String& oldName, const juce::String& newName)
    {
        if (oldName == kDefaultName || ! exists (oldName)) return false;
        if (! fileFor (oldName).moveFileTo (fileFor (newName))) return false;
        if (currentName() == oldName) apvts.state.setProperty ("presetName", newName, nullptr);
        return true;
    }
    bool deletePreset (const juce::String& name)
    {
        if (name == kDefaultName || ! exists (name)) return false;
        if (! fileFor (name).deleteFile()) return false;
        if (currentName() == name)                     // keep the settings; compare against Default from now on
        {
            apvts.state.setProperty ("presetName", kDefaultName, nullptr);
            setReference (defaultValues());
        }
        return true;
    }

private:
    juce::AudioProcessorValueTreeState& apvts;

    // plain values of every parameter except bypass
    juce::NamedValueSet currentValues() const
    {
        juce::NamedValueSet v;
        for (auto* p : apvts.processor.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (rp->getParameterID() != "bypass")
                    v.set (rp->getParameterID(), rp->convertFrom0to1 (rp->getValue()));
        return v;
    }
    juce::NamedValueSet defaultValues() const
    {
        juce::NamedValueSet v;
        if (auto xml = juce::XmlDocument::parse (defaultFile()))
            for (int i = 0; i < xml->getNumAttributes(); ++i) v.set (xml->getAttributeName (i), xml->getDoubleAttribute (xml->getAttributeName (i)));
        for (auto* p : apvts.processor.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (rp->getParameterID() != "bypass" && ! v.contains (rp->getParameterID()))
                    v.set (rp->getParameterID(), rp->convertFrom0to1 (rp->getDefaultValue()));
        return v;
    }

    bool writeFile (const juce::File& f) const
    {
        juce::XmlElement xml ("TromAVerbPreset");
        for (auto& nv : currentValues()) xml.setAttribute (nv.name, (double) nv.value);
        f.getParentDirectory().createDirectory();
        return xml.writeTo (f);
    }
    bool readFile (const juce::File& f)
    {
        auto xml = juce::XmlDocument::parse (f);
        if (xml == nullptr || ! xml->hasTagName ("TromAVerbPreset")) return false;
        juce::NamedValueSet v;
        for (int i = 0; i < xml->getNumAttributes(); ++i) v.set (xml->getAttributeName (i), xml->getDoubleAttribute (xml->getAttributeName (i)));
        applyValues (v);
        return true;
    }
    // missing or out-of-range parameters -> their default value; bypass untouched
    void applyValues (const juce::NamedValueSet& v)
    {
        for (auto* p : apvts.processor.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                const auto id = rp->getParameterID();
                if (id == "bypass") continue;
                // a value outside the control's range (e.g. a menu item that no longer exists,
                // like the 1x12 load removed in v0.04) -> the control's default
                const auto& r = rp->getNormalisableRange();
                const bool ok = v.contains (id) && (float) (double) v[id] >= r.start - 1e-4f && (float) (double) v[id] <= r.end + 1e-4f;
                const float norm = ok ? rp->convertTo0to1 ((float) (double) v[id]) : rp->getDefaultValue();
                rp->beginChangeGesture(); rp->setValueNotifyingHost (norm); rp->endChangeGesture();
            }
    }
    void setReference (const juce::NamedValueSet& v)
    {
        auto ref = apvts.state.getOrCreateChildWithName ("PresetRef", nullptr);
        ref.removeAllProperties (nullptr);
        for (auto& nv : v) ref.setProperty (nv.name, nv.value, nullptr);
    }
    void markCurrent (const juce::String& name)
    {
        apvts.state.setProperty ("presetName", name, nullptr);
        setReference (currentValues());
    }
};
