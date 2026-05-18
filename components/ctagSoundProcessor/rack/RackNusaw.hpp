/***************
TBD-16 — GrooveBoxRack synth machine template (used by rackgen.js).

Replace RackNusaw with your class name and fill in the DSP in Process().
SPDX-License-Identifier: GPL-3.0-only
***************/

#pragma once

#include <atomic>
#include "RackSynth.hpp"
#include "helpers/ctagADSREnv.hpp"

using namespace CTAG::SP;
using namespace std;

class RackNusaw {
public:
    void Init(const GrooveBoxRackInitData *initdata);
    void Process(const GrooveBoxRackProcessData &data);
    void noteOn(uint8_t note, uint8_t velocity);
    void noteOff(uint8_t note, uint8_t velocity);

    bool  enabled;
    float nusaw_out_stereo[BUF_SZ * 2];

private:
    bool    gate;
    uint8_t cur_note;
    uint8_t cur_vel;
    // note state (single voice for now; Task 5 extracts NusawVoice)
    int      note_   {-1};
    float    vel_    {0.f};
    float    phase_  {0.f};
    HELPERS::ctagADSREnv amp_env_;
    // rackgen: atomic param members
    // rackgen:hppMembers
		atomic<int16_t> detune, spread, saws, sub_lvl, sub_oct, cutoff, reso, f_amt, attack, decay, sustain, release, f_a, f_d, f_s, f_r, vel, octave;
	// rackgen:hppMembers
};
