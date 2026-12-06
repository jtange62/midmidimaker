#pragma once

#include "../Model/NoteEvent.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cstdint>

namespace midmaker
{

// Clean, musical 24-voice preview synth with two modes:
// - Melodic Mode: warm electric-piano / felt-piano harmonic synth
// - Drum Mode: synthesized hybrid 808/acoustic GM Drum Kit (Kick, Snare, Clap, Toms, Hats, Crash, Ride)
class PreviewSynth
{
public:
    static constexpr int kMaxVoices = 24;

    PreviewSynth();

    void prepare(double sampleRate);
    void allNotesOff();
    void setDrumMode(bool enabled) noexcept { drumMode = enabled; }
    bool isDrumMode() const noexcept { return drumMode; }

    void noteOn(int midiNote, float velocity, uint64_t tagId = 0);
    void noteOff(int midiNote, uint64_t tagId = 0);
    void setPitchBendSemitones(float semitones);

    void renderAdding(juce::AudioBuffer<float>& buffer, int startSample, int numSamples, float gain);

private:
    struct Voice
    {
        bool active = false;
        bool releasing = false;
        bool isDrum = false;
        int midiNote = 60;
        uint64_t tagId = 0;
        float velocity = 0.0f;
        double phase = 0.0;
        double phase2 = 0.0;
        double baseFreqHz = 440.0;
        float env = 0.0f;
        float harmonicEnv = 0.0f;
        float timeSec = 0.0f;
        float lpState = 0.0f;
        float hpPrevIn = 0.0f;
        float hpPrevOut = 0.0f;
        float panL = 0.707f;
        float panR = 0.707f;
        uint64_t age = 0;
    };

    float nextNoiseSample() noexcept;
    float renderDrumVoice(Voice& v) noexcept;

    double sampleRate = 44100.0;
    float pitchBendRatio = 1.0f;
    bool drumMode = false;
    uint64_t voiceCounter = 0;
    uint32_t rngState = 0x12345678u;
    std::array<Voice, kMaxVoices> voices {};
};

} // namespace midmaker
