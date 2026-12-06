#include "PreviewSynth.h"

#include <algorithm>
#include <cmath>

namespace midmaker
{

namespace
{
constexpr double kTwoPi = 6.28318530717958647692;
}

PreviewSynth::PreviewSynth() = default;

void PreviewSynth::prepare(double sr)
{
    sampleRate = (sr > 8000.0) ? sr : 44100.0;
    allNotesOff();
}

void PreviewSynth::allNotesOff()
{
    for (auto& v : voices)
    {
        v.active = false;
        v.releasing = false;
        v.env = 0.0f;
        v.harmonicEnv = 0.0f;
    }
    pitchBendRatio = 1.0f;
}

void PreviewSynth::setPitchBendSemitones(float semitones)
{
    pitchBendRatio = std::pow(2.0f, std::clamp(semitones, -12.0f, 12.0f) / 12.0f);
}

void PreviewSynth::noteOn(int midiNote, float velocity, uint64_t tagId)
{
    // Steal same note or oldest/quietest voice
    Voice* chosen = nullptr;
    for (auto& v : voices)
    {
        if (!v.active)
        {
            chosen = &v;
            break;
        }
    }

    if (chosen == nullptr)
    {
        chosen = &voices[0];
        for (auto& v : voices)
        {
            if (v.releasing && !chosen->releasing)
            {
                chosen = &v;
            }
            else if (v.age < chosen->age)
            {
                chosen = &v;
            }
        }
    }

    chosen->active = true;
    chosen->releasing = false;
    chosen->midiNote = std::clamp(midiNote, 0, 127);
    chosen->tagId = tagId;
    chosen->velocity = std::clamp(velocity, 0.05f, 1.0f);
    chosen->phase = 0.0;
    chosen->baseFreqHz = 440.0 * std::pow(2.0, (static_cast<double>(chosen->midiNote) - 69.0) / 12.0);
    chosen->env = 0.0f;
    chosen->harmonicEnv = 1.0f;
    chosen->age = ++voiceCounter;

    // Gentle stereo width across the keyboard (low notes slightly left, high notes slightly right)
    const float pan = std::clamp((static_cast<float>(chosen->midiNote) - 60.0f) / 48.0f, -0.45f, 0.45f);
    const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
    chosen->panL = std::cos(angle);
    chosen->panR = std::sin(angle);
}

void PreviewSynth::noteOff(int midiNote, uint64_t tagId)
{
    for (auto& v : voices)
    {
        if (!v.active || v.releasing)
            continue;
        if (v.midiNote == midiNote && (tagId == 0 || v.tagId == tagId))
            v.releasing = true;
    }
}

void PreviewSynth::renderAdding(juce::AudioBuffer<float>& buffer, int startSample, int numSamples, float gain)
{
    if (numSamples <= 0 || gain <= 1e-5f)
        return;

    const int numCh = buffer.getNumChannels();
    if (numCh <= 0)
        return;

    float* left = buffer.getWritePointer(0, startSample);
    float* right = (numCh > 1) ? buffer.getWritePointer(1, startSample) : nullptr;

    const float attackStep = 1.0f / static_cast<float>(std::max(1.0, sampleRate * 0.004));
    const float sustainDecay = std::exp(-1.0f / static_cast<float>(sampleRate * 1.45));
    const float releaseDecay = std::exp(-1.0f / static_cast<float>(sampleRate * 0.085));
    const float harmonicDecay = std::exp(-1.0f / static_cast<float>(sampleRate * 0.28));

    for (int i = 0; i < numSamples; ++i)
    {
        float mixL = 0.0f;
        float mixR = 0.0f;

        for (auto& v : voices)
        {
            if (!v.active)
                continue;

            if (!v.releasing)
            {
                if (v.env < 1.0f)
                {
                    v.env += attackStep;
                    if (v.env > 1.0f)
                        v.env = 1.0f;
                }
                else
                {
                    v.env *= sustainDecay;
                }
            }
            else
            {
                v.env *= releaseDecay;
                if (v.env < 1e-4f)
                {
                    v.active = false;
                    v.releasing = false;
                    continue;
                }
            }

            v.harmonicEnv *= harmonicDecay;

            const double freq = v.baseFreqHz * static_cast<double>(pitchBendRatio);
            const double phaseInc = kTwoPi * freq / sampleRate;
            v.phase += phaseInc;
            if (v.phase >= kTwoPi)
                v.phase -= kTwoPi;

            // Warm electric-piano / felt-piano tone: fundamental + soft 2nd/3rd/4th harmonics
            const float bright = v.velocity * (0.25f + 0.75f * v.harmonicEnv);
            const float s1 = static_cast<float>(std::sin(v.phase));
            const float s2 = static_cast<float>(std::sin(2.0 * v.phase)) * (0.28f * bright);
            const float s3 = static_cast<float>(std::sin(3.0 * v.phase)) * (0.11f * bright);
            const float s4 = static_cast<float>(std::sin(4.0 * v.phase)) * (0.04f * bright * v.harmonicEnv);

            const float sample = (s1 + s2 + s3 + s4) * v.env * v.velocity * 0.24f;
            mixL += sample * v.panL;
            mixR += sample * v.panR;
        }

        // Gentle soft saturation so dense chords never clip
        const float outL = std::tanh(mixL * 1.15f) * gain;
        const float outR = std::tanh(mixR * 1.15f) * gain;

        left[i] += outL;
        if (right != nullptr)
            right[i] += outR;
    }
}

} // namespace midmaker
