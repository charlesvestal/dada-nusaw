/***************
TBD-16 — GrooveBoxRack synth machine template (used by rackgen.js).
SPDX-License-Identifier: GPL-3.0-only
***************/

#include <algorithm>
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
    this->gate     = false;
    this->cur_note = 60;
    this->cur_vel  = 0;

    // TODO: initialise your DSP here.
}

void RackNusaw::noteOn(uint8_t note, uint8_t velocity) {
    cur_note = note;
    cur_vel  = velocity;
    gate     = (velocity > 0);
}

void RackNusaw::noteOff(uint8_t note, uint8_t velocity) {
    if (note == cur_note) gate = false;
}

void RackNusaw::Process(const GrooveBoxRackProcessData &data) {
    if (!this->enabled) return;

    std::fill_n(nusaw_out_stereo, BUF_SZ * 2, 0.f);

    // Param scaling (see ctagSoundProcessorGrooveBoxRack.hpp for macros):
    //   MK_FLT_PAR_ABS_NOCV(fCutoff, cutoff, 4095.f, 1.f)
    //   MK_FLT_PAR_ABS_MIN_MAX_NOCV(fDecay, decay, 4095.f, 5.f, 2000.f)
    //
    // float freq = stmlib::SemitonesToRatio(cur_note - 69) * 440.f;  // cur_note → Hz

    // TODO: render BUF_SZ mono samples into out[] based on `gate` / `cur_note` / `cur_vel`.
    // for (int i = 0; i < BUF_SZ; i++) out[i] = /* your DSP */;
}
