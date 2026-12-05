# Trom-A-Verb v1.00 — DIORAMAmp

A VST3 model of the Dual Rectifier Trem-O-Verb, built at component level from the schematics. No cabinet simulation — use your IR loader.

![Trom-A-Verb](docs/Trom-A-Verb-GUI.png)

*All trademarks, service marks, and trade names are the property of their respective owners. Any references to third-party products or brands are for identification and compatibility purposes only and do not indicate sponsorship, endorsement, or affiliation by the trademark holders.*

## What's modelled

The Mesa/Boogie Dual Rectifier Trem-O-Verb head (RR-1E schematics):
* preamp, both channels and all four modes;
* spring reverb and tremolo;
* long-tail phase inverter, 4 × 6L6 or EL34 in push-pull;
* output transformer, negative feedback, and power-supply sag;
* speaker load.

The plugin is called "Trom-A-Verb" (file `Trom-A-Verb.vst3`). Each new version installs over the previous one, and projects open with it. The version number is shown at the bottom left of the panel and in the host's plugin info.

## Controls

**Front panel**
* **Channel:** Orange / Red.
* **Modes:** Orange Clean / Vintage High Gain; Red Blues / Modern High Gain.
* **Per channel:** Gain, Treble, Mid, Bass, Presence, Reverb, Master.
* **Tremolo:** Depth, Speed, and on/off per channel (Orange, Red).

Both channels' Reverb defaults to 0.

**Rear panel**
* **Power:** Bold / Spongy (mains tap).
* **Rectifier:** 5U4 tube / silicon diodes.
* **Tubes:** 6L6 / EL34, with the matching bias.
* **Sag** (0–10): scales the power supply's source impedance (rectifier, windings, choke).
  * 5 = the stock supply, 0 = perfectly stiff, 10 = twice the stock impedance.
  * Idle voltages stay at the schematic's values for every setting; only the drop under load changes.

**Output** (click the hand-written line; the arrow shows the one in use)
* **Speaker:** the voltage across the speaker; 0 dBFS ≈ 40 V peak ≈ 100 W into 8 Ω.
  * **Speaker Load:** Celestion V30 4x12 or 2x12, closed back (default 4x12).
  * **Jack:** the 4 / 8 / 16 ohm jack the cab is plugged into. The cabs are 8 Ω, so 8 is the matched jack and the default.
    * On the 4 ohm jack the power tubes see twice the plate load: less power, earlier compression.
    * On the 16 ohm jack they see half of it: more current, a different clip.
* **DI Out:** the amp's slave jack.
  * The circuit is the schematic's: the 4 Ω tap through 6.8K, the SLAVE LEVEL 10K pot (wired as a rheostat to ground), into the next device's 10K input.
  * The power amp keeps driving the speaker load and jack chosen under Speaker, and that load shapes the signal, as on the real amp.
  * **DI Level** slider (default 5).
    * To change it: drag the handle, click a point on the line, or Alt+click for the default. You can also drag or double-click the value box.
    * At 10 the DI jack gives −10.5 dB re the 8 Ω speaker voltage; 5 is 2.2 dB below that.
  * 0 dBFS = +24 dBu (12.28 V peak). Feed it to a power-amp plugin for a slave rig.
* **Preamp Out:** the signal at the phase inverter's input; 0 dBFS = 30 V peak.
  * The phase inverter, output tubes, transformer and speaker aren't computed, so it uses about 35–45 % less CPU.
  * Orange Presence (in the power amp's feedback loop), Sag and Tubes don't apply: the panel shows them greyed out, and they keep their settings for the other outputs.
* Changing Output re-warms the circuit and fades in over 0.25 s.

**Plugin**
* **Input Level:** −inf … +12 dB, 0 dB at noon.
* **Output Level:** −36 … +24 dB, 0 dB at noon.
* **Oversampling:** 1× / 2× / 4× (default 1×). Changing it re-warms the circuit and fades in over 0.25 s.
* **Power switch:** up = on (LED lit); down = bypassed. It's also the host's bypass.
  * Bypassed, the output is the input delayed by the plugin's latency (so it stays time-aligned), with a 10 ms crossfade.
  * After 1 s bypassed the amp stops processing (no CPU), and it resumes from idle.

## Using the panel

* **Knobs:**
  * Hover to show the value (and the MIDI mapping, if any). Drag up or right to turn up, down or left to turn down.
  * Ctrl+drag (Cmd on Mac) moves in 0.01 steps; the mouse wheel works too.
  * Alt+click (Option on Mac) returns to the default.
  * Double-click to type a value: Enter applies it, Esc or a click outside the box cancels it.
* **Switches:** click to flip. Up means: plugin on, Orange, Clean, Blues, Tremolo on, Calibration on, Noise Gate on.
* **Hand-written options** (Power, Rectifier, Tubes, Output, Speaker Load, the ohm jacks, Oversampling): click a word to select it; its circle, box, underline or arrow appears.
  * Speaker Load and the jacks show with Output = Speaker only; the DI Level slider with DI Out only.
* **Window size:** drag the hand-drawn triangle in the bottom-right corner. The window snaps to 75 / 100 / 125 % (1350 × 675 / 1800 × 900 / 2250 × 1125).
  * The sizes are in screen pixels whatever the system's display scaling. On a Mac they're in points.
  * Every new instance opens at the last size used (`Editor.xml`, next to the presets).
* **Fonts:** TeX Gyre Heros Cn Bold for the boxes and values, TeX Gyre Heros Regular for the version number (GUST Font License), embedded with the artwork (`gui/`).

## Input calibration

**Calibrate Input** (Off / On, default Off) and **Calibration Level** (dBu, default +12 dBu).
* **Off:** 0 dBFS = 1 V peak at the amp's input jack.
* **On:** a full-scale sine (0 dBFS) is treated as your audio interface's maximum input level in dBu, so the first tube sees the voltage your guitar actually produced.
  * Set the Calibration Level to the dBu level that reaches 0 dBFS on your interface's instrument input, at the gain you record with.
  * At +12 dBu (3.09 V rms, 4.36 V peak) the amp is driven 12.8 dB harder than with calibration off at the same recording level.
  * If you raise the interface's input gain, lower the Calibration Level by the same amount.
* **Input Level** works as an extra trim on top.

## Noise Gate

**Noise Gate** (Off / On, default Off), first in the chain: on the DI signal, before Input Level and the amp.
* **Gate Level** (threshold): −100 … 0 dBFS, default −80.
* **Gate Hold:** 1 … 200 ms, default 1 ms.
* **Fixed:** pre-open 0 ms, attack 1 ms, release 200 ms, hysteresis 0 dB, full mute when closed.

If the gate chatters on notes dying right at the threshold, raise Hold.

## Presets

The **Preset** box shows the current preset; a `*` after the name means a setting differs from it (it disappears if you set things back). Click it for:
* **Save preset...** — name and save the current settings. It asks before replacing a preset; "Default" is reserved.
* **Save as default** — the current settings become "Default", which every **new** instance starts with. Existing projects are never changed: the host restores each instance's own settings.
* **Rename...** / **Delete current preset** — for user presets. Default can't be renamed or deleted.
* Then **Default** and your presets in alphabetical order (✓ = current).

A preset stores every control except the power switch (bypass). Until you use "Save as default", Default = the factory settings.
* **Folder:**
  * Windows `%APPDATA%\DIORAMAmp\Trom-A-Verb\`
  * macOS `~/Library/Application Support/DIORAMAmp/Trom-A-Verb/`
  * Linux `~/.config/DIORAMAmp/Trom-A-Verb/`
* **Files:** `Default.trompreset` and `Presets/<name>.trompreset` (plain XML). Presets saved in one instance appear in all others.
* **Other versions:** presets from older or newer versions load safely; controls a preset doesn't contain take their default value.

## MIDI

* **MIDI Learn:** right-click any knob, switch or option → **MIDI Learn**, then move a pedal or press a footswitch.
  * While learning, the control is outlined in orange. Right-click → **Forget MIDI** removes the mapping.
  * One CC or note drives one control: learning it on another control moves it.
* **Knobs** follow a CC over their full range.
  * **Input Level** is the exception: heel = silence (−inf), toe = 0 dB, never above 0 dB, with a volume-pedal taper (halfway ≈ −12 dB).
* **Switches and options** latch: each press (CC value ≥ 64, or a Note On) flips or steps to the next option; releases are ignored. Set the footswitch to momentary mode.
* **MIDI box:** shows the channel. Click it to choose the channel (Omni / 1–16) or clear all mappings.
* **Program Change** selects presets: 0 = Default; 1, 2, … = your presets in alphabetical order. The presets are also the plugin's program list in the host.
* **Scope:** mappings and the channel are global (all instances, projects and versions), stored in `MidiMap.xml` in the preset folder.
* **Routing:** the plugin needs to receive MIDI on its track. If the track's input is audio, send your controller to it from a MIDI track.

## How it's modelled

* **Nodal solver (DK method):** each block is a netlist of the schematic's R / C / L values, discretised with the trapezoidal rule. Nonlinear devices are solved every sample with Newton–Raphson, with line search.
  * Blocks: **F** = V1a → pads / gain → V2a → V2b → V3a → V3b cathode follower; **S** = tone stacks, masters, mixer, V5b, tremolo; **PA** = phase inverter, output tubes, transformer, speaker, NFB.
  * Every tube's grid, plate and cathode are in the same block.
  * F and S are joined by an exact port: S's input admittance is solved as a load inside F every sample.
* **Solver accuracy:**
  * The tolerance adapts to the signal, so idle noise is at machine precision.
  * A solve that doesn't converge on a hard pick restarts from the previous sample with damped steps.
* **Start-up:** a coarse-to-fine warm-up settles every state before audio starts, including supply filters and the inactive channel's tone stack.
* **Tube capacitances:** 12AX7 grid–plate and grid–cathode capacitances in every stage, so the Miller effect follows each stage's actual gain sample by sample.
  * A clipping stage loses its Miller capacitance and lets more top end through.
  * Output tubes: data-sheet capacitances (6L6GC, EL34).
* **Triodes:** Koren 12AX7 model with smooth grid conduction. Bias comes from the actual plate and cathode networks; the DC operating point is solved at start-up.
* **Mode switching:** the 25 LDR (LED / CdS) switches of the switching matrix are simulated with their on / off resistance and attack / release. So channel and mode changes cross-fade like the real amp; the truth table is in `docs/CIRCUIT_NOTES.md`.
* **Rear-panel switches** glide (0.25 s; the bias follows its supply's filter), so they don't pop.
* **Tone stacks:** both Mesa TMB networks (680 pF red / 500 pF orange treble caps, 47K slope, mid cap to the mid wiper).
  * Masters with the LDR 82K bypass.
  * Orange .003 roll-off, red preamp presence leg.
  * 3M3 / 100K mixer, 20 pF bright.
* **V3b cathode follower** with grid conduction into V3a's plate (the classic Mesa clipping stage).
* **Reverb:** V5a driver into a drive-transformer load, a 3-spring dispersive tank model, and V1b recovery.
  * Red / orange reverb pots with their 220K / 120K mixing resistors: red gets less reverb, as in the manual.
  * With both Reverb knobs at 0 for 8 s, the tank and its recovery tube stop being computed. The driver tube stays, since it loads the preamp. Turned up again, the springs start empty.
* **Tremolo:** 555 astable (Speed pot), LED + 100 µF smoothing, CdS LDR shunting V6b's grid through 0.1 µF.
* **Power amp:** the whole loop is solved simultaneously, with no delay in the feedback path.
  * Long-tail phase inverter (82K / 100K loads, 120 pF, 75 pF, 470 / 10K / 4K7 tail).
  * .047 / 220K coupling with grid conduction (bias shift, blocking).
  * 4 × Koren 6L6GC or EL34 with finite plate resistance from the data sheets, fixed bias (−51 V / −39 V per the bias switch), screen current and 1K screen resistors.
  * Negative feedback from the 8 Ω tap per mode (47K ∥ 47K / 47K / none), with the presence network on the feedback node.
* **Output transformer** (Mesa's data isn't published, so these are typical 100 W push-pull values):
  * Primary DCR 80 Ω; leakage 6 + 6 mH; primary and interwinding capacitance 500 pF, plus the tubes' plate capacitance.
  * Secondary self-capacitance ≈ 2.5 nF; secondary DCR 0.15 Ω.
  * Winding AC loss; saturating core with core loss.
  * Small-signal response into 8 Ω (no NFB): −0.7 dB at 10 kHz, −2.1 dB at 20 kHz, −3.4 dB at 30 kHz.
* **Speaker loads:** closed-box electrical analogue Re–Le–(L2 ∥ R2)–(Res ∥ Lces ∥ Ces).
  * Celestion publishes only fs = 75 Hz and Re for the Vintage 30. So Bl, Mms and Sd come from a measured V30-type driver, with Bl scaled to the V30's Re and the suspension set to fs = 75 Hz.
  * Box volumes come from the cabinets' dimensions.
  * **V30 4x12** (four 8 Ω V30s, series-parallel): peak 37.8 Ω at 114 Hz, minimum 7.7 Ω at 430 Hz, 24.5 Ω at 5 kHz.
  * **V30 2x12** (two 16 Ω V30s in parallel): peak 35.8 Ω at 111 Hz, minimum 6.8 Ω at 440 Hz, 21.6 Ω at 5 kHz.
* **Power supply:** rectifier sag (5U4 vs silicon), Spongy / Bold mains tap, the B+ chain A → B → C → D → E with the schematic's RC decoupling. The bias supply scales with the mains tap.

**Measured** with the included tests:
* **Clipped power into 8 Ω** at stock sag: 65 W (6L6, 5U4), 103 W (6L6, silicon), 71 W (EL34, 5U4), 112 W (EL34, silicon).
* **Negative feedback:** 9.6 dB Orange Clean, 7.2 dB Red Blues, 5.3 dB Orange Vintage High Gain, 0 dB Modern High Gain.
* **DC operating points:** within 2.5 % of the schematic.
* **Stability:** stable in all 24 mode / tube / load combinations, at 1×, 2× and 4× oversampling.

### Interpretation notes

Where the scan is ambiguous, choices are marked `// SCHEMATIC:` in `Source/dsp/TremAmp.h`. Examples: the V6a plate resistor drawn "90K" → 100K; the orange gain bright caps .001 + 680 pF; the reverb driver's 15K dropping resistor, which reproduces the 425 V plate.

Not modelled:
* the FX loop (no external effects in a plugin);
* channel cloning;
* the tube rectifier's heater dynamics;
* hum.

## Building

Requires CMake ≥ 3.22 and a C++17 compiler. JUCE 8 is fetched automatically (or place it in `./JUCE`).

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target TromAVerb_VST3
```

The `.vst3` bundle ends up in `build/TromAVerb_artefacts/Release/VST3/`.

**Processor:** built for AVX2 / FMA: an Intel processor from 2013 (Haswell) or later, or any AMD Ryzen. For older processors, build with `-DTROM_AVX2=OFF`. macOS builds don't use it.

**GitHub:** push this folder to a GitHub repo. `.github/workflows/build.yml` builds Windows x64, macOS universal and Linux VST3s and attaches them as downloadable artifacts (Actions tab).

**Install:**
* Windows `C:\Program Files\Common Files\VST3\`
* macOS `~/Library/Audio/Plug-Ins/VST3/` (unsigned build: `xattr -dr com.apple.quarantine "~/Library/Audio/Plug-Ins/VST3/Trom-A-Verb.vst3"`)
* Linux `~/.vst3/`

Then rescan plugins in your host.

## Tests

`trom_tests` (built alongside) prints:
* input calibration;
* DC operating points vs the schematic;
* gains, NFB and maximum power;
* Sag behaviour;
* preamp HF response;
* block-coupling error;
* power-amp / OT response;
* speaker impedance curves;
* stability matrices;
* CPU use.
