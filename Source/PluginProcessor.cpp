#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Input calibration. On: 0 dBFS at the plugin input = a full-scale sine at the
    // interface's maximum input level (dBu, rms) -> peak volts at the amp's input jack.
    // Off: 0 dBFS = 1.0 V peak (v1 behaviour).
    constexpr double kUncalibratedVoltsPerFS = 1.0;
    double dBuToPeakVolts (double dBu) { return 0.7745967 * std::pow (10.0, dBu / 20.0) * std::sqrt (2.0); }
    // output scaling per Output (0 dBFS =):
    //   Speaker   : 40 V peak across the speaker (≈ 100 W into 8 Ω)
    //   DI Out    : +24 dBu (12.28 V peak) at the slave jack, a common studio line reference
    //   Preamp Out: 30 V peak at V6b's grid (the phase inverter's input), as Trom-A-Verb Preamp
    constexpr double kOutputFSVolts[3] = { 40.0, 0.7745967 * 15.848932 * 1.4142136, 30.0 };

    juce::NormalisableRange<float> knob() { return { 0.0f, 10.0f, 0.01f }; }

    void addKnob (juce::AudioProcessorValueTreeState::ParameterLayout& l, const juce::String& id,
                  const juce::String& name, float def)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, knob(), def,
                juce::AudioParameterFloatAttributes()
                    .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2); })
                    .withValueFromStringFunction ([] (const juce::String& t) { return juce::jlimit (0.0f, 10.0f, t.getFloatValue()); })));
    }
    void addChoice (juce::AudioProcessorValueTreeState::ParameterLayout& l, const juce::String& id,
                    const juce::String& name, const juce::StringArray& items, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    }
}

// Input / Output Level knobs: 0 dB at noon. The minimum ... -0.01 dB covers the left half and
// +0.01 dB ... the maximum the right half. 0.01 dB steps.
static juce::NormalisableRange<float> zeroAtNoonRange (float lo, float hi)
{
    return { lo, hi,
             [lo, hi] (float, float, float n) { return n < 0.5f ? lo * (1.0f - 2.0f * n) : hi * (2.0f * n - 1.0f); },
             [lo, hi] (float, float, float v) { return v <= 0.0f ? 0.5f * (1.0f - v / lo) : 0.5f + 0.5f * v / hi; },
             [lo, hi] (float, float, float v) { return juce::jlimit (lo, hi, std::round (v * 100.0f) / 100.0f + 0.0f); } };   // + 0: no "-0.00"
}

juce::AudioProcessorValueTreeState::ParameterLayout TromAVerbProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    // ---- bypass
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "bypass", 1 }, "Bypass", false));

    // ---- input calibration (default level: 12 dBu = 0 dBFS)
    addChoice (l, "calOn", "Calibrate Input", { "Off", "On" }, 0);
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "calDbu", 1 }, "Calibration Level",
            juce::NormalisableRange<float> (-10.0f, 30.0f, 0.1f), 12.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dBu")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); })
                .withValueFromStringFunction ([] (const juce::String& t) { return juce::jlimit (-10.0f, 30.0f, t.getFloatValue()); })));

    // ---- noise gate (before the amp)
    addChoice (l, "gateOn", "Noise Gate", { "Off", "On" }, 0);
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gateThresh", 1 }, "Gate Level",
            juce::NormalisableRange<float> (-100.0f, 0.0f, 0.1f), -80.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); })
                .withValueFromStringFunction ([] (const juce::String& t) { return juce::jlimit (-100.0f, 0.0f, t.getFloatValue()); })));
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gateHold", 1 }, "Gate Hold",
            juce::NormalisableRange<float> (1.0f, 200.0f, 1.0f, 0.5f), 1.0f,
            juce::AudioParameterFloatAttributes().withLabel ("ms")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)); })
                .withValueFromStringFunction ([] (const juce::String& t) { return juce::jlimit (1.0f, 200.0f, t.getFloatValue()); })));

    // ---- front panel
    addChoice (l, "channel", "Channel", { "Orange (Vintage)", "Red (Modern)" }, 0);
    addChoice (l, "orangeMode", "Orange Mode", { "Clean", "Vintage High Gain" }, 0);
    addChoice (l, "redMode", "Red Mode", { "Blues", "Modern High Gain" }, 1);

    addKnob (l, "orGain", "Orange Gain", 5.0f);
    addKnob (l, "orTreble", "Orange Treble", 6.0f);
    addKnob (l, "orMid", "Orange Mid", 4.0f);
    addKnob (l, "orBass", "Orange Bass", 4.0f);
    if (! kPreamp) addKnob (l, "orPresence", "Orange Presence", 5.0f);   // power-amp (NFB) presence
    addKnob (l, "orReverb", "Orange Reverb", 0.0f);
    addKnob (l, "orMaster", "Orange Master", 5.0f);

    addKnob (l, "rdGain", "Red Gain", 7.0f);
    addKnob (l, "rdTreble", "Red Treble", 6.0f);
    addKnob (l, "rdMid", "Red Mid", 4.0f);
    addKnob (l, "rdBass", "Red Bass", 3.5f);
    addKnob (l, "rdPresence", kPreamp ? "Red Presence (Modern only)" : "Red Presence", 5.0f);
    addKnob (l, "rdReverb", "Red Reverb", 0.0f);
    addKnob (l, "rdMaster", "Red Master", 4.0f);

    addKnob (l, "tremDepth", "Tremolo Depth", 5.0f);
    addKnob (l, "tremSpeed", "Tremolo Speed", 5.0f);
    addChoice (l, "tremOrange", "Tremolo Orange", { "Off", "On" }, 0);
    addChoice (l, "tremRed", "Tremolo Red", { "Off", "On" }, 0);

    // ---- rear panel
    addChoice (l, "power", "Power", { "Bold", "Spongy" }, 0);
    addChoice (l, "rectifier", "Rectifier", { "Vacuum Tube (5U4)", "Silicon Diodes" }, 0);
    if (! kPreamp)
    {
        addChoice (l, "tubes", "Power Tubes / Bias", { "6L6", "EL34" }, 0);
        addChoice (l, "load", "Speaker Load", { "4x12", "2x12" }, 0);
        addChoice (l, "jack", "Speaker Jack", { "4 Ohm", "8 Ohm", "16 Ohm" }, 1);
        // Speaker; DI Out = the amp's SLAVE OUT (from the 4 ohm tap, SLAVE LEVEL 10K), the power
        // amp still driving the chosen speaker; Preamp Out = no power amp
        addChoice (l, "output", "Output", { "Speaker", "DI Out", "Preamp Out" }, 0);
        addKnob (l, "diLevel", "DI Level", 5.0f);
        // 0 = stiff supply, 5 = stock (schematic) supply impedance, 10 = twice as saggy
        addKnob (l, "sag", "Sag", 5.0f);
    }

    // ---- plugin
    // Input Level: bottom of the range (-60) = silence ("-inf"), so a MIDI pedal can mute
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "inLevel", 1 }, "Input Level",
            zeroAtNoonRange (MidiControl::kInputFloorDb, 12.0f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return v <= MidiControl::kInputFloorDb + 0.005f ? juce::String ("-inf") : juce::String (v + 0.0f, 2); })
                .withValueFromStringFunction ([] (const juce::String& t) {
                    if (t.trim().startsWithIgnoreCase ("-inf")) return MidiControl::kInputFloorDb;
                    return juce::jlimit (MidiControl::kInputFloorDb, 12.0f, t.getFloatValue()); })));
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "outLevel", 1 }, "Output Level",
            zeroAtNoonRange (-36.0f, 24.0f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v + 0.0f, 2); })
                .withValueFromStringFunction ([] (const juce::String& t) { return juce::jlimit (-36.0f, 24.0f, t.getFloatValue()); })));
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "oversampling", 1 }, "Oversampling",
            juce::StringArray { "1x", "2x", "4x" }, 0,
            juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    return l;
}

TromAVerbProcessor::TromAVerbProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));
    // a new instance starts from the "Default" preset (a project being reopened then
    // replaces this with its saved state in setStateInformation)
    presets.loadDefault();
    refreshPresetList();
    lastPresetName = presets.currentName();
    ignoreHostProgramUntil = juce::Time::getMillisecondCounter() + 2000;
    startTimerHz (20);
}

//==============================================================================
// presets as programs / MIDI Program Change
void TromAVerbProcessor::refreshPresetList()
{
    auto l = PresetManager::listPresets();
    const juce::ScopedLock sl (listLock);
    presetList = l;
}

const juce::String TromAVerbProcessor::getProgramName (int i)
{
    if (i == 0) return PresetManager::kDefaultName;
    const juce::ScopedLock sl (listLock);
    return juce::isPositiveAndBelow (i - 1, presetList.size()) ? presetList[i - 1] : juce::String ("-");
}

int TromAVerbProcessor::getCurrentProgram()
{
    const auto cur = presets.currentName();
    if (cur == PresetManager::kDefaultName) return 0;
    const juce::ScopedLock sl (listLock);
    const int i = presetList.indexOf (cur);
    return i >= 0 ? i + 1 : 0;
}

void TromAVerbProcessor::setCurrentProgram (int n)
{
    // from the host's program list. Ignored right after the plugin is created or a
    // project is restored (a host re-sending its stored program number must not
    // replace the project's settings), and when it is already the current preset.
    if (juce::Time::getMillisecondCounter() < ignoreHostProgramUntil) return;
    midi.requestProgram (n, false);
}

void TromAVerbProcessor::runProgram (int n, bool force)
{
    refreshPresetList();
    if (! force && n == getCurrentProgram()) return;
    if (n == 0) presets.loadDefault();
    else
    {
        juce::String name;
        { const juce::ScopedLock sl (listLock); name = presetList[n - 1]; }
        if (name.isEmpty() || ! presets.loadPreset (name)) return;      // no preset at that number
    }
}

void TromAVerbProcessor::timerCallback()
{
    midi.tick();
    bool force = false;
    const int prog = midi.takeProgramRequest (force);
    if (prog >= 0) runProgram (prog, force);
    if (++listPoll >= 20) { listPoll = 0; refreshPresetList(); }
    if (presets.currentName() != lastPresetName)
    {
        lastPresetName = presets.currentName();
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }
}

bool TromAVerbProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    auto in = layouts.getMainInputChannelSet();
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

int TromAVerbProcessor::chooseOsIndex (int choice) const
{
    return juce::jlimit (0, 2, choice);                 // 1x, 2x, 4x
}

void TromAVerbProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostRate = sampleRate;
    maxBlock = juce::jmax (1, samplesPerBlock);
    for (int i = 0; i < 3; ++i)
    {
        if (i == 0) { oversamplers[0].reset(); continue; }
        oversamplers[(size_t) i] = std::make_unique<juce::dsp::Oversampling<float>> (
            1, (size_t) i, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        oversamplers[(size_t) i]->initProcessing ((size_t) maxBlock);
    }
    mono.setSize (1, maxBlock); dryBuf.setSize (1, maxBlock);
    inGain.reset (sampleRate, 0.05); outGain.reset (sampleRate, 0.05);
    activeOsChoice = -1;
    reinitialise();
}

void TromAVerbProcessor::reinitialise()
{
    activeOsChoice = (int) p ("oversampling");
    activeOutput = kPreamp ? 2 : (int) p ("output");
    osIndex = chooseOsIndex (activeOsChoice);
    const int factor = 1 << osIndex;
    if (oversamplers[(size_t) osIndex]) oversamplers[(size_t) osIndex]->reset();
    amp.setSettings (readSettings());
    amp.prepare (hostRate * factor, factor);       // DC operating point solved here
    latency = oversamplers[(size_t) osIndex]
                ? (int) std::lround (oversamplers[(size_t) osIndex]->getLatencyInSamples()) : 0;
    setLatencySamples (latency);
    dryDelay.setSize (1, latency + 1); dryDelay.clear(); dryPos = 0;
    gate.reset();
    wetMix = bypassParam != nullptr && bypassParam->get() ? 0.0f : 1.0f; bypassIdle = 0;
    fadeGain = 0.0f; fadeStep = (float) (1.0 / (0.25 * hostRate));
    inGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (p ("inLevel"), MidiControl::kInputFloorDb + 0.005f));
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (p ("outLevel")));
}

tov::AmpSettings TromAVerbProcessor::readSettings() const
{
    tov::AmpSettings s;
    auto k = [&] (const char* id) { return (double) p (id) / 10.0; };
    s.channel = (int) p ("channel");
    s.orangeMode = (int) p ("orangeMode");
    s.redMode = (int) p ("redMode");
    s.gain[0] = k ("orGain"); s.treble[0] = k ("orTreble"); s.mid[0] = k ("orMid"); s.bass[0] = k ("orBass");
    s.presence[0] = kPreamp ? 0.5 : k ("orPresence"); s.reverb[0] = k ("orReverb"); s.master[0] = k ("orMaster");
    s.gain[1] = k ("rdGain"); s.treble[1] = k ("rdTreble"); s.mid[1] = k ("rdMid"); s.bass[1] = k ("rdBass");
    s.presence[1] = k ("rdPresence"); s.reverb[1] = k ("rdReverb"); s.master[1] = k ("rdMaster");
    s.tremDepth = k ("tremDepth"); s.tremSpeed = k ("tremSpeed");
    s.tremOrange = p ("tremOrange") > 0.5f; s.tremRed = p ("tremRed") > 0.5f;
    s.spongy = p ("power") > 0.5f; s.siliconRect = p ("rectifier") > 0.5f;
    // menu 4x12 / 2x12 -> DSP loads 1 / 2 (0 = resistive and 3 = 1x12: test use only)
    if (! kPreamp)
    {
        s.el34 = p ("tubes") > 0.5f; s.load = 1 + (int) std::lround (p ("load")); s.sag = p ("sag") / 5.0;
        s.jack = (int) p ("jack"); s.output = (int) p ("output"); s.diLevel = k ("diLevel");
        // Preamp Out: no power tubes, so Tubes doesn't apply (the supply idles as with 6L6s, as in Trom-A-Verb Preamp)
        if (s.output == 2) s.el34 = false;
    }
    return s;
}

void TromAVerbProcessor::delayDry (const float* in, float* out, int n)
{
    // dry signal delayed by the plugin latency so bypass stays time-aligned
    auto* d = dryDelay.getWritePointer (0);
    const int L = dryDelay.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        d[dryPos] = in[i];
        int r = dryPos - latency; if (r < 0) r += L;
        out[i] = d[r];
        if (++dryPos >= L) dryPos = 0;
    }
}

void TromAVerbProcessor::processGate (float* x, int n)
{
    if (p ("gateOn") < 0.5f) { gate.gain = 1.0; gate.open = true; return; }
    const double fs = hostRate;
    // pre-open 0 ms, attack 1 ms, hold (user, 1–200 ms, default 1), release 200 ms, hysteresis 0 dB
    const double thr = juce::Decibels::decibelsToGain ((double) p ("gateThresh"), -200.0);
    const double thrClose = thr;                                        // hysteresis 0 dB
    const double envRel = std::exp (-1.0 / (0.010 * fs));               // detector release 10 ms
    const double attStep = 1.0 / (0.001 * fs);                          // attack: fully open in 1 ms
    const double relStep = 1.0 / (0.200 * fs);                          // release: fully closed in 200 ms
    const double hold = juce::jlimit (1.0, 200.0, (double) p ("gateHold")) * 1e-3 * fs;
    for (int i = 0; i < n; ++i)
    {
        const double a = std::abs ((double) x[i]);
        gate.env = a > gate.env ? a : a + envRel * (gate.env - a);
        if (gate.env >= thr)              { gate.open = true; gate.holdLeft = hold; }
        else if (gate.holdLeft > 0)       { gate.holdLeft -= 1.0; }
        else if (gate.env < thrClose)     { gate.open = false; }
        // linear ramps (like ReaGate's attack/release times), applied with a squared
        // curve so the fade is smooth in level
        gate.gain = gate.open ? juce::jmin (1.0, gate.gain + attStep) : juce::jmax (0.0, gate.gain - relStep);
        x[i] *= (float) (gate.gain * gate.gain);
    }
}

void TromAVerbProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiIn)
{
    midi.handleMidi (midiIn); midiIn.clear();
    // host-side bypass without our parameter: latency-aligned dry signal
    const int n = buffer.getNumSamples();
    if (n == 0) return;
    if (n > maxBlock) prepareToPlay (hostRate, n);
    auto* m = mono.getWritePointer (0);
    if (getTotalNumInputChannels() > 0) delayDry (buffer.getReadPointer (0), m, n);
    else juce::FloatVectorOperations::clear (m, n);
    for (int c = 0; c < getTotalNumOutputChannels(); ++c) buffer.copyFrom (c, 0, mono, 0, 0, n);
}

void TromAVerbProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiIn)
{
    juce::ScopedNoDenormals noDenormals;
    // MIDI first, so a pedal move takes effect in this block
    midi.handleMidi (midiIn); midiIn.clear();
    const int n = buffer.getNumSamples();
    const int nIn = getTotalNumInputChannels(), nOut = getTotalNumOutputChannels();
    if (n == 0) return;

    // Oversampling or Output changed: re-warm the circuit (and fade in). Switching to or from
    // Preamp Out starts or stops the power amp, and each output has its own level scale.
    if ((int) p ("oversampling") != activeOsChoice || (! kPreamp && (int) p ("output") != activeOutput)) reinitialise();
    if (n > maxBlock) { prepareToPlay (hostRate, n); }

    // ---- dry (latency-aligned) copy of the guitar input, for bypass
    float* dry = dryBuf.getWritePointer (0);
    if (nIn > 0) delayDry (buffer.getReadPointer (0), dry, n); else juce::FloatVectorOperations::clear (dry, n);

    const bool bypassed = bypassParam != nullptr && bypassParam->get();
    const float fadeStepBypass = (float) (1.0 / (0.010 * hostRate));       // 10 ms crossfade
    if (! bypassed) bypassIdle = 0;
    // fully bypassed and the amp has idled on silence for 1 s: dry only, no amp processing
    if (bypassed && wetMix <= 0.0f && bypassIdle > (int) hostRate)
    {
        for (int c = 0; c < nOut; ++c) buffer.copyFrom (c, 0, dry, n);
        return;
    }

    amp.setSettings (readSettings());
    inGain.setTargetValue (juce::Decibels::decibelsToGain (p ("inLevel"), MidiControl::kInputFloorDb + 0.005f));
    outGain.setTargetValue (juce::Decibels::decibelsToGain (p ("outLevel")));

    // guitar is mono: use the first input channel. Noise gate first, then input trim.
    auto* m = mono.getWritePointer (0);
    if (nIn > 0 && ! (bypassed && wetMix <= 0.0f)) juce::FloatVectorOperations::copy (m, buffer.getReadPointer (0), n);
    else juce::FloatVectorOperations::clear (m, n);                          // bypassed: amp idles on silence
    if (bypassed && wetMix <= 0.0f) bypassIdle += n;
    processGate (m, n);
    for (int i = 0; i < n; ++i) m[i] *= inGain.getNextValue();

    juce::dsp::AudioBlock<float> block (mono.getArrayOfWritePointers(), 1, (size_t) n);
    auto* os = oversamplers[(size_t) osIndex].get();
    juce::dsp::AudioBlock<float> up = os ? os->processSamplesUp (block) : block;

    float* u = up.getChannelPointer (0);
    const size_t nu = up.getNumSamples();
    const double inScale = p ("calOn") > 0.5f ? dBuToPeakVolts (p ("calDbu")) : kUncalibratedVoltsPerFS;
    const double outScale = 1.0 / kOutputFSVolts[juce::jlimit (0, 2, activeOutput)];
    for (size_t i = 0; i < nu; ++i)
    {
        double y = amp.process ((double) u[i] * inScale) * outScale;
        if (! std::isfinite (y)) y = 0.0;
        u[i] = (float) juce::jlimit (-8.0, 8.0, y);
    }
    if (os) os->processSamplesDown (block);

    for (int i = 0; i < n; ++i)
    {
        fadeGain = juce::jmin (1.0f, fadeGain + fadeStep);
        wetMix = bypassed ? juce::jmax (0.0f, wetMix - fadeStepBypass) : juce::jmin (1.0f, wetMix + fadeStepBypass);
        const float wet = m[i] * outGain.getNextValue() * fadeGain * fadeGain;
        m[i] = wet * wetMix + dry[i] * (1.0f - wetMix);
    }
    for (int c = 0; c < nOut; ++c) buffer.copyFrom (c, 0, mono, 0, 0, n);
}

juce::AudioProcessorEditor* TromAVerbProcessor::createEditor()
{
    // plain generic editor: sliders (with type-in value boxes) and drop-down menus
    return new TromAVerbEditor (*this, apvts, presets, midi);
}

void TromAVerbProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, destData);
}

void TromAVerbProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            lastPresetName = presets.currentName();
            ignoreHostProgramUntil = juce::Time::getMillisecondCounter() + 2000;
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TromAVerbProcessor(); }
