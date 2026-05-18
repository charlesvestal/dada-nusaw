# dada-nusaw — GrooveBoxRack Voice Design

**Date:** 2026-05-18
**Status:** Validated, pre-implementation
**Source synth:** `~/github/schwung-parent/schwung-nusaw` (Move Anything plugin)
**Target:** GrooveBoxRack `synth`-type Machine in `dadamachines/ctag-tbd`
**Fork:** `charlesvestal/dada-nusaw`, branch `feature/nusaw` off `upstream/staging`

## Goal

Port NuSaw — a polyphonic detuned multi-saw synth with sine sub, SVF
resonant lowpass, and dual ADSR envelopes — into the TBD-16 platform as
a GrooveBoxRack rack voice that fits on one synth track.

## Scope decisions

| Decision | Choice | Notes |
|---|---|---|
| Integration model | GrooveBoxRack Machine (`type: synth`) | Not a standalone `ctagSoundProcessor`; not a drum |
| Track | `8` (CH09, first synth track) | User-changeable in descriptor; 8–14 are synth tracks |
| Polyphony | 4 voices | NuSaw had 8; 4 is the realistic ESP32-P4 budget |
| Voice stealing | Oldest-finished, else oldest-playing | Same policy as NuSaw |
| Output | Stereo (`out_stereo[BUF_SZ*2]`) | Preserves NuSaw's pan-spread character |
| Saw count | `{3, 5, 7, 9}` selectable | NuSaw was 3–25; narrower keeps CPU sane |
| Insert FX | **Dropped** — no chorus, no delay | Rack provides shared FX bus separately |
| Pitch bend | **Dropped** | Rack MIDI model doesn't expose it |
| Per-track volume | **Dropped** | Channel mixer owns track gain |
| Preset bank (27) | **Dropped** | Rack stores its own snapshots (`mp-GrooveBoxRack.json`) |

## Files

### Hand-authored (3 files)

```
generators/rack-nusaw.json                         # descriptor (single source of truth)
components/ctagSoundProcessor/rack/RackNusaw.hpp   # public interface
components/ctagSoundProcessor/rack/RackNusaw.cpp   # engine (NuSaw DSP port)
```

### Auto-edited by `node generators/rackgen.js rack-nusaw.json -i`

```
sdcard_image/factory/synthdefinitions.json
sdcard_image/factory/plugins/mui-GrooveBoxRack.json
sdcard_image/factory/plugins/mp-GrooveBoxRack.json
components/ctagSoundProcessor/ctagSoundProcessorGrooveBoxRack.hpp
components/ctagSoundProcessor/ctagSoundProcessorGrooveBoxRack.cpp
```

## Parameter map — 18 params, CCs 8–25

| # | id       | Name       | CC | def | Engine mapping                          |
|---|----------|------------|----|-----|-----------------------------------------|
| 1 | detune   | Detune     | 8  | 32  | 0..1 → piecewise-linear detune curve    |
| 2 | spread   | Spread     | 9  | 80  | 0..1 → stereo pan width of pairs        |
| 3 | saws     | Saws       | 10 | 48  | quantize → {3, 5, 7, 9}                 |
| 4 | sub_lvl  | Sub        | 11 | 32  | 0..1 → sub gain                         |
| 5 | sub_oct  | Sub Oct    | 12 | 64  | quantize → {-2, -1, 0}                  |
| 6 | cutoff   | Cutoff     | 13 | 96  | exp → 20 Hz..18 kHz                     |
| 7 | reso     | Reso       | 14 | 32  | 0..1 → Q                                |
| 8 | f_amt    | Env→Filt   | 15 | 64  | bipolar −1..+1 around 64                |
| 9 | attack   | A          | 16 | 0   | exp → 0.5 ms..5 s                       |
| 10| decay    | D          | 17 | 32  | exp → 0.5 ms..5 s                       |
| 11| sustain  | S          | 18 | 96  | 0..1                                    |
| 12| release  | R          | 19 | 32  | exp → 0.5 ms..8 s                       |
| 13| f_a      | F.A        | 20 | 0   | exp → 0.5 ms..5 s                       |
| 14| f_d      | F.D        | 21 | 48  | exp → 0.5 ms..5 s                       |
| 15| f_s      | F.S        | 22 | 24  | 0..1                                    |
| 16| f_r      | F.R        | 23 | 32  | exp → 0.5 ms..8 s                       |
| 17| vel      | Vel        | 24 | 64  | 0..1 → vel→amp scaling                  |
| 18| octave   | Octave     | 25 | 64  | quantize → {-3..+3} semitones·12        |

Hardcoded (not user-exposed): analog drift amount, PolyBLEP corner, RMS
normalization curve, DC-blocker coefficients.

## DSP architecture

### Per-voice (`NusawVoice`, 4 instances inside `RackNusaw`)

```cpp
struct NusawVoice {
    // oscillator bank — up to 9 PolyBLEP saws (1 center + 4 pairs)
    float saw_phase_[9];
    float drift_[9];           // slow random-walk pitch drift
    float pan_L_[9], pan_R_[9]; // constant-power pan per saw

    // sub
    float sub_phase_;

    // envelopes (sample-accurate ADSR)
    Adsr amp_env_, filt_env_;

    // filter (TPT/SVF) — stereo-paired to preserve pan-spread
    Svf2 filter_L_, filter_R_;

    // note state
    int      note_;       // 0..127, -1 = idle
    float    vel_norm_;   // 0..1
    uint32_t age_ticks_;  // for voice stealing
};
```

### Per-sample inner loop

1. `freq_hz = midi_to_hz(note + octave_semis) * (1 + drift[i] * drift_amt)`
2. Run PolyBLEP saw for each enabled oscillator; mix with triangular-number
   detune spacing (1 : 3 : 6 : 10).
3. Stereo-pan each saw with `pan_L/R[i]`, accumulate into `voice_L`, `voice_R`.
4. Add sub: `sin(2π · sub_phase) · sub_lvl`; `sub_oct` shifts freq by ÷4, ÷2, ×1.
5. RMS-normalize across active saw count (consistent loudness across `saws`).
6. SVF LP per channel with `cutoff_hz · (1 + f_amt · filt_env)`, `Q = f(reso)`.
7. Multiply by `amp_env · vel_norm`.

### Rack-level (`RackNusaw::Process`)

1. Zero `out_stereo[BUF_SZ*2]`.
2. For each of 4 voices: if active, render `BUF_SZ` samples and sum into output.
3. DC-blocking HPF on the summed stereo bus (post-mix).
4. No master gain — channel mixer handles it.

### Voice allocation

- `noteOn(n, v)`: pick voice with oldest finished release; else oldest-playing
  (steal). Retrigger envs, set `note_ = n`, reset `age_ticks_`.
- `noteOff(n, v)`: find voice with matching `note_`, release env.
- `age_ticks_` increments per `Process()` call.

## What stays vs goes from NuSaw

**Verbatim port:** PolyBLEP saw, triangular detune spacing, drift random-walk,
SVF coefficients, ADSR curves, RMS normalization, constant-power pan law.

**Cut:** MIDI-level dispatch (rack delivers note events directly), pitch bend,
8th voice, chorus, ping-pong delay, per-track volume, 27-preset bank.

## Workflow

```bash
# already done
git checkout -b feature/nusaw upstream/staging

# next
cd simulator/build && make -j

# then write rack-nusaw.json, RackNusaw.hpp, RackNusaw.cpp
node generators/rackgen.js rack-nusaw.json -i
cd simulator/build && make -j
./rack-lint
./tbd-sim   # WebUI http://localhost:8080, /ctrl page → CH09 → play
```

## Constraints

- **No PR to upstream until tested locally in the simulator.** The user
  validates audio in the WebUI before any `gh pr create` step.
- Code style: C++20, follow existing patterns in adjacent files.
- License: GPL-3.0-only (firmware/components are GPL); CLA sign on first PR.

## Out of scope (v1)

- 27 factory presets — users save rack-level snapshots
- Chorus, ping-pong delay
- Pitch bend, mod-wheel routing
- 8 voices (revisit after P4 profiling)
- Saw count 11–25 (revisit after P4 profiling)
