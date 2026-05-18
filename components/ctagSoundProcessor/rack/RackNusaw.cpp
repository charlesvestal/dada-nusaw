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

int RackNusaw::findVoiceForNote(int n) const {
    for (int i = 0; i < (int)voices_.size(); ++i)
        if (voices_[i].note == n) return i;
    return -1;
}

int RackNusaw::allocateVoice() {
    // Task 5: simple — always voice 0. Task 10 implements oldest-finished / steal.
    return 0;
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
    for (auto &p : v.saw_phase) {
        p = float(std::rand()) / float(RAND_MAX);
    }
    // Sub starts at zero-crossing for a clean, deterministic attack.
    v.sub_phase = 0.f;
    // Task 9: reset per-voice filter state and gate filter env.
    v.filter_L_.reset();
    v.filter_R_.reset();
    v.amp_env.Gate(true);
    v.filt_env.Gate(true);
}

void RackNusaw::noteOff(uint8_t note, uint8_t velocity) {
    int idx = findVoiceForNote(note);
    if (idx < 0) return;
    auto &v = voices_[idx];
    v.gate = false;
    v.amp_env.Gate(false);
    v.filt_env.Gate(false);
}

void RackNusaw::Process(const GrooveBoxRackProcessData &data) {
    if (!this->enabled) return;
    std::fill_n(nusaw_out_stereo, BUF_SZ * 2, 0.f);

    // Param decode shared across voices.
    MK_FLT_PAR_ABS_NOCV(fA, attack,  4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fD, decay,   4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fS, sustain, 4095.f, 1.f)
    MK_FLT_PAR_ABS_NOCV(fR, release, 4095.f, 1.f)

    for (auto &v : voices_) {
        if (v.note < 0) continue;

        v.amp_env.SetAttack (0.001f + fA * 4.999f);
        v.amp_env.SetDecay  (0.001f + fD * 4.999f);
        v.amp_env.SetSustain(fS);
        v.amp_env.SetRelease(0.001f + fR * 7.999f);

        // Task 9: filter params (per-block) + filter env A/D/S/R.
        MK_FLT_PAR_ABS_NOCV(fCut, cutoff, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fReso, reso, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFamt, f_amt, 4095.f, 1.f)
        const float fenv_amt = (fFamt - 0.5f) * 2.f;   // bipolar -1..+1 around center (CC 64)

        MK_FLT_PAR_ABS_NOCV(fFa, f_a, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFd, f_d, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFs, f_s, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fFr, f_r, 4095.f, 1.f)
        v.filt_env.SetAttack (0.001f + fFa * 4.999f);
        v.filt_env.SetDecay  (0.001f + fFd * 4.999f);
        v.filt_env.SetSustain(fFs);
        v.filt_env.SetRelease(0.001f + fFr * 7.999f);

        const float freq = 440.f * std::pow(2.f, (v.note - 69) / 12.f);

        // Task 6: decode saw count, quantized to {3, 5, 7, 9}.
        MK_FLT_PAR_ABS_NOCV(fSaws, saws, 4095.f, 1.f)
        const int saw_n_q = std::clamp(int(fSaws * 4.f), 0, 3);   // 0..3
        const int sawCounts[4] = {3, 5, 7, 9};
        const int saw_count = sawCounts[saw_n_q];
        const int pairs = (saw_count - 1) / 2;                    // 1, 2, 3, 4

        // Task 6: decode detune. NuSaw uses a fractional-frequency curve
        // (D = f0 * 0.10 * curve(detune)); plan opts for a simpler cents model
        // with triangular spacing (1, 3, 6, 10). Max ~30 cents at detune=1.
        MK_FLT_PAR_ABS_NOCV(fDetune, detune, 4095.f, 1.f)
        constexpr float detune_cents_max = 30.f;
        const float tri[4] = {1.f, 3.f, 6.f, 10.f}; // triangular numbers
        float ratios_up[4], ratios_dn[4];
        for (int p = 0; p < pairs; p++) {
            const float cents = fDetune * detune_cents_max * tri[p];
            ratios_up[p] = std::pow(2.f,  cents / 1200.f);
            ratios_dn[p] = std::pow(2.f, -cents / 1200.f);
        }

        // Task 7: sub oscillator (sine), centered, octave offset quantized to {-2, -1, 0}.
        MK_FLT_PAR_ABS_NOCV(fSubLvl, sub_lvl, 4095.f, 1.f)
        MK_FLT_PAR_ABS_NOCV(fSubOct, sub_oct, 4095.f, 1.f)
        const int sub_oct_idx = std::clamp(int(fSubOct * 3.f), 0, 2);  // 0,1,2 → -2,-1,0
        const float sub_oct_mul[3] = {0.25f, 0.5f, 1.f};
        const float sub_dphase = (freq * sub_oct_mul[sub_oct_idx]) / 44100.f;

        // Task 8: per-saw stereo pan-spread with constant-power law.
        // Center saw stays centered; each detune pair is panned symmetrically outward.
        // Outermost pair gets full spread; inner pairs progressively narrower.
        MK_FLT_PAR_ABS_NOCV(fSpread, spread, 4095.f, 1.f)

        auto setPan = [](float p, float &L, float &R) {
            // constant-power pan: p in [-1, 1], -1 = full left, +1 = full right
            const float a = (p + 1.f) * 0.25f * float(M_PI);   // p → [0, π/2]
            L = std::cos(a);
            R = std::sin(a);
        };

        // center saw — dead center
        setPan(0.f, v.pan_L[0], v.pan_R[0]);

        // detuned pairs — symmetric outward
        for (int p = 0; p < pairs; p++) {
            const float pos = fSpread * (float(p + 1) / float(pairs));  // outermost = full spread
            setPan(+pos, v.pan_L[1 + 2 * p], v.pan_R[1 + 2 * p]);  // up-detune pair → right
            setPan(-pos, v.pan_L[2 + 2 * p], v.pan_R[2 + 2 * p]);  // down-detune pair → left
        }

        for (int i = 0; i < BUF_SZ; i++) {
            float L = 0.f, R = 0.f;

            // helper: render saw k at given dphase, accumulate with its pan
            auto addSaw = [&](int k, float dphase) {
                const float s = polyBlepSaw(v.saw_phase[k], dphase);
                L += s * v.pan_L[k];
                R += s * v.pan_R[k];
            };

            // center saw at f0
            addSaw(0, freq / 44100.f);

            // detuned pairs at f0*ratio_up[p] and f0*ratio_dn[p]
            for (int p = 0; p < pairs; p++) {
                addSaw(1 + 2 * p, freq * ratios_up[p] / 44100.f);
                addSaw(2 + 2 * p, freq * ratios_dn[p] / 44100.f);
            }

            // crude saw-count norm; Task 12 swaps for 1/sqrt(N).
            L /= float(saw_count);
            R /= float(saw_count);

            // Sub: sine, centered (constant-power 0.7071 to both L/R), added AFTER saw
            // normalization so it isn't attenuated by 1/N. Skip when level near zero
            // (matches NuSaw reference nusaw_engine.cpp:484, 491-492).
            if (fSubLvl > 0.001f) {
                v.sub_phase += sub_dphase;
                if (v.sub_phase >= 1.f) v.sub_phase -= 1.f;
                const float sub = std::sin(2.f * (float)M_PI * v.sub_phase) * fSubLvl;
                L += sub * 0.7071f;
                R += sub * 0.7071f;
            }

            // Task 9: filter env step + per-sample cutoff modulation + SVF on L and R.
            const float fenv = v.filt_env.Process();

            // base cutoff: 20 .. 18 kHz on a log curve, modulated by env (±4 octaves max)
            float cutoff_hz = 20.f * std::pow(900.f, fCut);          // 20 * 900^0 = 20; 20 * 900^1 = 18000
            cutoff_hz *= std::pow(2.f, fenv_amt * fenv * 4.f);       // ±4 octaves of env modulation
            cutoff_hz = std::clamp(cutoff_hz, 20.f, 18000.f);

            // coefficients (per-sample; could be hoisted to per-block if cutoff weren't env-modulated)
            const float g = std::tan(float(M_PI) * cutoff_hz / 44100.f);
            const float k = 2.f - 1.95f * fReso;   // 2.0..0.05 → low to high Q

            L = v.filter_L_.lp(L, g, k);
            R = v.filter_R_.lp(R, g, k);

            // Scale 0.6f (vs 0.3f single-saw): N-saw mix already normalized by 1/N.
            const float env = v.amp_env.Process() * v.vel * 0.6f;
            nusaw_out_stereo[i * 2 + 0] += L * env;
            nusaw_out_stereo[i * 2 + 1] += R * env;
        }

        // Reset voice when envelope finishes its release.
        if (v.amp_env.GetState() == HELPERS::ctagADSREnv::env_idle && !v.gate) v.note = -1;

        v.age++;
    }
}
