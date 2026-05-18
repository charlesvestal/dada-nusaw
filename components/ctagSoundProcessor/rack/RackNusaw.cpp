/***************
TBD-16 — GrooveBoxRack synth machine template (used by rackgen.js).
SPDX-License-Identifier: GPL-3.0-only
***************/

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "RackSynth.hpp"
#include "RackNusaw.hpp"
#include "../ctagSoundProcessorGrooveBoxRack.hpp"

using namespace CTAG::SP;

void RackNusaw::Init(const GrooveBoxRackInitData *initdata) {
    // rackgen: parameter registrations
    // rackgen:cppRegs
	initdata->rack->registerParamAndCC(initdata, "detune", 8, [&](const int val){ this->detune = val; });
	initdata->rack->registerParamAndCC(initdata, "spread", 9, [&](const int val){ this->spread = val; });
	initdata->rack->registerParamAndCC(initdata, "saws", 10, [&](const int val){ this->saws = val; });
	initdata->rack->registerParamAndCC(initdata, "sub_lvl", 11, [&](const int val){ this->sub_lvl = val; });
	initdata->rack->registerParamAndCC(initdata, "sub_oct", 12, [&](const int val){ this->sub_oct = val; });
	initdata->rack->registerParamAndCC(initdata, "cutoff", 13, [&](const int val){ this->cutoff = val; });
	initdata->rack->registerParamAndCC(initdata, "reso", 14, [&](const int val){ this->reso = val; });
	initdata->rack->registerParamAndCC(initdata, "f_amt", 15, [&](const int val){ this->f_amt = val; });
	initdata->rack->registerParamAndCC(initdata, "attack", 16, [&](const int val){ this->attack = val; });
	initdata->rack->registerParamAndCC(initdata, "decay", 17, [&](const int val){ this->decay = val; });
	initdata->rack->registerParamAndCC(initdata, "sustain", 18, [&](const int val){ this->sustain = val; });
	initdata->rack->registerParamAndCC(initdata, "release", 19, [&](const int val){ this->release = val; });
	initdata->rack->registerParamAndCC(initdata, "f_a", 20, [&](const int val){ this->f_a = val; });
	initdata->rack->registerParamAndCC(initdata, "f_d", 21, [&](const int val){ this->f_d = val; });
	initdata->rack->registerParamAndCC(initdata, "f_s", 22, [&](const int val){ this->f_s = val; });
	initdata->rack->registerParamAndCC(initdata, "f_r", 23, [&](const int val){ this->f_r = val; });
	initdata->rack->registerParamAndCC(initdata, "vel", 24, [&](const int val){ this->vel = val; });
	initdata->rack->registerParamAndCC(initdata, "octave", 25, [&](const int val){ this->octave = val; });
// rackgen:cppRegs

    this->enabled  = false;

    // TODO: initialise your DSP here.
}

int RackNusaw::allocateVoice() {
    // Task 10: oldest-finished-or-oldest-playing selection.
    // Mirrors NuSaw nusaw_engine.cpp:217-244 find_free_voice(): allocate a
    // fresh voice on every note-on (no same-note short-circuit).
    //
    // Note: our `age` semantics are inverted vs NuSaw — we start at 0 and
    // increment per block, so LARGEST age = oldest-playing. NuSaw uses an
    // incrementing `voice_counter` (largest = newest), so equivalent NuSaw
    // logic finds the SMALLEST age value.

    // 1. Idle/retired voices first (NuSaw: !active && stage == ENV_OFF, line 219-222).
    for (int i = 0; i < (int)voices_.size(); i++) {
        auto &v = voices_[i];
        if (v.note < 0) return i;
        // released and finished
        if (!v.gate && v.amp_env.GetState() == HELPERS::ctagADSREnv::env_idle) return i;
    }

    // 2. Among released-but-not-finished voices, pick oldest (largest age).
    // (NuSaw: ENV_RELEASE && smallest age, lines 224-233.)
    int best = -1;
    uint32_t best_age = 0;
    for (int i = 0; i < (int)voices_.size(); i++) {
        if (!voices_[i].gate && voices_[i].age >= best_age) {
            best = i;
            best_age = voices_[i].age;
        }
    }
    if (best >= 0) return best;

    // 3. All voices held — steal oldest-playing (NuSaw last resort, lines 235-243).
    best = 0;
    best_age = voices_[0].age;
    for (int i = 1; i < (int)voices_.size(); i++) {
        if (voices_[i].age >= best_age) {
            best = i;
            best_age = voices_[i].age;
        }
    }
    return best;
}

void RackNusaw::noteOn(uint8_t note, uint8_t velocity) {
    int idx = allocateVoice();
    auto &v = voices_[idx];
    v.note          = note;
    v.vel           = velocity / 127.f;
    v.gate          = true;
    v.age           = 0;
    // Random phase init: avoids audible click when stealing mid-cycle voices.
    // Each saw starts at a different phase so attacks are punchy without phase coherence.
    // Matches NuSaw nusaw_engine.cpp:261-264 (random phase on every note-on, including retrig).
    for (auto &p : v.saw_phase) {
        p = float(std::rand()) / float(RAND_MAX);
    }
    // Task 11: zero per-saw drift state on note-on
    // (NuSaw nusaw_engine.cpp:260-264 — drift[j] = 0.0f alongside random phase init).
    for (auto &d : v.drift) {
        d = 0.f;
    }
    // Sub starts at zero-crossing for a clean, deterministic attack
    // (NuSaw nusaw_engine.cpp:267).
    v.sub_phase = 0.f;
    // Filter state reset on every note-on, including same-note retrigger.
    // Matches NuSaw nusaw_engine.cpp:275-279 (resets ic1eq/ic2eq stereo on every note-on).
    v.filter_L_.reset();
    v.filter_R_.reset();
    // Task 12: DC-blocking HPF state reset on every note-on
    // (NuSaw nusaw_engine.cpp:270-273).
    v.hpf_x_L = 0.f; v.hpf_y_L = 0.f;
    v.hpf_x_R = 0.f; v.hpf_y_R = 0.f;
    // Envelope gate — ctagADSREnv::Gate(true) implements smooth retrig from current
    // level (matches NuSaw nusaw_engine.cpp:281-283 "smooth retrigger: start from current level").
    v.amp_env.Gate(true);
    v.filt_env.Gate(true);
}

void RackNusaw::noteOff(uint8_t note, uint8_t velocity) {
    // Release every voice currently holding `note` (NuSaw nusaw_engine.cpp:286-294).
    // `&& v.gate` guards against re-gating-off a voice that already entered release.
    for (auto &v : voices_) {
        if (v.note == int(note) && v.gate) {
            v.gate = false;
            v.amp_env.Gate(false);
            v.filt_env.Gate(false);
        }
    }
}

void RackNusaw::Process(const GrooveBoxRackProcessData &data) {
    if (!this->enabled) return;
    std::fill_n(nusaw_out_stereo, BUF_SZ * 2, 0.f);

    // Param decode shared across voices.
    MK_FLT_PAR_ABS_NOCV(fA, attack,  4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fD, decay,   4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fS, sustain, 4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fR, release, 4095.f, 1.f)

    // Task 13: octave transpose, -3..+3 octaves (7 discrete steps).
    // NuSaw applies this as `note + octave_transpose * 12` at note-on
    // (nusaw_engine.cpp:257). We re-apply it per-block so a CC change while
    // the note is held re-pitches the voice immediately (which is the only
    // sensible behavior in a CC-controlled rack; note vs freq state is not
    // separately stored). CC default 64 → fOctave≈0.5 → 0 transpose.
    MK_FLT_PAR_ABS_NOCV(fOctave, octave, 4095.f, 1.f)
    const int oct_xpose = std::clamp(int(std::round(fOctave * 6.f)) - 3, -3, 3);
    const int oct_semis = oct_xpose * 12;

    // Task 13: velocity sensitivity (NuSaw nusaw_engine.cpp:409):
    //   vel_gain = 1 - vel_sens + vel_sens * velocity
    // Linear interpolation between "velocity ignored" (vel_sens=0 → 1.0)
    // and "full velocity scaling" (vel_sens=1 → velocity). CC default 64
    // → fVel≈0.5 → ~50% sensitivity.
    MK_FLT_PAR_ABS_NOCV(fVel, vel, 4095.f, 1.f)

    for (auto &v : voices_) {
        if (v.note < 0) continue;

        v.amp_env.SetAttack (0.001f + fA * 4.999f);
        v.amp_env.SetDecay  (0.001f + fD * 4.999f);
        v.amp_env.SetSustain(fS);
        v.amp_env.SetRelease(0.001f + fR * 7.999f);

        // Task 9: filter params (per-block) + filter env A/D/S/R.
        // NuSaw (nusaw_engine.cpp:382-386): Q = 0.5 + reso*19.5, k = 1/Q.
        // f_amount is unipolar 0..1 → 0..8 octaves of upward env modulation.
        MK_FLT_PAR_ABS_NOCV(fCut, cutoff, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fReso, reso, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFamt, f_amt, 4095.f, 1.f)   // unipolar 0..1 (NuSaw)
        const float fq    = 0.5f + fReso * 19.5f;        // Q: 0.5..20 (NuSaw)
        const float fk    = 1.f / fq;                    // SVF damping (hoisted per-block)

        MK_FLT_PAR_ABS_NOCV(fFa, f_a, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFd, f_d, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFs, f_s, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFr, f_r, 4095.f, 1.f)
        v.filt_env.SetAttack (0.001f + fFa * 4.999f);
        v.filt_env.SetDecay  (0.001f + fFd * 4.999f);
        v.filt_env.SetSustain(fFs);
        v.filt_env.SetRelease(0.001f + fFr * 7.999f);

        const float freq = 440.f * std::pow(2.f, (v.note + oct_semis - 69) / 12.f);

        // Task 13: per-voice velocity gain (NuSaw nusaw_engine.cpp:409).
        // Hoisted per-voice (constant for the block).
        const float vel_norm = 1.f - fVel + fVel * v.vel;

        // Task 6: decode saw count, quantized to {3, 5, 7, 9}.
        MK_FLT_PAR_ABS_NOCV(fSaws, saws, 4095.f, 1.f)
        const int saw_n_q = std::clamp(int(fSaws * 4.f), 0, 3);   // 0..3
        const int sawCounts[4] = {3, 5, 7, 9};
        const int saw_count = sawCounts[saw_n_q];
        const int pairs = (saw_count - 1) / 2;                    // 1, 2, 3, 4

        // Task 6: detune model — NuSaw fractional-frequency (nusaw_engine.cpp:36, 105-121, 138-145).
        //  - DETUNE_K_MAX = 0.10 → outermost pair goes to ±10% of f0 at max detune.
        //  - Piecewise-linear `detune_curve(x)`:
        //      x<0.1 : x*0.2          (gentle)
        //      x<0.5 : 0.02 + (x-0.1)*0.575   (moderate)
        //      else  : 0.25 + (x-0.5)*1.5    (steep)
        //  - Triangular pair spacing: pair_ratio[k] = k*(k+1) / (M*(M+1)), outermost = 1.0.
        MK_FLT_PAR_ABS_NOCV(fDetune, detune, 4095.f, 1.f)
        constexpr float DETUNE_K_MAX = 0.10f;
        float detune_curve;
        if (fDetune < 0.1f)      detune_curve = fDetune * 0.2f;
        else if (fDetune < 0.5f) detune_curve = 0.02f + (fDetune - 0.1f) * 0.575f;
        else                     detune_curve = 0.25f + (fDetune - 0.5f) * 1.5f;
        const float M_pairs = float(pairs);
        const float denom = M_pairs * (M_pairs + 1.f);
        float ratios_up[4], ratios_dn[4];
        for (int p = 0; p < pairs; p++) {
            const float kk = float(p + 1);
            const float pair_ratio = kk * (kk + 1.f) / denom;  // outermost (p=pairs-1) = 1.0
            const float delta = DETUNE_K_MAX * detune_curve * pair_ratio;
            ratios_up[p] = 1.f + delta;
            ratios_dn[p] = 1.f - delta;
        }

        // Task 7: sub oscillator (sine), centered, octave offset quantized to {-2, -1, 0}.
        MK_FLT_PAR_ABS_NOCV(fSubLvl, sub_lvl, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fSubOct, sub_oct, 4095.f, 1.f)
        const int sub_oct_idx = std::clamp(int(fSubOct * 3.f), 0, 2);  // 0,1,2 → -2,-1,0
        const float sub_oct_mul[3] = {0.25f, 0.5f, 1.f};
        const float sub_dphase = (freq * sub_oct_mul[sub_oct_idx]) / 44100.f;

        // Task 8: per-saw stereo pan (constant-power) — NuSaw model
        // (nusaw_engine.cpp:147-161). Pans are FIXED at config time, depending
        // only on pair index k: pan_k = (k/M) * 0.55, capped to ±0.55.
        // The `spread` knob does NOT modulate pan; it modulates side-voice gain.
        auto setPan = [](float p, float &L, float &R) {
            // constant-power pan: p in [-1, 1], -1 = full left, +1 = full right
            const float a = (p + 1.f) * 0.25f * float(M_PI);   // p → [0, π/2]
            L = std::cos(a);
            R = std::sin(a);
        };

        // center saw — dead center (NuSaw uses 0.7071/0.7071, matches setPan(0))
        setPan(0.f, v.pan_L[0], v.pan_R[0]);

        // detuned pairs — fixed positions (NuSaw nusaw_engine.cpp:152)
        for (int p = 0; p < pairs; p++) {
            const float pos = (float(p + 1) / float(pairs)) * 0.55f;
            setPan(+pos, v.pan_L[1 + 2 * p], v.pan_R[1 + 2 * p]);
            setPan(-pos, v.pan_L[2 + 2 * p], v.pan_R[2 + 2 * p]);
        }

        // Spread now modulates side-voice gain (NuSaw nusaw_engine.cpp:47, 51, 439-440):
        //   SIDE_GAIN_SCALE = 0.667, SIDE_GAIN_FLOOR = 0.015
        //   gs = spread^1.5 * SIDE_GAIN_SCALE, floored at 0.015.
        //   Computed as spread * sqrt(spread) to avoid powf in audio path.
        MK_FLT_PAR_ABS_NOCV(fSpread, spread, 4095.f, 1.f)
        constexpr float SIDE_GAIN_SCALE = 0.667f;
        constexpr float SIDE_GAIN_FLOOR = 0.015f;
        float gs = fSpread * std::sqrt(fSpread) * SIDE_GAIN_SCALE;
        if (gs < SIDE_GAIN_FLOOR) gs = SIDE_GAIN_FLOOR;

        // Task 11: analog pitch drift constants (NuSaw nusaw_engine.cpp:53-57).
        //   DRIFT_AMOUNT = 0.0002 (~0.35 cents = 0.02% f0 at drift = +/-1.0)
        //   DRIFT_COEFF  = 0.00114 (~8 Hz one-pole LPF at 44100Hz)
        // Per-sample update: drift += (noise - drift) * DRIFT_COEFF,
        // where noise is uniform in [-1, +1]. NuSaw uses xorshift32; we use std::rand()
        // to match the codebase precedent (phase init also uses std::rand(), Task 6).
        constexpr float DRIFT_AMOUNT = 0.0002f;
        constexpr float DRIFT_COEFF  = 0.00114f;

        // Task 12: RMS-equal loudness normalization (NuSaw nusaw_engine.cpp:442-445).
        //   norm = 1 / sqrt(1 + (N - 1) * gs^2)
        // Energy budget: center contributes 1^2, each of (N-1) sides contributes gs^2.
        // Constant-power panning preserves total energy across L/R, so the same
        // scalar applies to both channels. Per-block: depends on saw_count and gs
        // (both constant for the block), so hoisted outside the per-sample loop.
        const float norm = 1.f / std::sqrt(1.f + float(saw_count - 1) * gs * gs);

        // Task 12: DC-blocking HPF coefficient (NuSaw nusaw_engine.cpp:38-39).
        //   HPF_R = 1 - 2*pi*20/44100 ≈ 0.99715 (corner ~20 Hz).
        constexpr float HPF_R = 0.99715f;

        for (int i = 0; i < BUF_SZ; i++) {
            float L = 0.f, R = 0.f;

            // helper: render saw k at given (drift-modulated) dphase, accumulate with pan & gain.
            // NuSaw applies drift multiplicatively to the per-saw increment
            // (nusaw_engine.cpp:453-460): inc_j = (inc0 + coeff[j]*dInc) * (1 + drift[j]*AMOUNT).
            auto addSaw = [&](int k, float dphase, float gain) {
                // Per-saw drift tick: one-pole LPF over white noise in [-1,+1]
                // (NuSaw nusaw_engine.cpp:455-456). Per-sample, per-saw.
                const float noise = (float(std::rand()) / float(RAND_MAX)) * 2.f - 1.f;
                v.drift[k] += (noise - v.drift[k]) * DRIFT_COEFF;
                const float drift_mult = 1.f + v.drift[k] * DRIFT_AMOUNT;
                const float dp = dphase * drift_mult;
                const float s = polyBlepSaw(v.saw_phase[k], dp) * gain;
                L += s * v.pan_L[k];
                R += s * v.pan_R[k];
            };

            // center saw at f0 (gain 1.0 — NuSaw nusaw_engine.cpp:474)
            addSaw(0, freq / 44100.f, 1.f);

            // detuned pairs at f0*ratio_up[p] and f0*ratio_dn[p], scaled by side gain gs
            for (int p = 0; p < pairs; p++) {
                addSaw(1 + 2 * p, freq * ratios_up[p] / 44100.f, gs);
                addSaw(2 + 2 * p, freq * ratios_dn[p] / 44100.f, gs);
            }

            // Task 12: RMS-equal saw-count + spread normalization
            // (NuSaw nusaw_engine.cpp:442-445, 480-481): norm = 1/sqrt(1 + (N-1)*gs^2).
            // Applied to saw mix BEFORE adding the sub (matches NuSaw 480-481 vs 491-492).
            L *= norm;
            R *= norm;

            // Sub: sine, centered (constant-power 0.7071 to both L/R), added AFTER saw
            // normalization so it isn't attenuated. Skip when level near zero
            // (matches NuSaw reference nusaw_engine.cpp:484, 491-492).
            if (fSubLvl > 0.001f) {
                v.sub_phase += sub_dphase;
                if (v.sub_phase >= 1.f) v.sub_phase -= 1.f;
                const float sub = std::sin(2.f * (float)M_PI * v.sub_phase) * fSubLvl;
                L += sub * 0.7071f;
                R += sub * 0.7071f;
            }

            // Task 12: per-voice 1-pole DC-blocking HPF (NuSaw nusaw_engine.cpp:495-504).
            // Applied to (osc_mix + sub) BEFORE the SVF lowpass.
            //   y[n] = x[n] - x[n-1] + R * y[n-1]
            const float hpf_l = L - v.hpf_x_L + HPF_R * v.hpf_y_L;
            v.hpf_x_L = L;  v.hpf_y_L = hpf_l;
            L = hpf_l;
            const float hpf_r = R - v.hpf_x_R + HPF_R * v.hpf_y_R;
            v.hpf_x_R = R;  v.hpf_y_R = hpf_r;
            R = hpf_r;

            // Task 9: filter env step + per-sample cutoff modulation + SVF on L and R.
            const float fenv = v.filt_env.Process();

            // Base cutoff: 20 Hz .. 20 kHz on a log curve (NuSaw nusaw_engine.cpp:422).
            // Unipolar upward env modulation: 0..8 octaves (NuSaw nusaw_engine.cpp:386, 515).
            float cutoff_hz = 20.f * std::pow(1000.f, fCut);          // 20..20000
            cutoff_hz *= std::pow(2.f, fFamt * fenv * 8.f);           // 0..8 octaves upward
            cutoff_hz = std::clamp(cutoff_hz, 20.f, 20000.f);

            // SVF coefficient g is per-sample (cutoff is env-modulated);
            // damping k is per-block (depends only on fReso, hoisted as fk above).
            const float g = std::tan(float(M_PI) * cutoff_hz / 44100.f);

            L = v.filter_L_.lp(L, g, fk);
            R = v.filter_R_.lp(R, g, fk);

            // Scale 0.6f (vs 0.3f single-saw): N-saw mix already RMS-normalized
            // (Task 12, NuSaw nusaw_engine.cpp:442-445). NuSaw uses master_vol = vol*0.3
            // (nusaw_engine.cpp:395) over master volume up to ~1.0; our 0.6 here is the
            // analogous polyphony headroom factor.
            const float env = v.amp_env.Process() * vel_norm * 0.6f;
            nusaw_out_stereo[i * 2 + 0] += L * env;
            nusaw_out_stereo[i * 2 + 1] += R * env;
        }

        // Reset voice when envelope finishes its release.
        if (v.amp_env.GetState() == HELPERS::ctagADSREnv::env_idle && !v.gate) v.note = -1;

        v.age++;
    }
}
