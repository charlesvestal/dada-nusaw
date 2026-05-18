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

// Topology-preserving SVF (Vadim Zavalishin), lowpass tap.
// g = tan(π · fc / fs), k = 1/Q (set k near 0 for high resonance).
struct Svf2 {
    float ic1eq {0.f};
    float ic2eq {0.f};
    void  reset() { ic1eq = 0.f; ic2eq = 0.f; }
    float lp(float x, float g, float k) {
        const float a1 = 1.f / (1.f + g * (g + k));
        const float v3 = x - ic2eq;
        const float v1 = a1 * (ic1eq + g * v3);
        const float v2 = ic2eq + g * v1;
        ic1eq = 2.f * v1 - ic1eq;
        ic2eq = 2.f * v2 - ic2eq;
        return v2;  // lowpass output
    }
};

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

        // Task 11: per-saw analog pitch drift state (one-pole LPF over white noise).
        // Matches NuSaw nusaw_engine.h:58-59 (`float drift[NSAW_MAX_OSC_VOICES]`).
        // Reset to 0.f on every note-on (NuSaw nusaw_engine.cpp:260-264).
        float drift[9] {0};

        // Task 8: per-saw constant-power pan gains, recomputed per block.
        float pan_L[9] {0};
        float pan_R[9] {0};

        HELPERS::ctagADSREnv amp_env;
        HELPERS::ctagADSREnv filt_env;   // declared now; Task 9 will wire it

        // Task 9: per-voice, per-channel SVF (state-variable filter), lowpass tap.
        Svf2 filter_L_;
        Svf2 filter_R_;

        // Task 12: per-voice, per-channel 1-pole DC-blocking HPF state.
        // NuSaw nusaw_engine.h:65-66 — applied between osc-mix and SVF.
        // y[n] = x[n] - x[n-1] + R * y[n-1], R = HPF_R = 0.99715 (~20Hz at 44.1k).
        float hpf_x_L {0.f}, hpf_y_L {0.f};
        float hpf_x_R {0.f}, hpf_y_R {0.f};
    };

    std::array<NusawVoice, 4> voices_;

    int allocateVoice();

    // PolyBLEP-corrected sawtooth oscillator.
    // Returns one sample in [-1, +1] and advances `phase` by `dphase`.
    // 2-sample PolyBLEP residual for saw wrap (+1 -> -1 at phase=0):
    //   leading branch  (t < dphase):       corrects the post-wrap sample
    //   trailing branch (t > 1 - dphase):   corrects the pre-wrap sample
    static inline float polyBlepSaw(float &phase, float dphase) {
        float t = phase;
        float naive = 2.f * t - 1.f;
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

    // rackgen: atomic param members
    // rackgen:hppMembers
		atomic<int16_t> detune, spread, saws, sub_lvl, sub_oct, cutoff, reso, f_amt, attack, decay, sustain, release, f_a, f_d, f_s, f_r, vel, octave;
	// rackgen:hppMembers
};
