#include "MusicTheory.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace midmaker
{

namespace
{
constexpr const char* kPitchNamesSharp[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};
constexpr const char* kPitchNamesFlat[12] = {
    "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"
};

// Clockwise Circle of 5ths major pitch classes: C, G, D, A, E, B, F#, Db, Ab, Eb, Bb, F
constexpr std::array<int, 12> kFifthsMajorRoots = { 0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5 };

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

struct ChordTemplate
{
    const char* quality;
    bool isMinor;
    uint16_t mask;
    int toneCount;
    float complexityPenalty; // Slightly prefers clean triads over noisy extensions unless clearly present
};

const std::array<ChordTemplate, 10> kChordTemplates = {{
    { "",     false, (1 << 0) | (1 << 4) | (1 << 7),            3, 0.00f },
    { "m",    true,  (1 << 0) | (1 << 3) | (1 << 7),            3, 0.00f },
    { "7",    false, (1 << 0) | (1 << 4) | (1 << 7) | (1 << 10),4, 0.04f },
    { "maj7", false, (1 << 0) | (1 << 4) | (1 << 7) | (1 << 11),4, 0.04f },
    { "m7",   true,  (1 << 0) | (1 << 3) | (1 << 7) | (1 << 10),4, 0.04f },
    { "sus2", false, (1 << 0) | (1 << 2) | (1 << 7),            3, 0.06f },
    { "sus4", false, (1 << 0) | (1 << 5) | (1 << 7),            3, 0.06f },
    { "dim",  true,  (1 << 0) | (1 << 3) | (1 << 6),            3, 0.05f },
    { "aug",  false, (1 << 0) | (1 << 4) | (1 << 8),            3, 0.07f },
    { "5",    false, (1 << 0) | (1 << 7),                       2, 0.14f }
}};

} // namespace

juce::String MusicTheory::pitchClassName(int pitchClass, bool preferFlats)
{
    const int idx = ((pitchClass % 12) + 12) % 12;
    return preferFlats ? kPitchNamesFlat[idx] : kPitchNamesSharp[idx];
}

juce::String MusicTheory::midiNoteName(int midiNote)
{
    const int clamped = std::clamp(midiNote, 0, 127);
    const int octave = (clamped / 12) - 1;
    return juce::String(kPitchNamesSharp[clamped % 12]) + juce::String(octave);
}

juce::String MusicTheory::drumNoteName(int midiNote)
{
    switch (midiNote)
    {
        case DrumNotes::Kick:      return "Kick";
        case DrumNotes::Snare:     return "Snare";
        case DrumNotes::Clap:      return "Clap";
        case DrumNotes::ClosedHat: return "Closed HH";
        case DrumNotes::LowTom:    return "Low Tom";
        case DrumNotes::OpenHat:   return "Open HH";
        case DrumNotes::HighTom:   return "High Tom";
        case DrumNotes::Crash:     return "Crash";
        case DrumNotes::Ride:      return "Ride";
        default:                   return midiNoteName(midiNote);
    }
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

//==============================================================================
// Circle of 5ths helpers
int MusicTheory::circleOfFifthsMajorRoot(int index) noexcept
{
    return kFifthsMajorRoots[static_cast<size_t>(((index % 12) + 12) % 12)];
}

int MusicTheory::circleOfFifthsMinorRoot(int index) noexcept
{
    return relativeMinorRoot(circleOfFifthsMajorRoot(index));
}

int MusicTheory::rootToFifthsIndex(int pitchClass) noexcept
{
    const int pc = ((pitchClass % 12) + 12) % 12;
    for (int i = 0; i < 12; ++i)
        if (kFifthsMajorRoots[static_cast<size_t>(i)] == pc)
            return i;
    return 0;
}

int MusicTheory::relativeMinorRoot(int majorRoot) noexcept
{
    return (((majorRoot - 3) % 12) + 12) % 12;
}

int MusicTheory::relativeMajorRoot(int minorRoot) noexcept
{
    return (((minorRoot + 3) % 12) + 12) % 12;
}

bool MusicTheory::isChordDiatonicToKey(int chordRoot, bool chordIsMinor, int keyRoot, ScaleType keyScale) noexcept
{
    const bool minorKey = (keyScale == ScaleType::Minor || keyScale == ScaleType::HarmonicMinor
                           || keyScale == ScaleType::Dorian || keyScale == ScaleType::Phrygian
                           || keyScale == ScaleType::PentatonicMinor || keyScale == ScaleType::Blues);
    const int majKeyRoot = minorKey ? relativeMajorRoot(keyRoot) : (((keyRoot % 12) + 12) % 12);
    const int rel = (((chordRoot - majKeyRoot) % 12) + 12) % 12;

    // Diatonic triads of a major key (and its relative minor):
    // Major chords: I (0), IV (5), V (7)
    // Minor chords: ii (2), iii (4), vi (9)
    if (!chordIsMinor)
        return rel == 0 || rel == 5 || rel == 7;
    return rel == 2 || rel == 4 || rel == 9;
}

juce::String MusicTheory::romanNumeralForChord(int chordRoot, const std::string& quality, int keyRoot, ScaleType keyScale)
{
    const int rel = (((chordRoot - keyRoot) % 12) + 12) % 12;
    const bool isMinorLike = (!quality.empty() && (quality[0] == 'm' || quality == "dim")) && quality != "maj7";
    const bool minorKey = (keyScale == ScaleType::Minor || keyScale == ScaleType::HarmonicMinor);

    static constexpr const char* kUpperMajor[12] = {
        "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII"
    };
    static constexpr const char* kLowerMajor[12] = {
        "i", "bii", "ii", "biii", "iii", "iv", "#iv", "v", "bvi", "vi", "bvii", "vii"
    };
    static constexpr const char* kUpperMinor[12] = {
        "I", "bII", "II", "III", "#III", "IV", "#IV", "V", "VI", "#VI", "VII", "#VII"
    };
    static constexpr const char* kLowerMinor[12] = {
        "i", "bii", "ii", "iii", "#iii", "iv", "#iv", "v", "vi", "#vi", "vii", "#vii"
    };

    const char* base = minorKey
        ? (isMinorLike ? kLowerMinor[rel] : kUpperMinor[rel])
        : (isMinorLike ? kLowerMajor[rel] : kUpperMajor[rel]);

    juce::String out(base);
    if (quality == "dim")       out += "o";
    else if (quality == "aug")  out += "+";
    else if (quality == "7")    out += "7";
    else if (quality == "maj7") out += "maj7";
    else if (quality == "m7")   out += "7";
    else if (quality == "sus4") out += "sus4";
    else if (quality == "sus2") out += "sus2";
    return out;
}

std::vector<int> MusicTheory::buildTriadMidiNotes(int rootPitchClass, bool isMinor, int baseOctaveMidi)
{
    const int root = baseOctaveMidi + (((rootPitchClass % 12) + 12) % 12);
    return { root, root + (isMinor ? 3 : 4), root + 7 };
}

juce::String MusicTheory::describeChordQuality(const std::string& quality)
{
    if (quality.empty())   return "Major — bright, happy, and stable";
    if (quality == "m")    return "Minor — darker, emotional, or melancholic";
    if (quality == "7")    return "Dominant 7th — bluesy tension that pulls toward home";
    if (quality == "maj7") return "Major 7th — dreamy, lush, and jazzy";
    if (quality == "m7")   return "Minor 7th — smooth, warm, and mellow (R&B / lo-fi)";
    if (quality == "sus2") return "Sus2 — open and airy (neither strictly happy nor sad)";
    if (quality == "sus4") return "Sus4 — floating suspense that likes to resolve down";
    if (quality == "dim")  return "Diminished — dramatic, spooky tension";
    if (quality == "aug")  return "Augmented — mysterious, dreamy upward pull";
    if (quality == "5")    return "Power chord — punchy root + 5th (rock / metal)";
    return "Chord";
}

juce::String MusicTheory::chordNotesSummary(int rootPitchClass, const std::string& quality)
{
    const int r = ((rootPitchClass % 12) + 12) % 12;
    std::vector<int> intervals;
    if (quality.empty())        intervals = { 0, 4, 7 };
    else if (quality == "m")    intervals = { 0, 3, 7 };
    else if (quality == "7")    intervals = { 0, 4, 7, 10 };
    else if (quality == "maj7") intervals = { 0, 4, 7, 11 };
    else if (quality == "m7")   intervals = { 0, 3, 7, 10 };
    else if (quality == "sus2") intervals = { 0, 2, 7 };
    else if (quality == "sus4") intervals = { 0, 5, 7 };
    else if (quality == "dim")  intervals = { 0, 3, 6 };
    else if (quality == "aug")  intervals = { 0, 4, 8 };
    else if (quality == "5")    intervals = { 0, 7 };
    else                        intervals = { 0, 4, 7 };

    juce::StringArray names;
    for (int iv : intervals)
        names.add(pitchClassName(r + iv));
    return names.joinIntoString(" - ");
}

juce::String MusicTheory::describeChordRoleInKey(int chordRoot, bool chordIsMinor, int keyRoot, ScaleType keyScale)
{
    const bool minorKey = (keyScale == ScaleType::Minor || keyScale == ScaleType::HarmonicMinor
                           || keyScale == ScaleType::Dorian || keyScale == ScaleType::Phrygian
                           || keyScale == ScaleType::PentatonicMinor || keyScale == ScaleType::Blues);
    const int keyMajRoot = minorKey ? relativeMajorRoot(keyRoot) : (((keyRoot % 12) + 12) % 12);
    const int relToMaj = (((chordRoot - keyMajRoot) % 12) + 12) % 12;
    const juce::String homeName = pitchClassName(keyRoot) + (minorKey ? " Minor" : " Major");

    if (chordRoot == (((keyRoot % 12) + 12) % 12) && chordIsMinor == minorKey)
        return "HOME CHORD (Tonic): Feels settled and complete — great place to start or finish a phrase.";

    if (!chordIsMinor && relToMaj == 7)
        return "TENSION CHORD (V / Dominant): Pulls strongly back to " + homeName + " — classic turnaround!";

    if (!chordIsMinor && relToMaj == 5)
        return "LIFT CHORD (IV / Subdominant): Opens the song up with warmth — sounds great before V or back to Home.";

    if (!minorKey && chordIsMinor && relToMaj == 9)
        return "RELATIVE MINOR (vi): Uses the exact same notes as " + homeName + ", just with a sadder, deeper mood.";

    if (minorKey && !chordIsMinor && relToMaj == 0)
        return "RELATIVE MAJOR (III): Uses the exact same notes as " + homeName + ", lifting the mood bright and hopeful.";

    if (chordIsMinor && relToMaj == 2)
        return "STEPPING-STONE (ii): Smooth, thoughtful chord that naturally leads into V (classic ii -> V -> I).";

    if (chordIsMinor && relToMaj == 4)
        return "BRIDGE CHORD (iii): Bittersweet, dreamy color that connects nicely into vi or IV.";

    return "OUTSIDE " + homeName.toUpperCase() + " (Borrowed): Adds spicy, unexpected emotion or sets up a key change.";
}

juce::String MusicTheory::describeScale(ScaleType scale)
{
    switch (scale)
    {
        case ScaleType::Chromatic:       return "All 12 notes allowed (no scale restriction).";
        case ScaleType::Major:           return "Bright, happy, and classic pop/folk sound (do-re-mi).";
        case ScaleType::Minor:           return "Emotional, dark, or cinematic sound (most pop/hip-hop/rock).";
        case ScaleType::Dorian:          return "Cool, groovy minor with a brighter 6th (funk, neo-soul, Santana).";
        case ScaleType::Phrygian:        return "Exotic, tense Spanish / trap / metal minor flavor.";
        case ScaleType::Lydian:          return "Floating, magical movie-soundtrack major sound.";
        case ScaleType::Mixolydian:      return "Upbeat rock/blues major with a relaxed flat 7th.";
        case ScaleType::PentatonicMajor: return "5-note major scale — almost impossible to hit a wrong note!";
        case ScaleType::PentatonicMinor: return "5-note minor scale — go-to for guitar solos, R&B, and hip-hop.";
        case ScaleType::Blues:           return "Minor pentatonic + the gritty 'blue note' for soulful bends.";
        case ScaleType::HarmonicMinor:   return "Dramatic classical / neoclassical minor with strong pull to home.";
    }
    return {};
}

juce::String MusicTheory::describeChordEvent(const ChordEvent& chord, int keyRoot, ScaleType keyScale)
{
    juce::String tip = juce::String(chord.label);
    if (!chord.roman.empty())
        tip += " (" + juce::String(chord.roman) + ")";
    tip += "  |  Notes: " + chordNotesSummary(chord.root, chord.quality);
    tip += "\n" + describeChordQuality(chord.quality) + ".";
    if (chord.bassPitchClass >= 0)
        tip += " Played with " + pitchClassName(chord.bassPitchClass) + " as the lowest bass note.";
    tip += "\n" + describeChordRoleInKey(chord.root, chord.isMinor, keyRoot, keyScale);
    tip += "  (Click pill to hear!)";
    return tip;
}

//==============================================================================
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

//==============================================================================
std::vector<ChordEvent> MusicTheory::detectChords(
    const std::vector<NoteEvent>& notes,
    double bpm,
    int keyRoot,
    ScaleType keyScale)
{
    std::vector<ChordEvent> result;
    if (notes.empty())
        return result;

    const double safeBpm = std::clamp(bpm, 40.0, 240.0);
    const double beatSec = 60.0 / safeBpm;
    // Analyze in 1-beat musical windows (minimum 0.45s so fast arpeggios still group into chords)
    const double winSec = std::max(0.45, beatSec);

    double maxEnd = 0.0;
    for (const auto& n : notes)
        maxEnd = std::max(maxEnd, n.endSec());
    if (maxEnd <= 0.05)
        return result;

    const int numWindows = std::max(1, static_cast<int>(std::ceil(maxEnd / winSec)));
    const bool preferFlats = (keyRoot == 5 || keyRoot == 10 || keyRoot == 3 || keyRoot == 8 || keyRoot == 1);

    for (int w = 0; w < numWindows; ++w)
    {
        const double t0 = static_cast<double>(w) * winSec;
        const double t1 = std::min(maxEnd, t0 + winSec);

        std::array<double, 12> pcEnergy {};
        double totalEnergy = 0.0;
        int lowestMidi = 128;
        int distinctPcs = 0;

        for (const auto& n : notes)
        {
            const double ov0 = std::max(t0, n.startSec);
            const double ov1 = std::min(t1, n.endSec());
            if (ov1 <= ov0 + 1e-4)
                continue;

            const double dur = ov1 - ov0;
            const double bassWeight = (n.midiNote < 55) ? 1.35 : 1.0;
            const double energy = dur * std::max(0.15, static_cast<double>(n.velocity)) * bassWeight;
            const int pc = ((n.midiNote % 12) + 12) % 12;
            pcEnergy[static_cast<size_t>(pc)] += energy;
            totalEnergy += energy;

            if (n.midiNote < lowestMidi && dur > 0.06)
                lowestMidi = n.midiNote;
        }

        if (totalEnergy < 0.05)
            continue;

        for (double e : pcEnergy)
            if (e > totalEnergy * 0.08)
                ++distinctPcs;

        // Require at least 2 distinct pitch classes to label a chord (avoids noise on single passing notes)
        if (distinctPcs < 2)
            continue;

        const int bassPc = (lowestMidi < 128) ? (lowestMidi % 12) : -1;

        double bestScore = -1e9;
        int bestRoot = 0;
        const ChordTemplate* bestTpl = &kChordTemplates[0];

        for (int root = 0; root < 12; ++root)
        {
            for (const auto& tpl : kChordTemplates)
            {
                double matched = 0.0;
                double outside = 0.0;
                int tonesPresent = 0;

                for (int i = 0; i < 12; ++i)
                {
                    const int pc = (root + i) % 12;
                    const double e = pcEnergy[static_cast<size_t>(pc)] / totalEnergy;
                    if ((tpl.mask & (1u << i)) != 0)
                    {
                        matched += e;
                        if (e > 0.08)
                            ++tonesPresent;
                    }
                    else
                    {
                        outside += e;
                    }
                }

                // Require root presence and at least 2 chord tones (or 3 for 7th chords)
                const double rootShare = pcEnergy[static_cast<size_t>(root)] / totalEnergy;
                if (rootShare < 0.08)
                    continue;
                if (tpl.toneCount >= 4 && tonesPresent < 3)
                    continue;
                if (tpl.toneCount == 3 && tonesPresent < 2)
                    continue;

                const double coverage = static_cast<double>(tonesPresent) / static_cast<double>(tpl.toneCount);
                double score = matched * 1.15 - outside * 0.85 + coverage * 0.35 - tpl.complexityPenalty;

                // Strong musical prior: bass note being the root or diatonic to active key
                if (bassPc == root)
                    score += 0.14;
                if (keyScale != ScaleType::Chromatic && isChordDiatonicToKey(root, tpl.isMinor, keyRoot, keyScale))
                    score += 0.08;

                if (score > bestScore)
                {
                    bestScore = score;
                    bestRoot = root;
                    bestTpl = &tpl;
                }
            }
        }

        if (bestScore < 0.52)
            continue;

        ChordEvent ev;
        ev.startSec = t0;
        ev.endSec = t1;
        ev.root = bestRoot;
        ev.isMinor = bestTpl->isMinor;
        ev.quality = bestTpl->quality;
        ev.confidence = static_cast<float>(std::clamp(bestScore / 1.5, 0.0, 1.0));

        // Slash chord notation if bass is a non-root chord tone
        if (bassPc >= 0 && bassPc != bestRoot)
        {
            const int bassRel = (((bassPc - bestRoot) % 12) + 12) % 12;
            if ((bestTpl->mask & (1u << bassRel)) != 0)
                ev.bassPitchClass = bassPc;
        }

        juce::String lbl = pitchClassName(ev.root, preferFlats) + juce::String(ev.quality);
        if (ev.bassPitchClass >= 0)
            lbl += "/" + pitchClassName(ev.bassPitchClass, preferFlats);
        ev.label = lbl.toStdString();
        ev.roman = romanNumeralForChord(ev.root, ev.quality, keyRoot, keyScale).toStdString();

        // Merge consecutive identical chords cleanly
        if (!result.empty()
            && result.back().root == ev.root
            && result.back().quality == ev.quality
            && std::abs(result.back().endSec - ev.startSec) < 0.05)
        {
            result.back().endSec = ev.endSec;
            result.back().confidence = std::max(result.back().confidence, ev.confidence);
        }
        else
        {
            result.push_back(std::move(ev));
        }
    }

    return result;
}

//==============================================================================
std::vector<NoteEvent> MusicTheory::applyPostProcessing(
    const std::vector<NoteEvent>& inputNotes,
    const PostProcessSettings& settings,
    bool isDrumMode)
{
    std::vector<NoteEvent> out = inputNotes;
    const double safeBpm = std::clamp(settings.bpm, 20.0, 300.0);
    const double stepBeats = quantizeStepBeats(settings.quantizeGrid);
    const double stepSec = (stepBeats > 0.0) ? (stepBeats * 60.0 / safeBpm) : 0.0;
    const double strength = std::clamp(static_cast<double>(settings.quantizeStrength), 0.0, 1.0);

    for (auto& n : out)
    {
        if (!isDrumMode)
        {
            int pitch = std::clamp(n.midiNote + settings.transposeSemitones, 21, 108);
            if (settings.snapToScale && settings.scaleType != ScaleType::Chromatic)
                pitch = snapNoteToScale(pitch, settings.scaleRoot, settings.scaleType);
            n.midiNote = pitch;
        }

        if (stepSec > 0.0 && strength > 0.0)
        {
            const double snappedStart = std::round(n.startSec / stepSec) * stepSec;
            const double newStart = std::max(0.0, n.startSec + (snappedStart - n.startSec) * strength);
            n.startSec = newStart;

            if (!isDrumMode)
            {
                const double snappedDur = std::max(stepSec * 0.5, std::round(n.durationSec / stepSec) * stepSec);
                const double newDur = std::max(0.025, n.durationSec + (snappedDur - n.durationSec) * (strength * 0.65));
                n.durationSec = newDur;
            }
        }
    }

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
    bool includePitchBends,
    bool isDrumMode,
    const std::vector<ChordEvent>& chords)
{
    constexpr int kPpq = 960;
    const double safeBpm = std::clamp(bpm, 20.0, 300.0);
    const double ticksPerSec = (safeBpm / 60.0) * static_cast<double>(kPpq);

    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote(kPpq);

    juce::MidiMessageSequence track;

    const int microsecondsPerQuarter = static_cast<int>(std::round(60000000.0 / safeBpm));
    track.addEvent(juce::MidiMessage::tempoMetaEvent(microsecondsPerQuarter), 0.0);
    track.addEvent(juce::MidiMessage::timeSignatureMetaEvent(4, 4), 0.0);
    track.addEvent(juce::MidiMessage::textMetaEvent(3, isDrumMode ? "MidMaker Drums" : "MidMaker AI Transcription"), 0.0);

    // Embed detected chord names as MIDI marker meta-events (type 6) for DAW timelines
    if (!isDrumMode)
    {
        for (const auto& c : chords)
        {
            const double tick = std::max(0.0, c.startSec * ticksPerSec);
            track.addEvent(juce::MidiMessage::textMetaEvent(6, juce::String(c.label)), tick);
        }
    }

    const int channel = isDrumMode ? 10 : 1; // Standard GM Drum Channel 10 in Drum Mode
    const bool writeBends = includePitchBends && !isDrumMode;

    if (writeBends)
    {
        track.addEvent(juce::MidiMessage::controllerEvent(channel, 101, 0), 0.0);
        track.addEvent(juce::MidiMessage::controllerEvent(channel, 100, 0), 0.0);
        track.addEvent(juce::MidiMessage::controllerEvent(channel, 6, 2), 0.0);
        track.addEvent(juce::MidiMessage::controllerEvent(channel, 38, 0), 0.0);
        track.addEvent(juce::MidiMessage::pitchWheel(channel, 8192), 0.0);
    }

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

        track.addEvent(juce::MidiMessage::noteOn(channel, noteNum, vel), startTick);
        track.addEvent(juce::MidiMessage::noteOff(channel, noteNum, static_cast<uint8_t>(0)), endTick);

        if (writeBends && !n.pitchBends.empty())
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
                    const double semitones = static_cast<double>(n.pitchBends[b]) / 3.0;
                    const double normalized = std::clamp(semitones / 2.0, -1.0, 1.0);
                    const int wheel = std::clamp(static_cast<int>(std::round(8192.0 + normalized * 8191.0)), 0, 16383);
                    if (wheel != lastWheel)
                    {
                        track.addEvent(juce::MidiMessage::pitchWheel(channel, wheel), startTick + tickStep * static_cast<double>(b));
                        lastWheel = wheel;
                    }
                }
                track.addEvent(juce::MidiMessage::pitchWheel(channel, 8192), endTick);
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
    const juce::File& targetFile,
    bool isDrumMode,
    const std::vector<ChordEvent>& chords)
{
    auto midiFile = buildMidiFile(notes, bpm, includePitchBends, isDrumMode, chords);
    if (targetFile.existsAsFile())
        targetFile.deleteFile();

    juce::FileOutputStream stream(targetFile);
    if (!stream.openedOk())
        return false;

    return midiFile.writeTo(stream, 0);
}

} // namespace midmaker
