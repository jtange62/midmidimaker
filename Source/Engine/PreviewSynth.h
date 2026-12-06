#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

namespace midmaker
{

// Clean, musical 24-voice electric-piano / felt-piano preview synth for timeline playback,
// interactive piano-roll auditioning, and optional Live MIDI monitoring.
class PreviewSynth
{
public:
    static constexpr int kMaxVoices = 24;

    PreviewSynth();

    void prepare(double sampleRate);
    void allNotesOff();

    void noteOn(int midiNote, float velocity, uint64_t tagId = 0);
    void noteOff(int midiNote, uint64_t tagId = 0);
    void setPitchBendSemitones(float semitones);

    void renderAdding(juce::AudioBuffer<float>& buffer, int startSample, int numSamples, float gain);

private:
    struct Voice
    {
        bool active = false;
        bool releasing = false;
        int midiNote = 60;
        uint64_t tagId = 0;
        float velocity = 0.0f;
        double phase = 0.0;
        double baseFreqHz = 440.0;
        float env = 0.0f;
        float harmonicEnv = 0.0f;
        float panL = 0.707f;
        float panR = 0.707f;
        uint64_t age = 0;
    };

    double sampleRate = 44100.0;
    float pitchBendRatio = 1.0f;
    uint64_t voiceCounter = 0;
    std::array<Voice, kMaxVoices> voices {};
};

} // namespace midmaker
