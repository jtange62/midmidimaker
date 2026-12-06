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

float PreviewSynth::nextNoiseSample() noexcept
{
    // Fast xorshift32 white noise in [-1, 1]
    uint32_t x = rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState = x;
    return static_cast<float>(static_cast<int32_t>(x)) * (1.0f / 2147483648.0f);
}

void PreviewSynth::noteOn(int midiNote, float velocity, uint64_t tagId)
{
    // In drum mode, Closed Hi-Hat chokes any ringing Open Hi-Hat
    if (drumMode && midiNote == DrumNotes::ClosedHat)
    {
        for (auto& v : voices)
            if (v.active && v.isDrum && v.midiNote == DrumNotes::OpenHat)
                v.releasing = true;
    }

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
                chosen = &v;
            else if (v.age < chosen->age)
                chosen = &v;
        }
    }

    chosen->active = true;
    chosen->releasing = false;
    chosen->isDrum = drumMode;
    chosen->midiNote = std::clamp(midiNote, 0, 127);
    chosen->tagId = tagId;
    chosen->velocity = std::clamp(velocity, 0.05f, 1.0f);
    chosen->phase = 0.0;
    chosen->phase2 = 0.0;
    chosen->baseFreqHz = 440.0 * std::pow(2.0, (static_cast<double>(chosen->midiNote) - 69.0) / 12.0);
    chosen->env = drumMode ? 1.0f : 0.0f;
    chosen->harmonicEnv = 1.0f;
    chosen->timeSec = 0.0f;
    chosen->lpState = 0.0f;
    chosen->hpPrevIn = 0.0f;
    chosen->hpPrevOut = 0.0f;
    chosen->age = ++voiceCounter;

    float pan = 0.0f;
    if (drumMode)
    {
        switch (chosen->midiNote)
        {
            case DrumNotes::ClosedHat:
            case DrumNotes::OpenHat:   pan = -0.22f; break;
            case DrumNotes::LowTom:    pan =  0.24f; break;
            case DrumNotes::HighTom:   pan = -0.18f; break;
            case DrumNotes::Crash:     pan = -0.30f; break;
            case DrumNotes::Ride:      pan =  0.30f; break;
            default:                   pan =  0.0f;  break;
        }
    }
    else
    {
        pan = std::clamp((static_cast<float>(chosen->midiNote) - 60.0f) / 48.0f, -0.45f, 0.45f);
    }

    const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
    chosen->panL = std::cos(angle);
    chosen->panR = std::sin(angle);
}

void PreviewSynth::noteOff(int midiNote, uint64_t tagId)
{
    for (auto& v : voices)
    {
        if (!v.active || v.releasing || v.isDrum)
            continue; // Drum hits play out their natural percussive envelope
        if (v.midiNote == midiNote && (tagId == 0 || v.tagId == tagId))
            v.releasing = true;
    }
}

float PreviewSynth::renderDrumVoice(Voice& v) noexcept
{
    const float dt = 1.0f / static_cast<float>(sampleRate);
    const float t = v.timeSec;
    v.timeSec += dt;

    auto highpass = [&](float in, float alpha) {
        const float out = alpha * (v.hpPrevOut + in - v.hpPrevIn);
        v.hpPrevIn = in;
        v.hpPrevOut = out;
        return out;
    };

    float out = 0.0f;

    switch (v.midiNote)
    {
        case DrumNotes::Kick:
        {
            // Punchy pitch-swept 808/acoustic kick
            const float freq = 48.0f + 130.0f * std::exp(-t * 36.0f);
            v.phase += kTwoPi * freq / sampleRate;
            const float body = static_cast<float>(std::sin(v.phase)) * std::exp(-t * 9.5f);
            const float click = nextNoiseSample() * std::exp(-t * 190.0f) * 0.35f;
            out = (body * 0.95f + click) * 0.85f;
            if (t > 0.42f) v.active = false;
            break;
        }

        case DrumNotes::Snare:
        case DrumNotes::Clap:
        {
            const bool isClap = (v.midiNote == DrumNotes::Clap);
            const float freq = isClap ? 240.0f : (175.0f + 65.0f * std::exp(-t * 55.0f));
            v.phase += kTwoPi * freq / sampleRate;
            const float body = static_cast<float>(std::sin(v.phase)) * std::exp(-t * 20.0f) * (isClap ? 0.25f : 0.65f);
            const float noise = highpass(nextNoiseSample(), 0.72f);
            const float clapBurst = isClap ? (1.0f + 0.6f * std::sin(t * 260.0f)) : 1.0f;
            const float wire = noise * std::exp(-t * (isClap ? 18.0f : 15.0f)) * 0.72f * clapBurst;
            out = (body + wire) * 0.70f;
            if (t > 0.32f) v.active = false;
            break;
        }

        case DrumNotes::ClosedHat:
        case DrumNotes::OpenHat:
        {
            const bool open = (v.midiNote == DrumNotes::OpenHat);
            const float noise = highpass(nextNoiseSample(), 0.88f);
            v.phase += kTwoPi * 3410.0 / sampleRate;
            v.phase2 += kTwoPi * 5180.0 / sampleRate;
            const float metal = static_cast<float>(std::sin(v.phase) * std::sin(v.phase2)) * 0.35f;
            const float decay = v.releasing ? 45.0f : (open ? 6.5f : 38.0f);
            const float env = std::exp(-t * decay);
            out = (noise * 0.75f + metal) * env * 0.42f;
            if (env < 0.002f || t > 0.65f) v.active = false;
            break;
        }

        case DrumNotes::LowTom:
        case DrumNotes::HighTom:
        {
            const bool hi = (v.midiNote == DrumNotes::HighTom);
            const float base = hi ? 140.0f : 92.0f;
            const float freq = base + (base * 0.65f) * std::exp(-t * 24.0f);
            v.phase += kTwoPi * freq / sampleRate;
            const float body = static_cast<float>(std::sin(v.phase)) * std::exp(-t * 8.5f);
            const float attack = nextNoiseSample() * std::exp(-t * 140.0f) * 0.2f;
            out = (body + attack) * 0.75f;
            if (t > 0.45f) v.active = false;
            break;
        }

        case DrumNotes::Crash:
        case DrumNotes::Ride:
        default:
        {
            const bool crash = (v.midiNote == DrumNotes::Crash);
            const float noise = highpass(nextNoiseSample(), 0.84f);
            v.phase += kTwoPi * (crash ? 2870.0 : 4120.0) / sampleRate;
            v.phase2 += kTwoPi * (crash ? 4430.0 : 6290.0) / sampleRate;
            const float bell = static_cast<float>(std::sin(v.phase) + 0.5 * std::sin(v.phase2)) * (crash ? 0.22f : 0.38f);
            const float env = std::exp(-t * (crash ? 2.4f : 4.2f));
            out = (noise * (crash ? 0.7f : 0.45f) + bell) * env * 0.46f;
            if (env < 0.002f || t > 1.4f) v.active = false;
            break;
        }
    }

    return out * v.velocity;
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

            if (v.isDrum)
            {
                const float sample = renderDrumVoice(v);
                mixL += sample * v.panL;
                mixR += sample * v.panR;
                continue;
            }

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

            const float bright = v.velocity * (0.25f + 0.75f * v.harmonicEnv);
            const float s1 = static_cast<float>(std::sin(v.phase));
            const float s2 = static_cast<float>(std::sin(2.0 * v.phase)) * (0.28f * bright);
            const float s3 = static_cast<float>(std::sin(3.0 * v.phase)) * (0.11f * bright);
            const float s4 = static_cast<float>(std::sin(4.0 * v.phase)) * (0.04f * bright * v.harmonicEnv);

            const float sample = (s1 + s2 + s3 + s4) * v.env * v.velocity * 0.24f;
            mixL += sample * v.panL;
            mixR += sample * v.panR;
        }

        const float outL = std::tanh(mixL * 1.15f) * gain;
        const float outR = std::tanh(mixR * 1.15f) * gain;

        left[i] += outL;
        if (right != nullptr)
            right[i] += outR;
    }
}

} // namespace midmaker
