# dada-nusaw Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Port NuSaw (4-voice stereo multi-saw poly synth) into `dadamachines/ctag-tbd` as a `GrooveBoxRack` synth-type rack voice on track 8 (CH09), shippable as a PR to upstream `staging`.

**Architecture:** One `RackNusaw` class containing a fixed array of 4 `NusawVoice` structs. Each voice runs an N-saw PolyBLEP bank + sine sub + stereo-paired SVF/TPT lowpass + dual ADSR. The class writes summed stereo into `nusaw_out_stereo[BUF_SZ*2]`. Wire-up is driven by a single descriptor `rack-nusaw.json` + `rackgen.js -i`; one manual patch is needed because `rackgen.js` only emits mono dispatch.

**Tech Stack:** C++20, ESP-IDF v5.5.3 (runtime), `cmake` + `make` (simulator on macOS), Node.js (`rackgen.js`), `gh` CLI for PRs.

**Reference files (already inspected):**
- `generators/RackTemplateSynth.hpp/.cpp` — mono skeleton
- `components/ctagSoundProcessor/rack/RackPolyPad.hpp` — stereo + poly precedent
- `components/ctagSoundProcessor/helpers/ctagADSREnv.hpp` — ADSR helper
- `components/ctagSoundProcessor/ctagSoundProcessorGrooveBoxRack.cpp` lines 747, 793 — stereo dispatch pattern
- `~/github/schwung-parent/schwung-nusaw/src/dsp/nusaw_engine.{h,cpp}` — source DSP to port
- `docs/plans/2026-05-18-dada-nusaw-rack-voice-design.md` — validated design (param map, voice model)

**Test loop (every task):**
```bash
cd simulator/build && make -j      # rebuild
./rack-lint                         # registry ↔ synthdefinitions
./load-test --machine nusaw         # load + init check
./tbd-sim                           # WebUI audition at localhost:8080
```

**Constraint:** No PR to `upstream/staging` until Task 15's audition passes.

---

## Task 1: Write `rack-nusaw.json` descriptor

**Files:**
- Create: `generators/rack-nusaw.json`

**Step 1: Write the descriptor**

```json
{
  "id": "nusaw",
  "className": "RackNusaw",
  "name": "NuSaw",
  "type": "synth",
  "track": 8,
  "params": [
    { "id": "detune",  "name": "Detune",   "ctrl":  8, "def": 32 },
    { "id": "spread",  "name": "Spread",   "ctrl":  9, "def": 80 },
    { "id": "saws",    "name": "Saws",     "ctrl": 10, "def": 48 },
    { "id": "sub_lvl", "name": "Sub",      "ctrl": 11, "def": 32 },
    { "id": "sub_oct", "name": "Sub Oct",  "ctrl": 12, "def": 64 },
    { "id": "cutoff",  "name": "Cutoff",   "ctrl": 13, "def": 96 },
    { "id": "reso",    "name": "Reso",     "ctrl": 14, "def": 32 },
    { "id": "f_amt",   "name": "Env→Filt", "ctrl": 15, "def": 64 },
    { "id": "attack",  "name": "A",        "ctrl": 16, "def":  0 },
    { "id": "decay",   "name": "D",        "ctrl": 17, "def": 32 },
    { "id": "sustain", "name": "S",        "ctrl": 18, "def": 96 },
    { "id": "release", "name": "R",        "ctrl": 19, "def": 32 },
    { "id": "f_a",     "name": "F.A",      "ctrl": 20, "def":  0 },
    { "id": "f_d",     "name": "F.D",      "ctrl": 21, "def": 48 },
    { "id": "f_s",     "name": "F.S",      "ctrl": 22, "def": 24 },
    { "id": "f_r",     "name": "F.R",      "ctrl": 23, "def": 32 },
    { "id": "vel",     "name": "Vel",      "ctrl": 24, "def": 64 },
    { "id": "octave",  "name": "Octave",   "ctrl": 25, "def": 64 }
  ]
}
```

**Step 2: Validate JSON syntax**

Run: `node -e "JSON.parse(require('fs').readFileSync('generators/rack-nusaw.json'))" && echo OK`
Expected: `OK`

**Step 3: Commit**

```bash
git add generators/rack-nusaw.json
git commit -m "feat(nusaw): descriptor for rack voice"
```

---

## Task 2: Generate scaffolding with `rackgen.js -i`

**Files:**
- Modify (auto): `sdcard_image/factory/synthdefinitions.json`
- Modify (auto): `sdcard_image/factory/plugins/mui-GrooveBoxRack.json`
- Modify (auto): `sdcard_image/factory/plugins/mp-GrooveBoxRack.json`
- Modify (auto): `components/ctagSoundProcessor/ctagSoundProcessorGrooveBoxRack.{hpp,cpp}`
- Create (auto): `components/ctagSoundProcessor/rack/RackNusaw.{hpp,cpp}`

**Step 1: Dry-run preview (no `-i`)**

Run: `node generators/rackgen.js generators/rack-nusaw.json | head -60`
Expected: prints rendered files / diff blocks for 5 files. **Stop here if it errors** — fix descriptor first.

**Step 2: Apply in-place edits**

Run: `node generators/rackgen.js generators/rack-nusaw.json -i`
Expected: checkmark output for each edited file.

**Step 3: Verify `rack-lint` passes**

Run: `cd simulator/build && make -j && ./rack-lint`
Expected: exit 0, "registry OK" (or equivalent — see existing output for the exact string).

**Step 4: Verify `load-test` loads the new machine**

Run: `./load-test --machine nusaw 2>&1 | tail -20`
Expected: exit 0; line confirming `RackNusaw` constructed.

**Step 5: Commit**

```bash
git add -A
git commit -m "feat(nusaw): generate rack scaffolding"
```

---

## Task 3: Patch generated dispatch from mono → stereo

**Why:** `rackgen.js` emits only `mixRenderOutputMono(...out, ...)` (per `generators/rackgen.js:159`). NuSaw needs stereo. Apply the same pattern PolyPad uses: rename the output buffer to `nusaw_out_stereo[BUF_SZ*2]` and switch the dispatcher call.

**Files:**
- Modify: `components/ctagSoundProcessor/rack/RackNusaw.hpp` (rename `out` → `nusaw_out_stereo`, size `BUF_SZ * 2`)
- Modify: `components/ctagSoundProcessor/rack/RackNusaw.cpp` (update fills/writes)
- Modify: `components/ctagSoundProcessor/ctagSoundProcessorGrooveBoxRack.cpp` (one line: `mixRenderOutputMono(ch9_nusaw.out, ...)` → `mixRenderOutputStereo(ch9_nusaw.nusaw_out_stereo, ...)`)

**Step 1: Patch the header**

In `RackNusaw.hpp`, change:
```cpp
float out[BUF_SZ];
```
to:
```cpp
float nusaw_out_stereo[BUF_SZ * 2];
```

**Step 2: Patch the cpp dispatch line**

In `ctagSoundProcessorGrooveBoxRack.cpp`, find the line referencing `ch9_nusaw.out` (search: `mixRenderOutputMono(ch9_nusaw`) and rewrite it to:
```cpp
mixRenderOutputStereo(ch9_nusaw.nusaw_out_stereo, ch9.level, ch9.pan, ch9.send1, ch9.send2);
```

**Step 3: Make Process() write silence into stereo buffer**

In `RackNusaw.cpp::Process`, replace `std::fill_n(out, BUF_SZ, 0.f);` with `std::fill_n(nusaw_out_stereo, BUF_SZ * 2, 0.f);`.

**Step 4: Build clean**

Run: `cd simulator/build && make -j 2>&1 | tail -30`
Expected: exit 0, no warnings about undefined `out`.

**Step 5: Confirm silence renders**

Run: `./load-test --machine nusaw`
Expected: loads, processes, exits 0.

**Step 6: Commit**

```bash
git add components/ctagSoundProcessor/rack/RackNusaw.{hpp,cpp} \
        components/ctagSoundProcessor/ctagSoundProcessorGrooveBoxRack.cpp
git commit -m "feat(nusaw): switch dispatch to stereo output buffer"
```

---

## Task 4: Single naive saw + amp env (audible signal)

**Goal:** Get *something* audible per note before any voice/saw bank infrastructure. One saw, one voice, mono written to both L/R, naive (no PolyBLEP, no detune).

**Files:**
- Modify: `components/ctagSoundProcessor/rack/RackNusaw.hpp` (private members)
- Modify: `components/ctagSoundProcessor/rack/RackNusaw.cpp` (Process / noteOn / noteOff)

**Step 1: Add minimum state to header**

Inside `class RackNusaw { ... private:` add (alongside the auto-generated atomic params):

```cpp
// note state (single voice for now)
int      note_   {-1};
float    vel_    {0.f};
float    phase_  {0.f};
CTAG::SP::HELPERS::ctagADSREnv amp_env_;
```

Add include at top:
```cpp
#include "helpers/ctagADSREnv.hpp"
```

**Step 2: Hook noteOn / noteOff**

```cpp
void RackNusaw::noteOn(uint8_t note, uint8_t velocity) {
    note_  = note;
    vel_   = velocity / 127.f;
    phase_ = 0.f;
    amp_env_.Gate(true);
}

void RackNusaw::noteOff(uint8_t note, uint8_t velocity) {
    if (note == note_) amp_env_.Gate(false);
}
```

**Step 3: Implement Process() — naive saw + env**

```cpp
void RackNusaw::Process(const GrooveBoxRackProcessData &data) {
    if (!this->enabled) return;
    std::fill_n(nusaw_out_stereo, BUF_SZ * 2, 0.f);
    if (note_ < 0) return;

    MK_FLT_PAR_ABS_NOCV(fA, attack,  4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fD, decay,   4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fS, sustain, 4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fR, release, 4095.f, 1.f)
    amp_env_.SetAttack(0.001f + fA * 4.999f);
    amp_env_.SetDecay (0.001f + fD * 4.999f);
    amp_env_.SetSustain(fS);
    amp_env_.SetRelease(0.001f + fR * 7.999f);

    const float freq = 440.f * std::pow(2.f, (note_ - 69) / 12.f);
    const float dphase = freq / 44100.f;

    for (int i = 0; i < BUF_SZ; i++) {
        // naive saw in [-1, 1)
        float saw = 2.f * phase_ - 1.f;
        phase_ += dphase;
        if (phase_ >= 1.f) phase_ -= 1.f;

        const float s = saw * amp_env_.Process() * vel_ * 0.3f;
        nusaw_out_stereo[i * 2 + 0] = s;
        nusaw_out_stereo[i * 2 + 1] = s;
    }
}
```

**Step 4: Build**

Run: `cd simulator/build && make -j 2>&1 | tail -20`
Expected: exit 0.

**Step 5: Audition**

Run: `./tbd-sim --output`
Browser: `http://localhost:8080/ctrl` → GrooveBoxRack tab → CH09 → click pads or use WebMIDI to send a note on channel for track 8.
Expected: hear a saw at the played pitch, envelope follows note-on/off. **No clicks, no NaN, no silence.**

**Step 6: Commit**

```bash
git add components/ctagSoundProcessor/rack/RackNusaw.{hpp,cpp}
git commit -m "feat(nusaw): naive saw + amp env, single voice"
```

---

## Task 5: Extract `NusawVoice` struct (refactor only, still 1 active voice)

**Files:**
- Modify: `RackNusaw.hpp` (add struct, replace inline state members)
- Modify: `RackNusaw.cpp` (delegate Process/noteOn/noteOff to voice)

**Step 1: Add struct above class in header**

```cpp
struct NusawVoice {
    int      note   {-1};
    float    vel    {0.f};
    bool     gate   {false};
    uint32_t age    {0};
    float    saw_phase[9] {0};   // up to 9 saws; we only use [0] this task
    float    sub_phase {0.f};
    CTAG::SP::HELPERS::ctagADSREnv amp_env;
    CTAG::SP::HELPERS::ctagADSREnv filt_env;
};
```

**Step 2: Replace single-voice members in `RackNusaw` with `array<NusawVoice, 4> voices_`**

```cpp
#include <array>
// ...
std::array<NusawVoice, 4> voices_;
```

Remove `note_`, `vel_`, `phase_`, `amp_env_` (now in voice).

**Step 3: Add helpers**

```cpp
private:
    int findVoiceForNote(int note) const; // returns index or -1
    int allocateVoice();                  // oldest-finished, then oldest-playing
```

For Task 5, implement them but only use `voices_[0]`. Real voice allocation comes in Task 10.

**Step 4: Rewrite noteOn / noteOff to delegate to a chosen voice**

```cpp
void RackNusaw::noteOn(uint8_t note, uint8_t velocity) {
    int idx = 0;  // Task 10 will use allocateVoice()
    auto &v = voices_[idx];
    v.note = note; v.vel = velocity / 127.f; v.gate = true; v.age = 0;
    v.saw_phase[0] = 0.f;
    v.amp_env.Gate(true);
}

void RackNusaw::noteOff(uint8_t note, uint8_t velocity) {
    for (auto &v : voices_) if (v.note == note) { v.gate = false; v.amp_env.Gate(false); }
}
```

**Step 5: Rewrite Process() — loop voices, write same stereo silence then accumulate**

(See Task 4's Process body — same DSP, just pulled from `voices_[0]`.)

**Step 6: Build + audition + commit**

```bash
cd simulator/build && make -j && ./load-test --machine nusaw && ./tbd-sim --output
```

Expected: identical sound to Task 4 (you're refactoring, not changing behavior). Confirm by playing a note.

```bash
git add components/ctagSoundProcessor/rack/RackNusaw.{hpp,cpp}
git commit -m "refactor(nusaw): extract NusawVoice struct"
```

---

## Task 6: Multi-saw bank with PolyBLEP + triangular detune

**Files:**
- Modify: `RackNusaw.cpp` (Process inner loop)
- Modify: `RackNusaw.hpp` (add `polyBlepSaw(...)` static helper, decoded saw count)

**Source to port:** `nusaw_engine.cpp` lines that implement the PolyBLEP saw + triangular detune ratios (look for `polyBlep` / `detune_ratios` in `~/github/schwung-parent/schwung-nusaw/src/dsp/nusaw_engine.cpp`).

**Step 1: Add PolyBLEP saw helper to header (private static)**

```cpp
static inline float polyBlepSaw(float &phase, float dphase) {
    float t = phase;
    float naive = 2.f * t - 1.f;
    // PolyBLEP correction at discontinuity
    if (t < dphase) {
        float u = t / dphase;
        naive -= (u + u - u * u - 1.f);
    } else if (t > 1.f - dphase) {
        float u = (t - 1.f) / dphase;
        naive -= (u * u + u + u + 1.f);
    }
    phase += dphase;
    if (phase >= 1.f) phase -= 1.f;
    return naive;
}
```

**Step 2: Decode `saws` CC to {3, 5, 7, 9}**

In Process:
```cpp
MK_FLT_PAR_ABS_NOCV(fSaws, saws, 4095.f, 1.f)
const int saw_count = ({ int q = int(fSaws * 4.f); q = std::clamp(q, 0, 3); int n[4] = {3,5,7,9}; n[q]; });
const int pairs = (saw_count - 1) / 2;  // 1, 2, 3, 4
```

**Step 3: Compute detune ratios (triangular: 1, 3, 6, 10)**

```cpp
MK_FLT_PAR_ABS_NOCV(fDetune, detune, 4095.f, 1.f)
const float detune_cents_max = 30.f;   // adjust to taste vs NuSaw source
const float tri[4] = {1.f, 3.f, 6.f, 10.f};
float ratios_up[4], ratios_dn[4];
for (int p = 0; p < pairs; p++) {
    const float cents = fDetune * detune_cents_max * tri[p];
    ratios_up[p] = std::pow(2.f, cents / 1200.f);
    ratios_dn[p] = std::pow(2.f,-cents / 1200.f);
}
```

**Step 4: Render the bank into `voice_L = voice_R = mix` (still mono pan; stereo in Task 8)**

```cpp
const float f0 = 440.f * std::pow(2.f, (v.note - 69) / 12.f);
for (int i = 0; i < BUF_SZ; i++) {
    float mix = polyBlepSaw(v.saw_phase[0], f0 / 44100.f);  // center
    for (int p = 0; p < pairs; p++) {
        mix += polyBlepSaw(v.saw_phase[1 + 2*p],     f0 * ratios_up[p] / 44100.f);
        mix += polyBlepSaw(v.saw_phase[2 + 2*p],     f0 * ratios_dn[p] / 44100.f);
    }
    mix /= float(saw_count);  // crude normalization; replaced in Task 12
    float env = v.amp_env.Process() * v.vel * 0.6f;
    nusaw_out_stereo[i*2+0] += mix * env;
    nusaw_out_stereo[i*2+1] += mix * env;
}
```

**Step 5: Build + audition**

```bash
cd simulator/build && make -j && ./tbd-sim --output
```

Audition checklist:
- `saws = 0` (CC) → thin single saw, no detune shimmer.
- `saws = 64` (mid) → 5 or 7 saws, super-saw character.
- `saws = 127` → 9 saws, thick.
- `detune` sweep → audibly widens.
- No aliasing artifacts at high notes (PolyBLEP).

**Step 6: Commit**

```bash
git commit -am "feat(nusaw): N-saw bank with PolyBLEP and triangular detune"
```

---

## Task 7: Sub oscillator + sub_oct enum

**Files:**
- Modify: `RackNusaw.cpp` (Process inner loop)

**Step 1: Decode `sub_oct` to {-2, -1, 0}**

```cpp
MK_FLT_PAR_ABS_NOCV(fSubOct, sub_oct, 4095.f, 1.f)
const int sub_oct_idx = std::clamp(int(fSubOct * 3.f), 0, 2);  // 0,1,2 → -2,-1,0
const float sub_oct_mul[3] = {0.25f, 0.5f, 1.f};
MK_FLT_PAR_ABS_NOCV(fSubLvl, sub_lvl, 4095.f, 1.f)
```

**Step 2: Render sub in the per-sample loop (before mix accumulation)**

```cpp
const float sub_dphase = (f0 * sub_oct_mul[sub_oct_idx]) / 44100.f;
// inside loop:
v.sub_phase += sub_dphase;
if (v.sub_phase >= 1.f) v.sub_phase -= 1.f;
float sub = std::sin(2.f * M_PI * v.sub_phase) * fSubLvl;
mix += sub;
```

**Step 3: Build + audition**

Audition: `sub_lvl` sweep should add audible low fundamental; `sub_oct` switch should drop pitch by 1 or 2 octaves.

**Step 4: Commit**

```bash
git commit -am "feat(nusaw): sub oscillator with octave selector"
```

---

## Task 8: Stereo pan-spread per saw (constant-power)

**Files:**
- Modify: `RackNusaw.hpp` (per-voice `pan_L_[9]`, `pan_R_[9]`)
- Modify: `RackNusaw.cpp` (compute pans on noteOn/saw-count change; apply per saw)

**Source to port:** NuSaw's constant-power pan law for detuned pairs (look for `pan_L`/`cosf`/`sinf` in `nusaw_engine.cpp`).

**Step 1: Add pan tables to `NusawVoice`**

```cpp
float pan_L[9] {0}, pan_R[9] {0};
```

**Step 2: Compute pans each Process() (cheap; depends on spread and saw_count)**

```cpp
MK_FLT_PAR_ABS_NOCV(fSpread, spread, 4095.f, 1.f)
auto setPan = [](float p, float &L, float &R) {
    const float a = (p + 1.f) * 0.25f * float(M_PI);  // p in [-1,1]
    L = std::cos(a); R = std::sin(a);
};
setPan(0.f, v.pan_L[0], v.pan_R[0]);  // center saw
for (int p = 0; p < pairs; p++) {
    const float pos = fSpread * (float(p + 1) / float(pairs));
    setPan(+pos, v.pan_L[1 + 2*p], v.pan_R[1 + 2*p]);
    setPan(-pos, v.pan_L[2 + 2*p], v.pan_R[2 + 2*p]);
}
```

**Step 3: Apply per-saw pan in the render loop**

Replace the "mix += polyBlepSaw(...)" accumulation with two-channel accumulation:

```cpp
float L = 0.f, R = 0.f;
auto add = [&](int k, float s) { L += s * v.pan_L[k]; R += s * v.pan_R[k]; };
add(0, polyBlepSaw(v.saw_phase[0], f0 / 44100.f));
for (int p = 0; p < pairs; p++) {
    add(1+2*p, polyBlepSaw(v.saw_phase[1+2*p], f0 * ratios_up[p] / 44100.f));
    add(2+2*p, polyBlepSaw(v.saw_phase[2+2*p], f0 * ratios_dn[p] / 44100.f));
}
L /= float(saw_count); R /= float(saw_count);
// sub goes to both (centered):
L += sub; R += sub;
// envelope:
float env = v.amp_env.Process() * v.vel * 0.6f;
nusaw_out_stereo[i*2+0] += L * env;
nusaw_out_stereo[i*2+1] += R * env;
```

**Step 4: Build + audition**

- `spread = 0` → pan tight, mono-ish.
- `spread = 127` → wide stereo image with detune.
- Sum L+R should match Task 7's mono output ± constant gain.

**Step 5: Commit**

```bash
git commit -am "feat(nusaw): stereo pan-spread per saw with constant-power law"
```

---

## Task 9: SVF/TPT lowpass + filter ADSR + env→filter routing

**Files:**
- Modify: `RackNusaw.hpp` (per-voice SVF state `Svf2 filter_L_, filter_R_`)
- Modify: `RackNusaw.cpp` (Process)

**Source to port:** NuSaw's TPT/SVF coefficients + state-variable filter step (search `tpt`/`svf` in `nusaw_engine.cpp`).

**Step 1: Add an inline `Svf2` helper struct in `RackNusaw.hpp`**

(Port the smallest possible SVF — two integrators, LP output. Coefficients recomputed per block on cutoff change.)

```cpp
struct Svf2 {
    float ic1eq{0}, ic2eq{0};
    void reset() { ic1eq = ic2eq = 0.f; }
    // step: g = tan(pi*fc/fs), k = 1/Q
    float lp(float x, float g, float k) {
        float a1 = 1.f / (1.f + g*(g + k));
        float v3 = x - ic2eq;
        float v1 = a1 * (ic1eq + g*v3);
        float v2 = ic2eq + g*v1;
        ic1eq = 2.f*v1 - ic1eq;
        ic2eq = 2.f*v2 - ic2eq;
        return v2;
    }
};
```

**Step 2: Wire ADSR and `f_amt` (bipolar)**

```cpp
MK_FLT_PAR_ABS_NOCV(fCut, cutoff, 4095.f, 1.f)
MK_FLT_PAR_ABS_NOCV(fReso, reso, 4095.f, 1.f)
MK_FLT_PAR_ABS_NOCV(fFamt, f_amt, 4095.f, 1.f)
const float f_amt = (fFamt - 0.5f) * 2.f;  // bipolar -1..+1
MK_FLT_PAR_ABS_NOCV(fFa, f_a, 4095.f, 1.f)
MK_FLT_PAR_ABS_NOCV(fFd, f_d, 4095.f, 1.f)
MK_FLT_PAR_ABS_NOCV(fFs, f_s, 4095.f, 1.f)
MK_FLT_PAR_ABS_NOCV(fFr, f_r, 4095.f, 1.f)
v.filt_env.SetAttack(0.001f + fFa * 4.999f);
v.filt_env.SetDecay (0.001f + fFd * 4.999f);
v.filt_env.SetSustain(fFs);
v.filt_env.SetRelease(0.001f + fFr * 7.999f);
```

**Step 3: Per-sample, modulate cutoff and filter L/R**

```cpp
float fenv = v.filt_env.Process();
float cutoff_hz = 20.f * std::pow(900.f, fCut);  // 20..18kHz log
cutoff_hz *= std::pow(2.f, f_amt * fenv * 4.f);  // ±4 octaves env range
cutoff_hz = std::clamp(cutoff_hz, 20.f, 18000.f);
float g = std::tan(float(M_PI) * cutoff_hz / 44100.f);
float k = 2.f - 1.95f * fReso;                  // Q range
L = v.filter_L_.lp(L, g, k);
R = v.filter_R_.lp(R, g, k);
```

**Step 4: noteOn resets filter state**

In `noteOn`: `v.filter_L_.reset(); v.filter_R_.reset(); v.filt_env.Gate(true);`
In `noteOff`: `v.filt_env.Gate(false);`

**Step 5: Build + audition**

- `cutoff` sweep audibly opens/closes.
- `reso` at high value self-oscillates near cutoff (or near it — match NuSaw's behavior).
- `f_amt = 64` (centered, 0) → static cutoff.
- `f_amt = 127` + filter env → audible env opening with knee from F.A/F.D/F.S/F.R.

**Step 6: Commit**

```bash
git commit -am "feat(nusaw): SVF filter + filter env with bipolar env→filter routing"
```

---

## Task 10: 4-voice polyphony + voice allocation

**Files:**
- Modify: `RackNusaw.cpp` (implement `allocateVoice()`, drive Process for all 4)

**Step 1: Implement voice allocator**

```cpp
int RackNusaw::allocateVoice() {
    // 1) Prefer a voice that's idle (note==-1 and amp_env state == idle)
    for (int i = 0; i < 4; i++) {
        auto &v = voices_[i];
        if (v.note < 0 || v.amp_env.GetState() == 0) return i;
    }
    // 2) Otherwise steal oldest-playing
    int oldest = 0; uint32_t maxAge = 0;
    for (int i = 0; i < 4; i++) {
        if (voices_[i].age >= maxAge) { maxAge = voices_[i].age; oldest = i; }
    }
    return oldest;
}
```

(`GetState() == 0` means idle for `ctagADSREnv`; verify the constant — see `ctagADSREnv.hpp::GetState`.)

**Step 2: Use it in `noteOn`**

```cpp
void RackNusaw::noteOn(uint8_t note, uint8_t velocity) {
    int idx = allocateVoice();
    auto &v = voices_[idx];
    // reset phases, pans, filter state, envelopes
    std::fill(std::begin(v.saw_phase), std::end(v.saw_phase), 0.f);
    v.sub_phase = 0.f;
    v.filter_L_.reset(); v.filter_R_.reset();
    v.note = note; v.vel = velocity / 127.f;
    v.gate = true; v.age = 0;
    v.amp_env.Gate(true);
    v.filt_env.Gate(true);
}
```

**Step 3: Loop all 4 voices in Process**

```cpp
std::fill_n(nusaw_out_stereo, BUF_SZ * 2, 0.f);
if (!this->enabled) return;
for (auto &v : voices_) {
    if (v.note < 0) continue;
    if (v.amp_env.GetState() == 0 && !v.gate) { v.note = -1; continue; }
    // ... render this voice (existing per-voice DSP body) ...
    v.age++;
}
```

**Step 4: Build + audition**

- Hold 4 notes → all 4 ring.
- Hold a 5th note → oldest gets stolen, smooth-ish.
- Stagger note-offs → independent envelope releases.

**Step 5: Commit**

```bash
git commit -am "feat(nusaw): 4-voice polyphony with voice stealing"
```

---

## Task 11: Per-saw analog drift (random walk)

**Files:**
- Modify: `RackNusaw.hpp` (per-saw `drift[9]`, `drift_target[9]`)
- Modify: `RackNusaw.cpp` (slow LFO-rate update, ~10 Hz)

**Source to port:** NuSaw's pitch-drift random walk.

**Step 1: Add per-voice drift state**

```cpp
float drift[9] {0};
int   drift_counter {0};
```

**Step 2: Update drift in a slow tick (e.g. every BUF_SZ samples, ~86 Hz at 44.1kHz with BUF_SZ=512)**

```cpp
// once per Process() per voice:
v.drift_counter++;
for (int k = 0; k < 9; k++) {
    // small random walk, bounded
    v.drift[k] += (std::rand() / float(RAND_MAX) - 0.5f) * 0.001f;
    v.drift[k] = std::clamp(v.drift[k], -0.005f, 0.005f);
}
```

(Use a non-`rand()` PRNG if NuSaw uses one — check `nusaw_engine.cpp`.)

**Step 3: Apply drift to per-saw freq**

In the saw bank loop, multiply each saw's frequency by `(1.f + v.drift[k])`.

**Step 4: Build + audition**

- Hold one note → audible slow pitch shimmer, no comb-filter cancellation.
- Drift should NOT make the synth detuned in a "broken" way — it's subtle.

**Step 5: Commit**

```bash
git commit -am "feat(nusaw): per-saw analog pitch drift"
```

---

## Task 12: RMS-normalization + post-mix DC blocker

**Files:**
- Modify: `RackNusaw.cpp`

**Step 1: Replace `mix / saw_count` with NuSaw's RMS curve**

```cpp
// constant-loudness scale across saw_count: 1/sqrt(N) is closer to perceived equal-loudness.
const float saw_norm = 1.f / std::sqrt(float(saw_count));
// in render:
L *= saw_norm; R *= saw_norm;
```

(Compare to NuSaw `nusaw_engine.cpp` — if a more precise curve is used, port it verbatim.)

**Step 2: Add a class-level (not per-voice) DC blocker for stereo output**

```cpp
// header:
float dc_x_L_{0}, dc_y_L_{0}, dc_x_R_{0}, dc_y_R_{0};
// after the voice loop, before returning from Process():
for (int i = 0; i < BUF_SZ; i++) {
    float l = nusaw_out_stereo[i*2+0];
    float r = nusaw_out_stereo[i*2+1];
    float lo = l - dc_x_L_ + 0.995f * dc_y_L_; dc_x_L_ = l; dc_y_L_ = lo;
    float ro = r - dc_x_R_ + 0.995f * dc_y_R_; dc_x_R_ = r; dc_y_R_ = ro;
    nusaw_out_stereo[i*2+0] = lo;
    nusaw_out_stereo[i*2+1] = ro;
}
```

**Step 3: Audition**

- Loudness across saws=3/5/7/9 should feel roughly constant.
- No DC offset in long-held notes (visible in `signalscope` or the simulator's level meters if any).

**Step 4: Commit**

```bash
git commit -am "feat(nusaw): RMS-normalize saw bank, add post-mix DC blocker"
```

---

## Task 13: `octave` (semitone transpose) + `vel_sens`

**Files:**
- Modify: `RackNusaw.cpp`

**Step 1: Decode `octave` to {-3..+3} octaves**

```cpp
MK_FLT_PAR_ABS_NOCV(fOctave, octave, 4095.f, 1.f)
const int oct = std::clamp(int(std::round(fOctave * 6.f)) - 3, -3, 3);  // -3..+3
const int semis = oct * 12;
```

Use `(v.note + semis)` for freq calculation.

**Step 2: Decode `vel_sens` and apply**

```cpp
MK_FLT_PAR_ABS_NOCV(fVel, vel, 4095.f, 1.f)
// when computing per-voice envelope multiplier:
float vel_norm = 1.f - fVel + fVel * v.vel;  // fVel=0 → ignores velocity; fVel=1 → full
```

Apply `vel_norm` instead of raw `v.vel`.

**Step 3: Audition**

- `octave` sweep transposes by full octaves.
- `vel_sens = 0` → all notes same loudness regardless of velocity.
- `vel_sens = 127` → full velocity dynamic range.

**Step 4: Commit**

```bash
git commit -am "feat(nusaw): octave transpose and velocity sensitivity"
```

---

## Task 14: Defaults tuning + final audition checklist

**Files:**
- Modify: `sdcard_image/factory/plugins/mp-GrooveBoxRack.json` (only if defaults need adjusting; the descriptor's `def` values should already be reasonable)
- Possibly: `RackNusaw.cpp` (constants like `detune_cents_max`, `cutoff_max`, `drift_amount`)

**Step 1: Play through these audition scenarios in `./tbd-sim`**

| Scenario | Param state | Expect |
|---|---|---|
| Init pluck | A=0, D=10, S=0, R=20, cutoff=50, reso=50 | crisp attack, quick fade, audible filter colour |
| Pad | A=80, D=60, S=80, R=80, saws=127, spread=127, detune=70 | smooth swell, wide stereo, thick |
| Bass | sub_lvl=100, sub_oct=-2, saws=24, cutoff=30, reso=70, octave=-2 | low fundamental dominant, snappy |
| Lead | saws=64, detune=40, f_amt=80, reso=50, cutoff=60 | filter-env opens on each note |

**Step 2: Tune defaults / curves in code where audition reveals weakness**

(Iterate; commit each adjustment with a clear message.)

**Step 3: Run all smoke tests**

```bash
cd simulator/build && make -j
./rack-lint
./load-test --machine nusaw
./routing-test    # may fail by byte-equality on macOS — known, see CONTRIBUTING.md
```

**Step 4: Commit final adjustments**

```bash
git commit -am "feat(nusaw): tune defaults"
```

---

## Task 15: Push to fork (still no upstream PR)

**Step 1: Push branch to `origin` (the user's fork)**

```bash
git push -u origin feature/nusaw
```

**Step 2: Self-review with the code-reviewer agent**

Use `superpowers:requesting-code-review` against the diff `upstream/staging..feature/nusaw`.

**Step 3: STOP — wait for user confirmation before PR**

The user must audition end-to-end and explicitly green-light a PR. Do not run `gh pr create`.

---

## Post-merge follow-ups (not in this plan)

- Profile on ESP32-P4 hardware; revisit voice count (4 → 8?) and saw count cap (9 → 25?).
- Add `glide` (portamento) — common request for poly subtractive.
- Consider patching `rackgen.js` upstream to support `"stereo": true` in the descriptor (we did it by hand in Task 3).
- Upstream patch to `rackgen.js`: emit `emitBool("chN_<id>", chN_<id>.enabled);` into `GetRoutingSnapshot()` for each added voice. Currently a manual step (see comment in `ctagSoundProcessorGrooveBoxRack.cpp::GetRoutingSnapshot`). Also: fix the 6-tab indentation in the generated `Rack<Name> ch9_<id>;` member declaration in `ctagSoundProcessorGrooveBoxRack.hpp`.
