# Trem-O-Verb (RR-1E) — circuit notes used for the model

All values from the Mesa/Boogie schematic set (RR-1E preamp, TOVPRE2 FX/reverb,
power amp, power supplies, switching matrix pts 1 & 2).

## Mode truth table (LDRs lit), Channel Cloning = NORMAL

| LDR | function                     | Or Clean | Or Vintage HG | Red Blues | Red Modern HG |
|-----|------------------------------|:--:|:--:|:--:|:--:|
| 1   | Red gain pot feed            |    |    | x | x |
| 2   | Orange gain pot feed         | x  | x  |   |   |
| 3a/3b | V1a / V2a cathode bypass   |    | x  |   | x |
| 4   | V1a output pad (.002‖680K)   |    | x  |   | x |
| 5   | V1a output pad (red bus)     |    |    | x | x |
| 6/7 | Red / Orange reverb pot      | 7  | 7  | 6 | 6 |
| 8/9 | Red / Orange → V2a grid      | 9  | 9  | 8 | 8 |
| 10  | Orange .003 treble roll-off (vintage voicing) | x | x | | |
| 11/12 | Red / Orange tone stack    | 12 | 12 | 11 | 11 |
| 13  | V3a cathode bypass           |    | x  |   | x |
| 17/18 | Red / Orange master        | 18 | 18 | 17 | 17 |
| 19  | Orange master 82K bypass     | x  |    |   |   |
| 20  | Red master 82K bypass        |    |    | x |   |
| 21  | Tremolo (V6b grid shunt)     | trem | trem | trem | trem |
| 22  | NFB (vintage voicing)        | x  | x  |   |   |
| 23  | NFB (clean / blues)          | x  |    | x |   |
| 24  | 2nd 47K NFB resistor         | x  |    | x |   |
| 25  | 20 pF V5b grid bright        | x  |    |   |   |
| RY-PRSNC (4N33) | presence relay   | off | off | ON | off |

Consequences:
* NFB: 47K‖47K (Clean, Blues), 47K (Vintage HG), none (Modern HG).
* Presence: Orange modes & Blues = power-amp presence (shunt on the NFB
  injection node via .1 µF + 25KL (orange) / 100KA (red) rheostat).
  Modern HG = pre-amp presence (22K + .003 + 100KA rheostat from the red
  treble wiper to ground); in Blues that .003/22K leg is grounded (fixed roll-off).

## Stage table (nominal schematic voltages)
| stage | B+ node | Ra | Rk / bypass | Vp | Vk |
|---|---|---|---|---|---|
| V1a | E 380 | 220K | 1K8, 1µ+47K (LDR3a shorts 47K) | 195 | 2 |
| V2a | D 406 | 100K | 1K8, 1µ+47K (LDR3b) | 280 | 2 |
| V2b | D 406 | 100K‖.001 | 39K unbypassed | 390 | 5 |
| V3a | C 422 | 220K | 1K8, 1µ+47K (LDR13) | 215 | 1 |
| V3b CF | C 422 | — | 100K | 422 | 220 |
| V5b mixer | C 422 | 120K | 2K2‖15µ | 290 | 2 |
| V5a rev drive | B 454 | 15K + xfmr | 2K2‖3.3µ, .001 p–k | 425 | 4 |
| V1b rev recovery | E 380 | 100K | 1K5 unbypassed | 250 | 2 |
| V6a/b LTP PI | C 422 | 100K‖120p / 82K‖120p | 470 + 10K + 4K7 tail | 280 | 48 |
| 4× 6L6/EL34 | A 460 / screens B 455 via 1K | OT 2K Ω a-a | fixed bias −51 V (6L6) / −39 V (EL34) | | |

Interpretation choices where the scan is ambiguous are marked `// SCHEMATIC:` in the source.
