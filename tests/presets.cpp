// Preset system test (no GUI): save / load / modified flag / default / rename / delete /
// alphabetical list / project recall / forward compatibility / bypass untouched.
#include "../Source/PluginProcessor.h"
#include <cstdio>
#include <cstdlib>

static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  %-62s %s\n", what, ok ? "ok" : "FAIL"); if (! ok) ++fails; }
static float val (TromAVerbProcessor& p, const char* id)
{ auto* rp = p.apvts.getParameter (id); return rp->convertFrom0to1 (rp->getValue()); }
static void set (TromAVerbProcessor& p, const char* id, float v)
{ auto* rp = p.apvts.getParameter (id); rp->setValueNotifyingHost (rp->convertTo0to1 (v)); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("trom_presets").getFullPathName());
    dir.deleteRecursively(); dir.createDirectory();
   #if JUCE_WINDOWS
    _putenv_s ("TROMAVERB_PRESET_DIR", dir.getFullPathName().toRawUTF8());
   #else
    setenv ("TROMAVERB_PRESET_DIR", dir.getFullPathName().toRawUTF8(), 1);   // keep the real preset folder untouched
   #endif
    std::printf ("Preset folder (test): %s\n", PresetManager::rootFolder().getFullPathName().toRawUTF8());

    {
        TromAVerbProcessor p;
        check (p.presets.currentName() == "Default" && ! p.presets.isModified(), "new instance: \"Default\", not modified");
        check (val (p, "gateHold") == 1.0f && val (p, "gateThresh") == -80.0f, "gate defaults: hold 1 ms, level -80 dB");
        check (p.apvts.getParameter ("gateThresh")->getName (32) == "Gate Level", "\"Gate Threshold\" is now named \"Gate Level\"");
        set (p, "rdGain", 3.0f);
        check (p.presets.isModified(), "change a knob -> \"*\" (modified)");
        set (p, "rdGain", 7.0f);
        check (! p.presets.isModified(), "set it back -> \"*\" disappears");

        set (p, "rdGain", 9.0f); set (p, "load", 1.0f);
        check (p.presets.savePreset ("Crunch") && PresetManager::exists ("Crunch"), "Save preset... \"Crunch\" writes a file");
        check (p.presets.currentName() == "Crunch" && ! p.presets.isModified(), "after saving: current = Crunch, not modified");
        set (p, "orGain", 1.0f);
        check (p.presets.savePreset ("alpha"), "save a second preset \"alpha\"");
        auto list = PresetManager::listPresets();
        check (list.joinIntoString (",") == "alpha,Crunch", "user list is alphabetical (case-insensitive)");

        set (p, "rdGain", 2.0f); set (p, "bypass", 1.0f);
        check (p.presets.loadPreset ("Crunch") && val (p, "rdGain") == 9.0f && val (p, "load") == 1.0f, "load Crunch restores its values");
        check (val (p, "bypass") == 1.0f, "loading a preset never touches Bypass");
        set (p, "bypass", 0.0f);
        check (! p.presets.isModified() && p.presets.currentName() == "Crunch", "after loading: not modified");

        // project recall: the DAW saves and restores the state, incl. preset name and "*"
        set (p, "rdTreble", 2.0f);
        juce::MemoryBlock st; p.getStateInformation (st);
        TromAVerbProcessor q; q.setStateInformation (st.getData(), (int) st.getSize());
        check (q.presets.currentName() == "Crunch" && q.presets.isModified() && val (q, "rdTreble") == 2.0f, "project reopen: name \"Crunch*\" and tweaked value recalled");

        // Save as default -> new instances start with it
        set (p, "calOn", 1.0f); set (p, "rdGain", 6.5f);
        check (p.presets.saveAsDefault() && p.presets.currentName() == "Default", "Save as default -> current = Default");
    }
    {
        TromAVerbProcessor n;
        check (n.presets.currentName() == "Default" && val (n, "calOn") == 1.0f && val (n, "rdGain") == 6.5f && ! n.presets.isModified(),
               "new instance loads the saved Default (calibration On, gain 6.5)");
        set (n, "rdGain", 1.0f);
        n.presets.loadDefault();
        check (val (n, "rdGain") == 6.5f, "choosing \"Default\" in the list recalls it");

        // rename / delete
        n.presets.loadPreset ("alpha");
        check (n.presets.renamePreset ("alpha", "Zed") && PresetManager::exists ("Zed") && ! PresetManager::exists ("alpha")
               && n.presets.currentName() == "Zed", "Rename... alpha -> Zed (file and current name)");
        check (n.presets.deletePreset ("Zed") && ! PresetManager::exists ("Zed") && n.presets.currentName() == "Default",
               "Delete current preset -> file gone, shown as Default");
        check (! n.presets.deletePreset ("Default") && PresetManager::defaultFile().existsAsFile(), "Default can't be deleted");
        check (PresetManager::cleanName ("default").isEmpty() && PresetManager::cleanName ("  ").isEmpty()
               && PresetManager::cleanName ("My/Lead:1") == "MyLead1", "names: \"Default\" reserved, empty rejected, illegal chars removed");

        // forward compatibility: a preset from an older/newer version with missing and unknown params
        juce::XmlElement x ("TromAVerbPreset"); x.setAttribute ("rdGain", 4.0); x.setAttribute ("someFutureKnob", 1.0);
        x.writeTo (PresetManager::fileFor ("Old"));
        set (n, "orBass", 9.0f);
        check (n.presets.loadPreset ("Old") && val (n, "rdGain") == 4.0f && val (n, "orBass") == 4.0f,
               "older preset: missing controls take defaults, unknown ignored");
    }
    {   // factory reset path: no Default file -> factory settings
        PresetManager::defaultFile().deleteFile();
        TromAVerbProcessor f;
        check (val (f, "calOn") == 0.0f && val (f, "rdGain") == 7.0f, "no saved Default -> factory settings");
    }
    // ---------------------------------------------------------------- v0.04
    {
        TromAVerbProcessor p;
        check (p.apvts.getParameter ("load")->getAllValueStrings().joinIntoString ("/") == "4x12/2x12", "Speaker Load menu is 4x12 / 2x12");
        check (p.apvts.getParameter ("output")->getAllValueStrings().joinIntoString ("/") == "Speaker/DI Out/Preamp Out"
               && p.apvts.getParameter ("output")->getCurrentValueAsText() == "Speaker"
               && p.apvts.getParameter ("jack")->getAllValueStrings().joinIntoString ("/") == "4 Ohm/8 Ohm/16 Ohm"
               && p.apvts.getParameter ("jack")->getCurrentValueAsText() == "8 Ohm" && val (p, "diLevel") == 5.0f,
               "v0.11: Output Speaker / DI Out / Preamp Out (Speaker), Speaker Jack 4 / 8 / 16 Ohm (8), DI Level 5");
        {   juce::XmlElement o ("TromAVerbPreset"); o.setAttribute ("rdGain", 4.0);   // a v0.10 preset: no Output / Jack / DI
            o.writeTo (PresetManager::fileFor ("Old010"));
            set (p, "output", 1.0f); set (p, "jack", 0.0f);
            check (p.presets.loadPreset ("Old010") && p.apvts.getParameter ("output")->getCurrentValueAsText() == "Speaker"
                   && p.apvts.getParameter ("jack")->getCurrentValueAsText() == "8 Ohm", "v0.10 preset opens as before: Speaker on the 8 Ohm jack"); }
        juce::XmlElement x ("TromAVerbPreset"); x.setAttribute ("load", 2.0); x.setAttribute ("rdGain", 3.0);
        x.writeTo (PresetManager::fileFor ("Old1x12"));
        set (p, "load", 1.0f);
        check (p.presets.loadPreset ("Old1x12") && val (p, "load") == 0.0f && val (p, "rdGain") == 3.0f, "old preset saved with 1x12 opens on 4x12");
        auto* il = p.apvts.getParameter ("inLevel");
        check (il->getText (0.0f, 16) == "-inf" && il->convertFrom0to1 (il->getValueForText ("-inf")) == -60.0f, "Input Level bottom shows / accepts \"-inf\"");
    }
    {
        TromAVerbProcessor p;
        p.prepareToPlay (96000.0, 512);
        juce::AudioBuffer<float> buf (2, 512);
        auto send = [&] (std::initializer_list<juce::MidiMessage> msgs) {
            juce::MidiBuffer mb; int t = 0; for (auto& m : msgs) mb.addEvent (m, t++);
            buf.clear(); p.processBlock (buf, mb); };
        auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        const int iIn = p.midi.indexOf ("inLevel"), iGate = p.midi.indexOf ("gateOn"), iCh = p.midi.indexOf ("channel"), iBass = p.midi.indexOf ("rdBass");
        check (iIn >= 0 && iGate >= 0 && p.midi.indexOf ("oversampling") < 0, "every control is learnable (except Oversampling)");

        // learn: Input Level <- CC 11 (expression pedal)
        p.midi.startLearn (iIn);
        send ({ juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100) });
        check (p.midi.isLearning (iIn), "a slider ignores notes while learning");
        send ({ juce::MidiMessage::controllerEvent (1, 11, 40) });
        check (! p.midi.isLearning (iIn) && p.midi.codeFor (iIn) == 11, "MIDI Learn: Input Level <- CC 11");
        send ({ juce::MidiMessage::controllerEvent (1, 11, 0) });
        check (val (p, "inLevel") == -60.0f && p.apvts.getParameter ("inLevel")->getCurrentValueAsText() == "-inf", "pedal heel (0) -> Input Level -inf");
        send ({ juce::MidiMessage::controllerEvent (1, 11, 127) });
        check (std::abs (val (p, "inLevel")) < 0.05f, "pedal toe (127) -> Input Level 0 dB (not +12)");
        send ({ juce::MidiMessage::controllerEvent (1, 11, 64) });
        const float mid = val (p, "inLevel");
        check (mid > -13.0f && mid < -11.0f, "pedal half way -> about -12 dB (volume-pedal taper)");
        std::printf ("    (Input Level at CC 0/32/64/96/127: ");
        for (int v : { 0, 32, 64, 96, 127 }) { send ({ juce::MidiMessage::controllerEvent (1, 11, v) }); std::printf ("%s ", p.apvts.getParameter ("inLevel")->getCurrentValueAsText().toRawUTF8()); }
        std::printf ("dB)\n");

        // silence at heel: sine in, nothing out
        send ({ juce::MidiMessage::controllerEvent (1, 11, 0) });
        double ss = 0; double ph = 0; juce::MidiBuffer none;
        for (int b = 0; b < 200; ++b) { buf.clear(); p.processBlock (buf, none); }   // let the earlier pedal moves die away
        for (int b = 0; b < 200; ++b)
        {
            for (int i = 0; i < 512; ++i) { float s = 0.5f * (float) std::sin (ph); ph += 0.0144; buf.setSample (0, i, s); buf.setSample (1, i, s); }
            p.processBlock (buf, none);
            if (b > 100) for (int i = 0; i < 512; ++i) ss += buf.getSample (0, i) * buf.getSample (0, i);
        }
        const double outDb = juce::Decibels::gainToDecibels (std::sqrt (ss / (99 * 512)), -300.0);
        std::printf ("    (heel-down output with a -6 dBFS sine in: %.1f dBFS)\n", outDb);
        check (outDb < -120.0, "heel down = silence");

        // other sliders: full range
        p.midi.startLearn (iBass); send ({ juce::MidiMessage::controllerEvent (1, 7, 10) });
        send ({ juce::MidiMessage::controllerEvent (1, 7, 0) });   float b0 = val (p, "rdBass");
        send ({ juce::MidiMessage::controllerEvent (1, 7, 127) }); float b1 = val (p, "rdBass");
        check (b0 == 0.0f && b1 == 10.0f, "other sliders: CC covers the full range (0..10)");

        // footswitch: latching toggle
        p.midi.startLearn (iGate);
        send ({ juce::MidiMessage::controllerEvent (1, 20, 0) });
        check (p.midi.isLearning (iGate), "a switch waits for a press (value >= 64) when learning");
        send ({ juce::MidiMessage::controllerEvent (1, 20, 127) });
        check (p.midi.codeFor (iGate) == 20 && val (p, "gateOn") == 0.0f, "MIDI Learn: Noise Gate <- CC 20 (learning press doesn't toggle)");
        send ({ juce::MidiMessage::controllerEvent (1, 20, 127) }); bool a = val (p, "gateOn") == 1.0f;
        send ({ juce::MidiMessage::controllerEvent (1, 20, 0) });   bool b = val (p, "gateOn") == 1.0f;
        send ({ juce::MidiMessage::controllerEvent (1, 20, 127) }); bool c = val (p, "gateOn") == 0.0f;
        check (a && b && c, "footswitch press toggles On, release ignored, next press Off");
        p.midi.startLearn (iCh); send ({ juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90) });
        send ({ juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90) }); bool r1 = val (p, "channel") == 1.0f;
        send ({ juce::MidiMessage::noteOff (1, 36) });
        send ({ juce::MidiMessage::noteOn (1, 36, (juce::uint8) 90) }); bool r2 = val (p, "channel") == 0.0f;
        check (p.midi.codeFor (iCh) == 128 + 36 && r1 && r2, "footswitch sending notes: Channel Orange -> Red -> Orange");
        p.midi.startLearn (iIn); send ({ juce::MidiMessage::controllerEvent (1, 20, 50) });
        check (p.midi.codeFor (iIn) == 20 && p.midi.codeFor (iGate) == -1, "re-learning a CC moves it to the new control");
        p.midi.startLearn (iGate); send ({ juce::MidiMessage::controllerEvent (1, 20, 127) });  // back
        p.midi.startLearn (iIn); send ({ juce::MidiMessage::controllerEvent (1, 11, 30) });

        // MIDI channel
        p.midi.setChannel (2);
        set (p, "rdBass", 5.0f);
        send ({ juce::MidiMessage::controllerEvent (1, 7, 127) });
        bool ignored = val (p, "rdBass") == 5.0f;
        send ({ juce::MidiMessage::controllerEvent (2, 7, 127) });
        check (ignored && val (p, "rdBass") == 10.0f, "MIDI Channel 2: channel 1 ignored, channel 2 acts");
        p.midi.setChannel (0);
        p.midi.forget (iBass);
        check (p.midi.codeFor (iBass) == -1, "Forget MIDI removes the mapping");

        // Program Change -> presets (0 = Default, then alphabetical)
        auto list = PresetManager::listPresets();
        std::printf ("    (presets: Default, %s)\n", list.joinIntoString (", ").toRawUTF8());
        send ({ juce::MidiMessage::programChange (1, 1) }); pump (200);
        check (p.presets.currentName() == list[0], "Program Change 1 -> first user preset");
        send ({ juce::MidiMessage::programChange (1, 2) }); pump (200);
        check (p.presets.currentName() == list[1], "Program Change 2 -> second user preset");
        send ({ juce::MidiMessage::programChange (1, 0) }); pump (200);
        check (p.presets.currentName() == "Default", "Program Change 0 -> Default");
        send ({ juce::MidiMessage::programChange (1, 99) }); pump (200);
        check (p.presets.currentName() == "Default", "Program Change with no preset there -> ignored");
        check (p.getNumPrograms() == 128 && p.getProgramName (0) == "Default" && p.getProgramName (1) == list[0], "host program list = Default + presets");
        pump (2100);                                       // host program changes accepted after start-up
        p.setCurrentProgram (2); pump (200);
        check (p.presets.currentName() == list[1], "host program list selects presets too");
        pump (100);
        check (MidiControl::mapFile().existsAsFile(), "mappings saved to MidiMap.xml next to the presets");
    }
    {
        TromAVerbProcessor q;          // global: a new instance has the same mappings
        check (q.midi.codeFor (q.midi.indexOf ("inLevel")) == 11 && q.midi.codeFor (q.midi.indexOf ("gateOn")) == 20
               && q.midi.codeFor (q.midi.indexOf ("channel")) == 128 + 36, "mappings are global: a new instance has them");
        juce::MemoryBlock st; q.getStateInformation (st);
        q.presets.loadPreset (PresetManager::listPresets()[0]);
        q.setStateInformation (st.getData(), (int) st.getSize());
        q.setCurrentProgram (1); juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        check (q.presets.currentName() == "Default", "host re-sending a program number on project load is ignored");
    }
    std::printf ("%s (%d failed)\n", fails ? "PRESET TESTS FAILED" : "ALL PRESET TESTS PASSED", fails);
    return fails ? 1 : 0;
}
