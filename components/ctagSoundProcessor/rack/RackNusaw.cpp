/***************
TBD-16 — GrooveBoxRack synth machine template (used by rackgen.js).
SPDX-License-Identifier: GPL-3.0-only
***************/

#include <algorithm>
#include <cmath>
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
    v.saw_phase[0]  = 0.f;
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

        const float freq   = 440.f * std::pow(2.f, (v.note - 69) / 12.f);
        const float dphase = freq / 44100.f;

        for (int i = 0; i < BUF_SZ; i++) {
            float saw = 2.f * v.saw_phase[0] - 1.f;
            v.saw_phase[0] += dphase;
            if (v.saw_phase[0] >= 1.f) v.saw_phase[0] -= 1.f;

            const float s = saw * v.amp_env.Process() * v.vel * 0.3f;
            nusaw_out_stereo[i * 2 + 0] += s;
            nusaw_out_stereo[i * 2 + 1] += s;
        }

        // Reset voice when envelope finishes its release.
        if (v.amp_env.GetState() == HELPERS::ctagADSREnv::env_idle && !v.gate) v.note = -1;

        v.age++;
    }
}
