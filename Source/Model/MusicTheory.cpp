#include "MusicTheory.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace midmaker
{

namespace
{
constexpr const char* kPitchNames[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

// Bitmasks for pitch classes 0..11 relative to root
uint16_t scaleMask(ScaleType scale)
{
    switch (scale)
    {
        case ScaleType::Chromatic:       return 0b111111111111;
        case ScaleType::Major:           return (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11);
        case ScaleType::Minor:           return (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10);
        case ScaleType::Dorian:          return (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10);
        case ScaleType::Phrygian:        return (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10);
        case ScaleType::Lydian:          return (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11);
        case ScaleType::Mixolydian:      return (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10);
        case ScaleType::PentatonicMajor: return (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9);
        case ScaleType::PentatonicMinor: return (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10);
        case ScaleType::Blues:           return (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10);
        case ScaleType::HarmonicMinor:   return (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11);
    }
    return 0b111111111111;
}

// Krumhansl-Kessler tonal profiles
constexpr std::array<double, 12> kMajorProfile = {
    6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88
};
constexpr std::array<double, 12> kMinorProfile = {
    6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17
};

double pearsonCorrelation(const std::array<double, 12>& x, const std::array<double, 12>& y, int shift)
{
    double meanX = 0.0, meanY = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        meanX += x[static_cast<size_t>(i)];
        meanY += y[static_cast<size_t>(i)];
    }
    meanX /= 12.0;
    meanY /= 12.0;

    double num = 0.0, denX = 0.0, denY = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        const double dx = x[static_cast<size_t>((i + shift) % 12)] - meanX;
        const double dy = y[static_cast<size_t>(i)] - meanY;
        num += dx * dy;
        denX += dx * dx;
        denY += dy * dy;
    }

    const double denom = std::sqrt(denX * denY);
    return (denom > 1e-12) ? (num / denom) : 0.0;
}
} // namespace

juce::String MusicTheory::pitchClassName(int pitchClass)
{
    const int idx = ((pitchClass % 12) + 12) % 12;
    return kPitchNames[idx];
}

juce::String MusicTheory::midiNoteName(int midiNote)
{
    const int clamped = std::clamp(midiNote, 0, 127);
    const int octave = (clamped / 12) - 1;
    return juce::String(kPitchNames[clamped % 12]) + juce::String(octave);
}

juce::String MusicTheory::scaleName(ScaleType scale)
{
    switch (scale)
    {
        case ScaleType::Chromatic:       return "Chromatic (Off)";
        case ScaleType::Major:           return "Major";
        case ScaleType::Minor:           return "Natural Minor";
        case ScaleType::Dorian:          return "Dorian";
        case ScaleType::Phrygian:        return "Phrygian";
        case ScaleType::Lydian:          return "Lydian";
        case ScaleType::Mixolydian:      return "Mixolydian";
        case ScaleType::PentatonicMajor: return "Major Pentatonic";
        case ScaleType::PentatonicMinor: return "Minor Pentatonic";
        case ScaleType::Blues:           return "Blues";
        case ScaleType::HarmonicMinor:   return "Harmonic Minor";
    }
    return "Chromatic (Off)";
}

juce::String MusicTheory::quantizeGridName(QuantizeGrid grid)
{
    switch (grid)
    {
        case QuantizeGrid::Off:              return "Off";
        case QuantizeGrid::Quarter:          return "1/4";
        case QuantizeGrid::Eighth:           return "1/8";
        case QuantizeGrid::Sixteenth:        return "1/16";
        case QuantizeGrid::ThirtySecond:     return "1/32";
        case QuantizeGrid::EighthTriplet:    return "1/8T";
        case QuantizeGrid::SixteenthTriplet: return "1/16T";
    }
    return "Off";
}

double MusicTheory::quantizeStepBeats(QuantizeGrid grid)
{
    switch (grid)
    {
        case QuantizeGrid::Off:              return 0.0;
        case QuantizeGrid::Quarter:          return 1.0;
        case QuantizeGrid::Eighth:           return 0.5;
        case QuantizeGrid::Sixteenth:        return 0.25;
        case QuantizeGrid::ThirtySecond:     return 0.125;
        case QuantizeGrid::EighthTriplet:    return 1.0 / 3.0;
        case QuantizeGrid::SixteenthTriplet: return 1.0 / 6.0;
    }
    return 0.0;
}

bool MusicTheory::isNoteInScale(int midiNote, int root, ScaleType scale)
{
    if (scale == ScaleType::Chromatic)
        return true;
    const int rel = (((midiNote - root) % 12) + 12) % 12;
    return (scaleMask(scale) & (1u << rel)) != 0;
}

int MusicTheory::snapNoteToScale(int midiNote, int root, ScaleType scale)
{
    if (scale == ScaleType::Chromatic || isNoteInScale(midiNote, root, scale))
        return std::clamp(midiNote, 21, 108);

    for (int delta = 1; delta <= 6; ++delta)
    {
        if (midiNote - delta >= 21 && isNoteInScale(midiNote - delta, root, scale))
            return midiNote - delta;
        if (midiNote + delta <= 108 && isNoteInScale(midiNote + delta, root, scale))
            return midiNote + delta;
    }
    return std::clamp(midiNote, 21, 108);
}

DetectedKey MusicTheory::detectKey(const std::vector<NoteEvent>& notes)
{
    DetectedKey best;
    if (notes.empty())
        return best;

    std::array<double, 12> histogram {};
    double totalWeight = 0.0;
    for (const auto& n : notes)
    {
        const double weight = std::max(0.02, n.durationSec) * std::max(0.1, static_cast<double>(n.velocity));
        histogram[static_cast<size_t>(((n.midiNote % 12) + 12) % 12)] += weight;
        totalWeight += weight;
    }

    if (totalWeight <= 1e-9)
        return best;

    double bestCorr = -2.0;
    for (int root = 0; root < 12; ++root)
    {
        const double majCorr = pearsonCorrelation(histogram, kMajorProfile, root);
        if (majCorr > bestCorr)
        {
            bestCorr = majCorr;
            best.root = root;
            best.scale = ScaleType::Major;
        }
        const double minCorr = pearsonCorrelation(histogram, kMinorProfile, root);
        if (minCorr > bestCorr)
        {
            bestCorr = minCorr;
            best.root = root;
            best.scale = ScaleType::Minor;
        }
    }

    best.confidence = static_cast<float>(std::clamp((bestCorr + 1.0) * 0.5, 0.0, 1.0));
    return best;
}

std::vector<NoteEvent> MusicTheory::applyPostProcessing(
    const std::vector<NoteEvent>& inputNotes,
    const PostProcessSettings& settings)
{
    std::vector<NoteEvent> out = inputNotes;
    const double safeBpm = std::clamp(settings.bpm, 20.0, 300.0);
    const double stepBeats = quantizeStepBeats(settings.quantizeGrid);
    const double stepSec = (stepBeats > 0.0) ? (stepBeats * 60.0 / safeBpm) : 0.0;
    const double strength = std::clamp(static_cast<double>(settings.quantizeStrength), 0.0, 1.0);

    for (auto& n : out)
    {
        int pitch = std::clamp(n.midiNote + settings.transposeSemitones, 21, 108);
        if (settings.snapToScale && settings.scaleType != ScaleType::Chromatic)
            pitch = snapNoteToScale(pitch, settings.scaleRoot, settings.scaleType);
        n.midiNote = pitch;

        if (stepSec > 0.0 && strength > 0.0)
        {
            const double snappedStart = std::round(n.startSec / stepSec) * stepSec;
            const double newStart = std::max(0.0, n.startSec + (snappedStart - n.startSec) * strength);
            const double snappedDur = std::max(stepSec * 0.5, std::round(n.durationSec / stepSec) * stepSec);
            const double newDur = std::max(0.025, n.durationSec + (snappedDur - n.durationSec) * (strength * 0.65));
            n.startSec = newStart;
            n.durationSec = newDur;
        }
    }

    // Sort by start time then pitch, and prevent exact overlaps on identical pitch
    std::sort(out.begin(), out.end(), [](const NoteEvent& a, const NoteEvent& b) {
        if (std::abs(a.startSec - b.startSec) > 1e-6)
            return a.startSec < b.startSec;
        return a.midiNote < b.midiNote;
    });

    for (size_t i = 0; i < out.size(); ++i)
    {
        for (size_t j = i + 1; j < out.size(); ++j)
        {
            if (out[j].midiNote == out[i].midiNote)
            {
                if (out[j].startSec < out[i].endSec())
                {
                    const double trimmed = out[j].startSec - out[i].startSec - 0.005;
                    out[i].durationSec = std::max(0.02, trimmed);
                }
                break;
            }
        }
    }

    return out;
}

juce::MidiFile MusicTheory::buildMidiFile(
    const std::vector<NoteEvent>& notes,
    double bpm,
    bool includePitchBends)
{
    constexpr int kPpq = 960;
    const double safeBpm = std::clamp(bpm, 20.0, 300.0);
    const double ticksPerSec = (safeBpm / 60.0) * static_cast<double>(kPpq);

    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote(kPpq);

    juce::MidiMessageSequence track;

    // Tempo & time signature meta events at tick 0
    const int microsecondsPerQuarter = static_cast<int>(std::round(60000000.0 / safeBpm));
    track.addEvent(juce::MidiMessage::tempoMetaEvent(microsecondsPerQuarter), 0.0);
    track.addEvent(juce::MidiMessage::timeSignatureMetaEvent(4, 4), 0.0);
    track.addEvent(juce::MidiMessage::textMetaEvent(3, "MidMaker AI Transcription"), 0.0);

    // Check if notes overlap (if polyphonic, avoid pitch-bend collisions across simultaneous notes on channel 1
    // by writing pitch bends only on non-overlapping mono spans, or channel-rotating if desired).
    // Standard DAWs expect all notes on channel 1 for single piano-roll clips.
    constexpr int kChannel = 1;
    // Set pitch bend range RPN to +/- 2 semitones at tick 0
    if (includePitchBends)
    {
        track.addEvent(juce::MidiMessage::controllerEvent(kChannel, 101, 0), 0.0);
        track.addEvent(juce::MidiMessage::controllerEvent(kChannel, 100, 0), 0.0);
        track.addEvent(juce::MidiMessage::controllerEvent(kChannel, 6, 2), 0.0);
        track.addEvent(juce::MidiMessage::controllerEvent(kChannel, 38, 0), 0.0);
        track.addEvent(juce::MidiMessage::pitchWheel(kChannel, 8192), 0.0);
    }

    // Determine which notes overlap with other notes so we only emit clean pitch bends on non-overlapping segments
    std::vector<NoteEvent> sorted = notes;
    std::sort(sorted.begin(), sorted.end(), [](const NoteEvent& a, const NoteEvent& b) {
        return a.startSec < b.startSec;
    });

    for (size_t i = 0; i < sorted.size(); ++i)
    {
        const auto& n = sorted[i];
        const int noteNum = std::clamp(n.midiNote, 0, 127);
        const auto vel = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(n.velocity * 127.0f)), 1, 127));
        const double startTick = std::max(0.0, n.startSec * ticksPerSec);
        const double endTick = std::max(startTick + 10.0, n.endSec() * ticksPerSec);

        track.addEvent(juce::MidiMessage::noteOn(kChannel, noteNum, vel), startTick);
        track.addEvent(juce::MidiMessage::noteOff(kChannel, noteNum, static_cast<uint8_t>(0)), endTick);

        if (includePitchBends && !n.pitchBends.empty())
        {
            bool overlapsOther = false;
            for (size_t j = 0; j < sorted.size(); ++j)
            {
                if (i == j)
                    continue;
                if (sorted[j].startSec < n.endSec() - 0.005 && sorted[j].endSec() > n.startSec + 0.005)
                {
                    overlapsOther = true;
                    break;
                }
            }

            if (!overlapsOther)
            {
                const size_t count = n.pitchBends.size();
                const double tickStep = (endTick - startTick) / static_cast<double>(std::max<size_t>(1, count));
                int lastWheel = -1;
                for (size_t b = 0; b < count; ++b)
                {
                    // Each Basic Pitch contour bin = 1/3 semitone. +/- 2 semitones = +/- 6 bins = +/- 8192 wheel units
                    const double semitones = static_cast<double>(n.pitchBends[b]) / 3.0;
                    const double normalized = std::clamp(semitones / 2.0, -1.0, 1.0);
                    const int wheel = std::clamp(static_cast<int>(std::round(8192.0 + normalized * 8191.0)), 0, 16383);
                    if (wheel != lastWheel)
                    {
                        track.addEvent(juce::MidiMessage::pitchWheel(kChannel, wheel), startTick + tickStep * static_cast<double>(b));
                        lastWheel = wheel;
                    }
                }
                track.addEvent(juce::MidiMessage::pitchWheel(kChannel, 8192), endTick);
            }
        }
    }

    track.sort();
    track.updateMatchedPairs();
    midiFile.addTrack(track);
    return midiFile;
}

bool MusicTheory::writeMidiFile(
    const std::vector<NoteEvent>& notes,
    double bpm,
    bool includePitchBends,
    const juce::File& targetFile)
{
    auto midiFile = buildMidiFile(notes, bpm, includePitchBends);
    if (targetFile.existsAsFile())
        targetFile.deleteFile();

    juce::FileOutputStream stream(targetFile);
    if (!stream.openedOk())
        return false;

    return midiFile.writeTo(stream, 0);
}

} // namespace midmaker
