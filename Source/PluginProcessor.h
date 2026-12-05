#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "dsp/TremAmp.h"
#include "PresetManager.h"
#include "MidiControl.h"

#ifndef TROM_PREAMP_ONLY
 #define TROM_PREAMP_ONLY 0
#endif

class TromAVerbProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    TromAVerbProcessor();
    ~TromAVerbProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    // the plugin's own Bypass is the host's bypass (the host's bypass button drives it)
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }      // MIDI Learn + Program Change
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    // programs = the preset list (0 = Default, then user presets alphabetically), so the
    // host's program list / MIDI Program Change can select presets
    static constexpr int kNumPrograms = 128;
    int getNumPrograms() override { return kNumPrograms; }
    int getCurrentProgram() override;
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    PresetManager presets { apvts };
    MidiControl midi { *this };
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    static constexpr bool kPreamp = TROM_PREAMP_ONLY != 0;
    tov::TremAmp amp { kPreamp };
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> oversamplers; // 1x,2x,4x
    int osIndex = 1, activeOsChoice = -1, activeOutput = 0;
    double hostRate = 48000.0;
    int maxBlock = 512;
    juce::AudioBuffer<float> mono;
    float fadeGain = 0.0f, fadeStep = 0.0f;
    juce::SmoothedValue<float> inGain, outGain;

    // ---- bypass: latency-matched dry path + 10 ms crossfade; the amp keeps running
    //      on silence for 1 s after bypassing (so it resumes from idle), then stops
    juce::AudioParameterBool* bypassParam = nullptr;
    juce::AudioBuffer<float> dryDelay, dryBuf; int dryPos = 0, latency = 0;
    float wetMix = 1.0f; int bypassIdle = 0;
    void delayDry (const float* in, float* out, int n);

    // ---- noise gate (first in the chain, on the DI signal at the host rate)
    struct Gate {
        double env = 0, gain = 1, holdLeft = 0; bool open = false;
        void reset() { env = 0; gain = 1; holdLeft = 0; open = false; }
    } gate;
    void processGate (float* x, int n);

    // message-thread housekeeping (MIDI map file, program changes)
    void timerCallback() override;
    juce::CriticalSection listLock; juce::StringArray presetList; int listPoll = 0;
    juce::String lastPresetName;
    juce::uint32 ignoreHostProgramUntil = 0;
    void refreshPresetList();
    void runProgram (int n, bool force);

    int chooseOsIndex (int choice) const;
    void reinitialise();
    tov::AmpSettings readSettings() const;
    float p (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TromAVerbProcessor)
};
