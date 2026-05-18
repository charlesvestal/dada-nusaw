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
    v.amp_env.Gate(true);
}

void RackNusaw::noteOff(uint8_t note, uint8_t velocity) {
    int idx = findVoiceForNote(note);
    if (idx < 0) return;
    auto &v = voices_[idx];
    v.gate = false;
    v.amp_env.Gate(false);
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

        for (int i = 0; i < BUF_SZ; i++) {
            // center saw at f0
            float mix = polyBlepSaw(v.saw_phase[0], freq / 44100.f);
            // detuned pairs at f0*ratio_up[p] and f0*ratio_dn[p]
            for (int p = 0; p < pairs; p++) {
                mix += polyBlepSaw(v.saw_phase[1 + 2 * p], freq * ratios_up[p] / 44100.f);
                mix += polyBlepSaw(v.saw_phase[2 + 2 * p], freq * ratios_dn[p] / 44100.f);
            }
            mix /= float(saw_count); // crude norm; Task 12 swaps for 1/sqrt(N).

            // Sub: sine, centered, added AFTER saw normalization so it isn't attenuated by 1/N.
            // Skip entirely when level is near zero (matches NuSaw reference nusaw_engine.cpp:484).
            if (fSubLvl > 0.001f) {
                v.sub_phase += sub_dphase;
                if (v.sub_phase >= 1.f) v.sub_phase -= 1.f;
                mix += std::sin(2.f * (float)M_PI * v.sub_phase) * fSubLvl;
            }

            // Scale 0.6f (vs 0.3f single-saw): N-saw mix already normalized by 1/N.
            const float s = mix * v.amp_env.Process() * v.vel * 0.6f;
            nusaw_out_stereo[i * 2 + 0] += s;
            nusaw_out_stereo[i * 2 + 1] += s;
        }

        // Reset voice when envelope finishes its release.
        if (v.amp_env.GetState() == HELPERS::ctagADSREnv::env_idle && !v.gate) v.note = -1;

        v.age++;
    }
}
