#pragma once

#include "Model/NoteEvent.h"
#include "Model/MusicTheory.h"
#include "Engine/BasicPitchEngine.h"
#include "Engine/DrumEngine.h"
#include "Engine/RealtimePitchTracker.h"
#include "Engine/PreviewSynth.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace midmaker
{

class MidMakerAudioProcessor : public juce::AudioProcessor,
                               private juce::AsyncUpdater
{
public:
    MidMakerAudioProcessor();
    ~MidMakerAudioProcessor() override;

    // juce::AudioProcessor overrides
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MidMaker"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // --- Audio Loading & Recording ---
    bool loadAudioFile(const juce::File& file, juce::String& errorOut);
    void startRecording();
    void stopRecordingAndTranscribe();
    bool isRecording() const noexcept { return recordingActive.load(std::memory_order_relaxed); }
    double getRecordedDurationSec() const noexcept;
    void drainRecordingFifo(); // Called periodically from UI timer to move recorded audio off FIFO

    // --- Analysis Mode (Melodic Basic Pitch AI vs Drum / Percussion) ---
    AnalysisMode getAnalysisMode() const noexcept { return analysisMode.load(std::memory_order_relaxed); }
    void setAnalysisMode(AnalysisMode mode, bool reanalyzeIfLoaded = true);
    bool isDrumMode() const noexcept { return getAnalysisMode() == AnalysisMode::Drums; }

    // --- Transcription & Settings ---
    void startTranscription();
    void cancelTranscription();
    bool isTranscribing() const noexcept { return transcribingActive.load(std::memory_order_relaxed); }
    float getTranscriptionProgress() const noexcept { return transcriptionProgress.load(std::memory_order_relaxed); }
    bool isAiReady() const noexcept { return basicPitch.isReady(); }
    juce::String getStatusText() const;
    juce::String getSourceName() const;

    TranscriptionSettings getTranscriptionSettings() const;
    void setTranscriptionSettings(const TranscriptionSettings& s, bool redecodeImmediately = true);

    DrumSettings getDrumSettings() const;
    void setDrumSettings(const DrumSettings& s, bool redecodeImmediately = true);

    PostProcessSettings getPostProcessSettings() const;
    void setPostProcessSettings(const PostProcessSettings& s, bool reapplyImmediately = true);
    void applyPostProcessingToEditedNotes();

    LiveMidiSettings getLiveMidiSettings() const;
    void setLiveMidiSettings(const LiveMidiSettings& s);

    DetectedKey getDetectedKey() const;
    DetectedKey autoDetectAndApplyKey(bool enableSnap = true);

    // --- Chords & Circle of 5ths helpers ---
    std::vector<ChordEvent> getDetectedChords() const;
    void auditionChord(int rootPitchClass, bool isMinor, float velocity = 0.72f);
    void insertChordAtPlayhead(int rootPitchClass, bool isMinor);

    // --- Notes & Undo/Redo ---
    std::vector<NoteEvent> getNotes() const;
    void setEditedNotes(const std::vector<NoteEvent>& newNotes, bool pushUndo = true);
    void resetEditsToRawDecoded();
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    uint64_t allocateNoteId() noexcept { return nextManualNoteId.fetch_add(1, std::memory_order_relaxed); }

    // --- Audio Waveform Access (for UI) ---
    double getAudioDurationSec() const noexcept;
    double getTotalTimelineDurationSec() const noexcept;
    std::vector<std::pair<float, float>> getWaveformPeaks(int numBuckets) const;
    bool hasAudioLoaded() const noexcept;

    // --- Transport & Preview ---
    void setPlaying(bool shouldPlay);
    bool isPlaying() const noexcept { return playingActive.load(std::memory_order_relaxed); }
    void setPlayheadSec(double sec);
    void scrubToSec(double sec);
    void stopScrubbing();
    double getPlayheadSec() const noexcept { return playheadSec.load(std::memory_order_relaxed); }

    void setLoopEnabled(bool enabled) noexcept { loopEnabled.store(enabled, std::memory_order_relaxed); }
    bool isLoopEnabled() const noexcept { return loopEnabled.load(std::memory_order_relaxed); }
    void setLoopRegion(double startSec, double endSec);
    std::pair<double, double> getLoopRegion() const;

    // 0.0 = Solo Audio, 0.5 = Balanced Audio + MIDI, 1.0 = Solo MIDI
    void setAudioMidiMix(float mix) noexcept { audioMidiMix.store(juce::jlimit(0.0f, 1.0f, mix), std::memory_order_relaxed); }
    float getAudioMidiMix() const noexcept { return audioMidiMix.load(std::memory_order_relaxed); }

    // Piano roll auditioning (thread-safe lock-free queue)
    void auditionNoteOn(int midiNote, float velocity = 0.8f);
    void auditionNoteOff(int midiNote);

    // Live telemetry
    double getHostBpm() const noexcept { return hostBpm.load(std::memory_order_relaxed); }
    int getLiveDetectedMidiNote() const noexcept { return realtimeTracker.getDetectedMidiNote(); }
    float getLiveDetectedCents() const noexcept { return realtimeTracker.getDetectedCents(); }
    float getLiveDetectedFreq() const noexcept { return realtimeTracker.getDetectedFrequency(); }
    float getInputLevelDb() const noexcept { return realtimeTracker.getInputLevelDb(); }

    // Export MIDI
    juce::File exportMidiToTempFile() const;
    bool exportMidiToFile(const juce::File& targetFile) const;

    // UI change notification callback (called on message thread)
    std::function<void()> onStateChanged;

private:
    class TranscriptionWorker : public juce::Thread
    {
    public:
        explicit TranscriptionWorker(MidMakerAudioProcessor& owner);
        void run() override;
    private:
        MidMakerAudioProcessor& processor;
    };

    void handleAsyncUpdate() override;
    void redecodeNotesInternal();
    void updateChordsInternal();
    void publishPlaybackSnapshot();
    void stopAllPlaybackNotes();

    // Audio formats & AI engine
    juce::AudioFormatManager formatManager;
    BasicPitchEngine basicPitch;
    RealtimePitchTracker realtimeTracker;
    PreviewSynth playbackSynth;
    PreviewSynth auditionSynth;

    // State mutex (message thread + worker thread only, never waited on by audio thread)
    mutable std::mutex stateMutex;
    juce::AudioBuffer<float> loadedAudio;
    double loadedSampleRate = 44100.0;
    juce::String sourceName { "Untitled" };
    juce::String statusText { "Drop audio or hit Record to transcribe" };

    BasicPitchPosteriors cachedPosteriors;
    DrumFeatures cachedDrumFeatures;
    std::atomic<AnalysisMode> analysisMode { AnalysisMode::Melodic };
    TranscriptionSettings transcriptionSettings;
    DrumSettings drumSettings;
    PostProcessSettings postProcessSettings;
    LiveMidiSettings liveMidiSettings;
    DetectedKey detectedKey;
    std::vector<ChordEvent> detectedChords;

    std::vector<NoteEvent> rawDecodedNotes;
    std::vector<NoteEvent> currentNotes;
    bool hasManualEdits = false;
    std::deque<std::vector<NoteEvent>> undoStack;
    std::deque<std::vector<NoteEvent>> redoStack;
    std::atomic<uint64_t> nextManualNoteId { 100000 };

    // Audio-thread playback snapshot guarded by non-blocking try-lock spinlock
    struct PlaybackSnapshot
    {
        std::shared_ptr<const juce::AudioBuffer<float>> audio;
        double audioSampleRate = 44100.0;
        std::shared_ptr<const std::vector<NoteEvent>> notes;
        LiveMidiSettings liveSettings;
        bool isDrumMode = false;
    };
    juce::SpinLock snapshotLock;
    PlaybackSnapshot activeSnapshot;

    // Lock-free recording FIFO (stereo)
    static constexpr int kRecordFifoSize = 65536;
    juce::AbstractFifo recordFifo { kRecordFifoSize };
    juce::AudioBuffer<float> recordRing { 2, kRecordFifoSize };
    std::vector<float> recordedLeft;
    std::vector<float> recordedRight;
    double recordingSampleRate = 44100.0;
    std::atomic<bool> recordingActive { false };
    std::atomic<int> recordedSampleCount { 0 };

    // Lock-free audition event FIFO (UI -> audio thread)
    struct AuditionEvent { int midiNote; float velocity; bool isNoteOn; };
    static constexpr int kAuditionFifoSize = 128;
    juce::AbstractFifo auditionFifo { kAuditionFifoSize };
    std::array<AuditionEvent, kAuditionFifoSize> auditionQueue {};

    // Transport atomics
    double currentSampleRate = 44100.0;
    std::atomic<bool> playingActive { false };
    std::atomic<bool> needsAllNotesOff { false };
    std::atomic<double> playheadSec { 0.0 };
    std::atomic<bool> loopEnabled { true };
    std::atomic<double> loopStartSec { 0.0 };
    std::atomic<double> loopEndSec { 0.0 };
    std::atomic<float> audioMidiMix { 0.5f };
    std::atomic<double> hostBpm { 120.0 };
    double lastPlayedSec = -1.0;

    // Click-free Hann-windowed audible scrub grain when dragging waveform/ruler while stopped
    std::atomic<bool> scrubGrainPending { false };
    std::atomic<double> scrubGrainTargetSec { 0.0 };
    bool scrubGrainActive = false;
    double scrubGrainStartSec = 0.0;
    int scrubGrainPos = 0;
    int scrubGrainLen = 2400;

    // Worker thread
    std::unique_ptr<TranscriptionWorker> worker;
    std::atomic<bool> transcribingActive { false };
    std::atomic<bool> cancelTranscriptionFlag { false };
    std::atomic<float> transcriptionProgress { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidMakerAudioProcessor)
};

} // namespace midmaker
