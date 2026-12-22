// SPDX-License-Identifier: BSD-2-Clause
#pragma once
#include "Parameters.h"
#include <sfizz.hpp>
#include <algorithm>
#include <cmath>

namespace trial {

// sfizz playing a small built-in instrument, so that the trial makes sound
// without any file.
class TrialSynth {
public:
    TrialSynth()
    {
        synth_.loadSfzString("/trial.sfz", kSfz);
        for (int i = 0; i < kNumParams; ++i)
            setParam(0, i, kParams[i].def);
    }

    void prepare(double sampleRate, int maxBlock)
    {
        synth_.setSampleRate(static_cast<float>(sampleRate));
        synth_.setSamplesPerBlock(maxBlock);
    }

    void setParam(int delay, int index, float value) noexcept
    {
        const ParamInfo& info = kParams[index];
        value = std::clamp(value, info.min, info.max);
        if (index == kVolume)
            synth_.setVolume(value);
        else
            synth_.hdcc(delay, info.cc, (value - info.min) / (info.max - info.min));
    }

    void note(int delay, int key, float velocity) noexcept
    {
        if (velocity > 0.0f)
            synth_.hdNoteOn(delay, key, velocity);
        else
            synth_.hdNoteOff(delay, key, 0.0f);
    }

    void render(float* left, float* right, int frames) noexcept
    {
        float* outputs[2] = { left, right };
        synth_.renderBlock(outputs, frames, 1);
    }

    int voices() const noexcept { return synth_.getNumActiveVoices(); }
    void allSoundOff() noexcept { synth_.allSoundOff(); }

    // Highest sample of the block, or a slowly falling previous value.
    static float follow(float previous, const float* samples, int frames, double sampleRate) noexcept
    {
        float peak = previous * std::exp(-frames / static_cast<float>(0.3 * sampleRate));
        for (int i = 0; i < frames; ++i)
            peak = std::max(peak, std::abs(samples[i]));
        return peak < 1e-5f ? 0.0f : peak;
    }

private:
    static constexpr const char* kSfz = R"(
<global>
volume=-14 pan=-100 pan_oncc10=200
fil_type=lpf_2p cutoff=60 cutoff_oncc74=9600 resonance_oncc71=24
ampeg_attack=0.002 ampeg_attack_oncc73=2
ampeg_decay=0.05 ampeg_decay_oncc75=3
ampeg_sustain=0 ampeg_sustain_oncc79=100
ampeg_release=0.02 ampeg_release_oncc72=3
lfo01_freq=1 lfo01_freq_oncc76=9 lfo01_pitch_oncc1=100
amp_veltrack=0 amp_veltrack_oncc23=100
<group> locc20=0 hicc20=21
<region> sample=*sine
<region> sample=*sine tune_oncc94=50
<group> locc20=22 hicc20=63
<region> sample=*triangle
<region> sample=*triangle tune_oncc94=50
<group> locc20=64 hicc20=105
<region> sample=*square
<region> sample=*square tune_oncc94=50
<group> locc20=106 hicc20=127
<region> sample=*saw
<region> sample=*saw tune_oncc94=50
<group>
<region> sample=*sine transpose=-12 amplitude=0 amplitude_oncc22=100
<region> sample=*noise amplitude=0 amplitude_oncc21=60
)";

    sfz::Sfizz synth_;
};

} // namespace trial
