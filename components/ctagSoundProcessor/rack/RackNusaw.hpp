/***************
TBD-16 — GrooveBoxRack synth machine template (used by rackgen.js).

Replace RackNusaw with your class name and fill in the DSP in Process().
SPDX-License-Identifier: GPL-3.0-only
***************/

#pragma once

#include <array>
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
    struct NusawVoice {
        int      note  {-1};
        float    vel   {0.f};
        bool     gate  {false};
        uint32_t age   {0};

        // up to 9 saws (Task 6 uses [1..N]); Task 4/5 only need [0]
        float saw_phase[9] {0};
        float sub_phase    {0.f};

        HELPERS::ctagADSREnv amp_env;
        HELPERS::ctagADSREnv filt_env;   // declared now; Task 9 will wire it
    };

    std::array<NusawVoice, 4> voices_;

    int findVoiceForNote(int n) const;
    int allocateVoice();

    // rackgen: atomic param members
    // rackgen:hppMembers
		atomic<int16_t> detune, spread, saws, sub_lvl, sub_oct, cutoff, reso, f_amt, attack, decay, sustain, release, f_a, f_d, f_s, f_r, vel, octave;
	// rackgen:hppMembers
};
