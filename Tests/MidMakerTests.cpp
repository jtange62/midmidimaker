#include "Engine/BasicPitchEngine.h"
#include "Engine/DrumEngine.h"
#include "Engine/RealtimePitchTracker.h"
#include "Engine/PreviewSynth.h"
#include "Model/MusicTheory.h"

#include <juce_core/juce_core.h>
#include <cmath>
#include <iostream>

using namespace midmaker;

namespace
{
void addHarmonicNote(juce::AudioBuffer<float>& buf, double sr, double startSec, double durSec, int midiNote, float amp)
{
    const double freq = 440.0 * std::pow(2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
    const int s0 = std::max(0, static_cast<int>(std::round(startSec * sr)));
    const int s1 = std::min(buf.getNumSamples(), static_cast<int>(std::round((startSec + durSec) * sr)));
    constexpr double twoPi = 6.28318530717958647692;

    for (int i = s0; i < s1; ++i)
    {
        const double t = static_cast<double>(i - s0) / sr;
        const double env = std::min(1.0, t / 0.008) * std::exp(-t * 1.6);
        const double val = (std::sin(twoPi * freq * t)
                          + 0.35 * std::sin(twoPi * 2.0 * freq * t)
                          + 0.15 * std::sin(twoPi * 3.0 * freq * t)) * env * amp;
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            buf.addSample(ch, i, static_cast<float>(val));
    }
}
} // namespace

int main()
{
    std::cout << "=== MidMaker Automated Verification Suite (v1.1) ===\n";

    // 1. Initialize Spotify Basic Pitch ONNX Engine
    BasicPitchEngine engine;
    juce::String initErr;
    if (!engine.initialize(initErr))
    {
        std::cerr << "[FAIL] BasicPitchEngine::initialize failed: " << initErr << "\n";
        return 1;
    }
    std::cout << "[PASS] BasicPitchEngine initialized embedded nmp.onnx via ONNX Runtime\n";

    // 2. Run polyphonic AI transcription on a synthetic C-major triad + A4
    constexpr double kSr = 44100.0;
    juce::AudioBuffer<float> audio(2, static_cast<int>(kSr * 3.0));
    audio.clear();
    addHarmonicNote(audio, kSr, 0.25, 1.15, 60, 0.30f);
    addHarmonicNote(audio, kSr, 0.25, 1.15, 64, 0.28f);
    addHarmonicNote(audio, kSr, 0.25, 1.15, 67, 0.28f);
    addHarmonicNote(audio, kSr, 1.60, 0.90, 69, 0.38f);

    BasicPitchPosteriors posteriors;
    if (!engine.runInference(audio, kSr, posteriors) || !posteriors.isValid())
    {
        std::cerr << "[FAIL] BasicPitchEngine::runInference failed\n";
        return 1;
    }

    TranscriptionSettings ts;
    auto notes = BasicPitchEngine::decodeNotes(posteriors, ts);
    bool foundC4 = false, foundE4 = false, foundG4 = false, foundA4 = false;
    for (const auto& n : notes)
    {
        if (n.midiNote == 60) foundC4 = true;
        if (n.midiNote == 64) foundE4 = true;
        if (n.midiNote == 67) foundG4 = true;
        if (n.midiNote == 69) foundA4 = true;
    }
    if (!(foundC4 && foundE4 && foundG4 && foundA4))
    {
        std::cerr << "[FAIL] Expected C4+E4+G4+A4 to be transcribed!\n";
        return 1;
    }
    std::cout << "[PASS] Basic Pitch AI transcribed polyphonic C-major triad + A4 (" << notes.size() << " notes)\n";

    // 3. Chord Detection + Circle of 5ths Roman Numeral Analysis (C -> Am -> F -> G)
    std::vector<NoteEvent> prog;
    auto pushChord = [&](double t0, int root, bool minor) {
        for (int m : MusicTheory::buildTriadMidiNotes(root, minor, 48))
        {
            NoteEvent ev;
            ev.midiNote = m;
            ev.startSec = t0;
            ev.durationSec = 0.95;
            ev.velocity = 0.8f;
            prog.push_back(ev);
        }
    };
    pushChord(0.0, 0, false); // C  (I)
    pushChord(1.0, 9, true);  // Am (vi)
    pushChord(2.0, 5, false); // F  (IV)
    pushChord(3.0, 7, false); // G  (V)

    const auto progKey = MusicTheory::detectKey(prog);
    const auto chords = MusicTheory::detectChords(prog, 120.0, progKey.root, progKey.scale);
    std::cout << "[INFO] Detected " << chords.size() << " chords in key "
              << MusicTheory::pitchClassName(progKey.root) << " " << MusicTheory::scaleName(progKey.scale) << ": ";
    for (const auto& c : chords)
        std::cout << c.label << "(" << c.roman << ") ";
    std::cout << "\n";

    if (chords.size() < 4 || chords[0].label != "C" || chords[1].label != "Am"
        || chords[2].label != "F" || chords[3].label != "G")
    {
        std::cerr << "[FAIL] Chord progression C -> Am -> F -> G not accurately recognized!\n";
        return 1;
    }
    if (!MusicTheory::isChordDiatonicToKey(9, true, 0, ScaleType::Major)
        || MusicTheory::isChordDiatonicToKey(1, false, 0, ScaleType::Major))
    {
        std::cerr << "[FAIL] Circle of 5ths diatonic check failed!\n";
        return 1;
    }
    std::cout << "[PASS] Chord Detection (C, Am, F, G with Roman numerals) & Circle of 5ths diatonic logic verified!\n";

    // 4. Drum / Percussion Mode (synthesize Kick + Snare + Closed Hi-Hat using PreviewSynth drum kit, then transcribe!)
    PreviewSynth drumSynth;
    drumSynth.prepare(kSr);
    drumSynth.setDrumMode(true);

    juce::AudioBuffer<float> drumAudio(2, static_cast<int>(kSr * 2.5));
    drumAudio.clear();
    struct HitSpec { double sec; int midi; };
    const std::vector<HitSpec> testHits = {
        { 0.15, DrumNotes::Kick },
        { 0.65, DrumNotes::Snare },
        { 1.15, DrumNotes::ClosedHat },
        { 1.65, DrumNotes::Kick },
        { 2.05, DrumNotes::Snare }
    };

    const int blockSz = 256;
    for (int pos = 0; pos < drumAudio.getNumSamples(); pos += blockSz)
    {
        const double t0 = static_cast<double>(pos) / kSr;
        const double t1 = static_cast<double>(pos + blockSz) / kSr;
        for (const auto& h : testHits)
            if (h.sec >= t0 && h.sec < t1)
                drumSynth.noteOn(h.midi, 0.9f, 1);
        drumSynth.renderAdding(drumAudio, pos, std::min(blockSz, drumAudio.getNumSamples() - pos), 0.95f);
    }

    DrumFeatures df;
    if (!DrumEngine::analyzeAudio(drumAudio, kSr, df) || !df.isValid())
    {
        std::cerr << "[FAIL] DrumEngine::analyzeAudio failed!\n";
        return 1;
    }
    DrumSettings ds;
    const auto drumNotes = DrumEngine::decodeDrums(df, ds);
    bool gotKick = false, gotSnare = false, gotHat = false;
    std::cout << "[INFO] DrumEngine detected " << drumNotes.size() << " hits:\n";
    for (const auto& h : drumNotes)
    {
        std::cout << "  - " << MusicTheory::drumNoteName(h.midiNote) << " (MIDI " << h.midiNote
                  << ") @ " << h.startSec << "s vel=" << h.velocity << "\n";
        if (h.midiNote == DrumNotes::Kick) gotKick = true;
        if (h.midiNote == DrumNotes::Snare) gotSnare = true;
        if (h.midiNote == DrumNotes::ClosedHat || h.midiNote == DrumNotes::OpenHat) gotHat = true;
    }
    if (!(gotKick && gotSnare && gotHat))
    {
        std::cerr << "[FAIL] DrumEngine missed Kick/Snare/Hi-Hat in synthetic drum groove!\n";
        return 1;
    }
    std::cout << "[PASS] Drum / Percussion Mode accurately detected Kick, Snare, and Hi-Hat!\n";

    // 5. Verify Standard MIDI export (melodic with chord markers + GM Channel 10 drums)
    const auto tmpMid = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("midmaker_verify_chords.mid");
    const auto tmpDrum = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("midmaker_verify_drums.mid");
    if (!MusicTheory::writeMidiFile(prog, 120.0, true, tmpMid, false, chords) || tmpMid.getSize() < 40)
    {
        std::cerr << "[FAIL] Melodic MIDI + chord markers export failed!\n";
        return 1;
    }
    if (!MusicTheory::writeMidiFile(drumNotes, 120.0, false, tmpDrum, true) || tmpDrum.getSize() < 32)
    {
        std::cerr << "[FAIL] Drum GM Channel 10 MIDI export failed!\n";
        return 1;
    }
    tmpMid.deleteFile();
    tmpDrum.deleteFile();
    std::cout << "[PASS] Exported melodic MIDI (with chord markers) and GM Drum Channel-10 MIDI cleanly!\n";

    // 6. Verify Real-Time YIN Pitch Tracker
    RealtimePitchTracker tracker;
    tracker.prepare(44100.0);
    LiveMidiSettings live;
    live.enabled = true;
    live.gateThresholdDb = -40.0f;
    live.stabilityFrames = 2;

    juce::AudioBuffer<float> block(1, 512);
    juce::MidiBuffer midiOut;
    bool gotLiveA4 = false;
    double phase = 0.0;
    const double inc = 6.28318530717958647692 * 440.0 / 44100.0;
    for (int iter = 0; iter < 12; ++iter)
    {
        for (int i = 0; i < 512; ++i)
        {
            block.setSample(0, i, static_cast<float>(0.4 * std::sin(phase)));
            phase += inc;
        }
        midiOut.clear();
        tracker.process(block, live, midiOut);
        for (const auto m : midiOut)
            if (m.getMessage().isNoteOn() && m.getMessage().getNoteNumber() == 69)
                gotLiveA4 = true;
    }
    if (!gotLiveA4)
    {
        std::cerr << "[FAIL] RealtimePitchTracker failed!\n";
        return 1;
    }
    std::cout << "[PASS] RealtimePitchTracker emitted live MIDI A4 (69) @ "
              << tracker.getDetectedFrequency() << " Hz\n";

    std::cout << "=== ALL MIDMAKER v1.1 TESTS PASSED ===\n";
    return 0;
}
