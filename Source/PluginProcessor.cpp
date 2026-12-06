#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace midmaker
{

//==============================================================================
MidMakerAudioProcessor::TranscriptionWorker::TranscriptionWorker(MidMakerAudioProcessor& owner)
    : juce::Thread("MidMakerBasicPitchWorker"), processor(owner)
{
}

void MidMakerAudioProcessor::TranscriptionWorker::run()
{
    juce::AudioBuffer<float> audioCopy;
    double sr = 44100.0;

    {
        std::lock_guard<std::mutex> lock(processor.stateMutex);
        audioCopy.makeCopyOf(processor.loadedAudio);
        sr = processor.loadedSampleRate;
    }

    if (audioCopy.getNumSamples() == 0)
    {
        processor.transcribingActive.store(false, std::memory_order_relaxed);
        processor.triggerAsyncUpdate();
        return;
    }

    const AnalysisMode mode = processor.getAnalysisMode();

    if (mode == AnalysisMode::Drums)
    {
        DrumFeatures drumFeat;
        const bool ok = DrumEngine::analyzeAudio(
            audioCopy,
            sr,
            drumFeat,
            [this](float progress) {
                processor.transcriptionProgress.store(progress, std::memory_order_relaxed);
                processor.triggerAsyncUpdate();
            },
            &processor.cancelTranscriptionFlag);

        if (ok && !processor.cancelTranscriptionFlag.load(std::memory_order_relaxed))
        {
            {
                std::lock_guard<std::mutex> lock(processor.stateMutex);
                processor.cachedDrumFeatures = std::move(drumFeat);
                processor.hasManualEdits = false;
                processor.undoStack.clear();
                processor.redoStack.clear();
                processor.redecodeNotesInternal();
                processor.detectedChords.clear();
                processor.statusText = "Drum Mode: detected " + juce::String(processor.currentNotes.size()) + " percussive hits (GM Drum Map)";
            }
            processor.publishPlaybackSnapshot();
        }
    }
    else
    {
        BasicPitchPosteriors posteriors;
        const bool ok = processor.basicPitch.runInference(
            audioCopy,
            sr,
            posteriors,
            [this](float progress) {
                processor.transcriptionProgress.store(progress, std::memory_order_relaxed);
                processor.triggerAsyncUpdate();
            },
            &processor.cancelTranscriptionFlag);

        if (ok && !processor.cancelTranscriptionFlag.load(std::memory_order_relaxed))
        {
            {
                std::lock_guard<std::mutex> lock(processor.stateMutex);
                processor.cachedPosteriors = std::move(posteriors);
                processor.hasManualEdits = false;
                processor.undoStack.clear();
                processor.redoStack.clear();
                processor.redecodeNotesInternal();
                processor.detectedKey = MusicTheory::detectKey(processor.currentNotes);
                processor.updateChordsInternal();
                processor.statusText = "Transcribed " + juce::String(processor.currentNotes.size())
                                     + " notes  |  " + juce::String(processor.detectedChords.size()) + " chords  |  "
                                     + MusicTheory::pitchClassName(processor.detectedKey.root)
                                     + (processor.detectedKey.scale == ScaleType::Minor ? " Minor" : " Major");
            }
            processor.publishPlaybackSnapshot();
        }
        else if (!processor.cancelTranscriptionFlag.load(std::memory_order_relaxed))
        {
            std::lock_guard<std::mutex> lock(processor.stateMutex);
            processor.statusText = "AI Error: " + processor.basicPitch.getLastError();
        }
    }

    processor.transcribingActive.store(false, std::memory_order_relaxed);
    processor.transcriptionProgress.store(1.0f, std::memory_order_relaxed);
    processor.triggerAsyncUpdate();
}

//==============================================================================
MidMakerAudioProcessor::MidMakerAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    formatManager.registerBasicFormats();
#if JUCE_WINDOWS && JUCE_USE_WINDOWS_MEDIA_FORMAT
    formatManager.registerFormat(new juce::WindowsMediaAudioFormat(), false);
#endif

    juce::String initErr;
    if (basicPitch.initialize(initErr))
        statusText = "Basic Pitch AI ready  |  Drop audio or hit Record";
    else
        statusText = "AI init warning: " + initErr;

    publishPlaybackSnapshot();
}

MidMakerAudioProcessor::~MidMakerAudioProcessor()
{
    cancelTranscription();
}

void MidMakerAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/)
{
    currentSampleRate = (sampleRate > 8000.0) ? sampleRate : 44100.0;
    realtimeTracker.prepare(currentSampleRate);
    playbackSynth.prepare(currentSampleRate);
    auditionSynth.prepare(currentSampleRate);
    lastPlayedSec = -1.0;
}

void MidMakerAudioProcessor::releaseResources()
{
    playbackSynth.allNotesOff();
    auditionSynth.allNotesOff();
}

bool MidMakerAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (!in.isDisabled() && in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
        return false;
    return true;
}

void MidMakerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0)
        return;

    // 1. Update host BPM if available
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpmOpt = pos->getBpm())
            {
                if (*bpmOpt >= 20.0 && *bpmOpt <= 300.0)
                    hostBpm.store(*bpmOpt, std::memory_order_relaxed);
            }
        }
    }

    // 2. Capture incoming audio into lock-free FIFO while recording
    if (recordingActive.load(std::memory_order_relaxed) && numChannels > 0)
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        recordFifo.prepareToWrite(numSamples, start1, size1, start2, size2);
        const float* inL = buffer.getReadPointer(0);
        const float* inR = (numChannels > 1) ? buffer.getReadPointer(1) : inL;

        if (size1 > 0)
        {
            recordRing.copyFrom(0, start1, inL, size1);
            recordRing.copyFrom(1, start1, inR, size1);
        }
        if (size2 > 0)
        {
            recordRing.copyFrom(0, start2, inL + size1, size2);
            recordRing.copyFrom(1, start2, inR + size1, size2);
        }
        recordFifo.finishedWrite(size1 + size2);
        recordedSampleCount.fetch_add(size1 + size2, std::memory_order_relaxed);
    }

    // Grab non-blocking snapshot of audio, notes, and live settings
    std::shared_ptr<const juce::AudioBuffer<float>> snapAudio;
    double snapAudioSr = 44100.0;
    std::shared_ptr<const std::vector<NoteEvent>> snapNotes;
    LiveMidiSettings snapLive;
    bool snapDrums = false;
    {
        const juce::SpinLock::ScopedTryLockType tryLock(snapshotLock);
        if (tryLock.isLocked())
        {
            snapAudio = activeSnapshot.audio;
            snapAudioSr = activeSnapshot.audioSampleRate;
            snapNotes = activeSnapshot.notes;
            snapLive = activeSnapshot.liveSettings;
            snapDrums = activeSnapshot.isDrumMode;
        }
    }

    playbackSynth.setDrumMode(snapDrums);
    auditionSynth.setDrumMode(snapDrums);

    // 3. Live real-time audio-to-MIDI out
    juce::MidiBuffer liveMidiOut;
    realtimeTracker.process(buffer, snapLive, liveMidiOut);
    if (snapLive.enabled && !liveMidiOut.isEmpty())
    {
        midiMessages.addEvents(liveMidiOut, 0, numSamples, 0);
        if (snapLive.monitorSynth)
        {
            for (const auto metadata : liveMidiOut)
            {
                const auto msg = metadata.getMessage();
                if (msg.isNoteOn())
                    auditionSynth.noteOn(msg.getNoteNumber(), msg.getFloatVelocity(), 999999);
                else if (msg.isNoteOff())
                    auditionSynth.noteOff(msg.getNoteNumber(), 999999);
                else if (msg.isPitchWheel())
                    auditionSynth.setPitchBendSemitones((static_cast<float>(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f * 2.0f);
            }
        }
    }

    // 4. Drain UI piano-roll audition events
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        auditionFifo.prepareToRead(auditionFifo.getNumReady(), start1, size1, start2, size2);
        auto handleEv = [this](const AuditionEvent& ev) {
            if (ev.isNoteOn)
                auditionSynth.noteOn(ev.midiNote, ev.velocity, 888888);
            else
                auditionSynth.noteOff(ev.midiNote, 888888);
        };
        for (int i = 0; i < size1; ++i)
            handleEv(auditionQueue[static_cast<size_t>(start1 + i)]);
        for (int i = 0; i < size2; ++i)
            handleEv(auditionQueue[static_cast<size_t>(start2 + i)]);
        auditionFifo.finishedRead(size1 + size2);
    }

    // 5. Handle playback stop flush
    if (needsAllNotesOff.exchange(false, std::memory_order_relaxed))
    {
        playbackSynth.allNotesOff();
        lastPlayedSec = -1.0;
    }

    // Pass-through input audio quietly if recording/live, or clear if playing preview
    const bool playing = playingActive.load(std::memory_order_relaxed);
    if (playing)
        buffer.clear();

    // 6. Synchronized Original Audio + MIDI Preview Synth playback
    if (playing)
    {
        const float mix = audioMidiMix.load(std::memory_order_relaxed);
        // Smooth equal-power-ish mix: 0.0 = 100% audio, 0.5 = 80% audio + 85% midi, 1.0 = 100% midi
        const float audioGain = (mix <= 0.5f) ? 1.0f : std::max(0.0f, 1.0f - (mix - 0.5f) * 2.0f);
        const float midiGain = (mix >= 0.5f) ? 1.0f : std::max(0.0f, mix * 2.0f);

        double totalDur = 0.0;
        if (snapAudio && snapAudio->getNumSamples() > 0 && snapAudioSr > 0.0)
            totalDur = static_cast<double>(snapAudio->getNumSamples()) / snapAudioSr;
        if (snapNotes)
        {
            for (const auto& n : *snapNotes)
                totalDur = std::max(totalDur, n.endSec());
        }
        totalDur = std::max(0.25, totalDur);

        const bool looping = loopEnabled.load(std::memory_order_relaxed);
        double lStart = loopStartSec.load(std::memory_order_relaxed);
        double lEnd = loopEndSec.load(std::memory_order_relaxed);
        if (lEnd <= lStart + 0.05 || lEnd > totalDur + 0.05)
        {
            lStart = 0.0;
            lEnd = totalDur;
        }

        double posSec = playheadSec.load(std::memory_order_relaxed);
        const double blockDurSec = static_cast<double>(numSamples) / currentSampleRate;
        const double nextSec = posSec + blockDurSec;

        // Render original audio with linear interpolation for sample-rate accuracy
        if (snapAudio && snapAudio->getNumSamples() > 1 && audioGain > 1e-4f)
        {
            const int srcLen = snapAudio->getNumSamples();
            const int srcCh = snapAudio->getNumChannels();
            const double srRatio = snapAudioSr / currentSampleRate;
            double srcPos = posSec * snapAudioSr;

            for (int i = 0; i < numSamples; ++i)
            {
                const double tSec = posSec + static_cast<double>(i) / currentSampleRate;
                if (looping && tSec >= lEnd)
                    srcPos = (lStart + std::fmod(tSec - lStart, std::max(0.05, lEnd - lStart))) * snapAudioSr;

                const int idx0 = static_cast<int>(srcPos);
                if (idx0 >= 0 && idx0 < srcLen - 1)
                {
                    const float frac = static_cast<float>(srcPos - static_cast<double>(idx0));
                    for (int ch = 0; ch < numChannels; ++ch)
                    {
                        const int sc = std::min(ch, srcCh - 1);
                        const float* src = snapAudio->getReadPointer(sc);
                        const float s = src[idx0] + (src[idx0 + 1] - src[idx0]) * frac;
                        buffer.addSample(ch, i, s * audioGain);
                    }
                }
                srcPos += srRatio;
            }
        }

        // Trigger preview synth notes in [windowStart, windowEnd)
        if (snapNotes)
        {
            const double windowStart = (lastPlayedSec >= 0.0 && lastPlayedSec <= posSec + 0.05) ? lastPlayedSec : (posSec - 1e-5);
            const double windowEnd = nextSec;

            for (const auto& n : *snapNotes)
            {
                if (n.startSec >= windowStart && n.startSec < windowEnd)
                    playbackSynth.noteOn(n.midiNote, n.velocity, n.id);
                if (n.endSec() >= windowStart && n.endSec() < windowEnd)
                    playbackSynth.noteOff(n.midiNote, n.id);
            }
        }

        playbackSynth.renderAdding(buffer, 0, numSamples, midiGain);

        double updatedPos = nextSec;
        if (looping && updatedPos >= lEnd)
        {
            playbackSynth.allNotesOff();
            updatedPos = lStart;
            lastPlayedSec = -1.0;
        }
        else if (!looping && updatedPos >= totalDur)
        {
            playbackSynth.allNotesOff();
            playingActive.store(false, std::memory_order_relaxed);
            updatedPos = 0.0;
            lastPlayedSec = -1.0;
        }
        else
        {
            lastPlayedSec = updatedPos;
        }

        playheadSec.store(updatedPos, std::memory_order_relaxed);
    }

    // 7. Click-free Hann-windowed audible scrub grain when dragging waveform/ruler while stopped
    if (!playing)
    {
        if (scrubGrainPending.exchange(false, std::memory_order_relaxed))
        {
            scrubGrainStartSec = scrubGrainTargetSec.load(std::memory_order_relaxed);
            scrubGrainPos = 0;
            scrubGrainLen = std::max(512, static_cast<int>(currentSampleRate * 0.065)); // 65 ms smooth grain
            scrubGrainActive = true;
        }

        if (scrubGrainActive && snapAudio && snapAudio->getNumSamples() > 1)
        {
            const float mix = audioMidiMix.load(std::memory_order_relaxed);
            const float audioGain = (mix <= 0.5f) ? 1.0f : std::max(0.0f, 1.0f - (mix - 0.5f) * 2.0f);
            if (audioGain > 1e-4f)
            {
                const int srcLen = snapAudio->getNumSamples();
                const int srcCh = snapAudio->getNumChannels();
                const double srRatio = snapAudioSr / currentSampleRate;
                constexpr double kTwoPi = 6.28318530717958647692;

                for (int i = 0; i < numSamples && scrubGrainPos < scrubGrainLen; ++i, ++scrubGrainPos)
                {
                    const float win = 0.5f * (1.0f - static_cast<float>(std::cos(kTwoPi * static_cast<double>(scrubGrainPos) / static_cast<double>(scrubGrainLen - 1))));
                    const double srcPos = scrubGrainStartSec * snapAudioSr + static_cast<double>(scrubGrainPos) * srRatio;
                    const int idx0 = static_cast<int>(srcPos);
                    if (idx0 >= 0 && idx0 < srcLen - 1)
                    {
                        const float frac = static_cast<float>(srcPos - static_cast<double>(idx0));
                        for (int ch = 0; ch < numChannels; ++ch)
                        {
                            const int sc = std::min(ch, srcCh - 1);
                            const float* src = snapAudio->getReadPointer(sc);
                            const float s = src[idx0] + (src[idx0 + 1] - src[idx0]) * frac;
                            buffer.addSample(ch, i, s * win * audioGain * 0.85f);
                        }
                    }
                }
            }
            if (scrubGrainPos >= scrubGrainLen)
                scrubGrainActive = false;
        }
    }
    else
    {
        scrubGrainActive = false;
        scrubGrainPending.store(false, std::memory_order_relaxed);
    }

    // 8. Always mix audition synth (piano key clicks + optional Live MIDI monitor)
    auditionSynth.renderAdding(buffer, 0, numSamples, 0.9f);
}

juce::AudioProcessorEditor* MidMakerAudioProcessor::createEditor()
{
    return new MidMakerAudioProcessorEditor(*this);
}

//==============================================================================
bool MidMakerAudioProcessor::loadAudioFile(const juce::File& file, juce::String& errorOut)
{
    if (!file.existsAsFile())
    {
        errorOut = "File does not exist.";
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
    if (reader == nullptr)
    {
        errorOut = "Unsupported audio format: " + file.getFileExtension();
        return false;
    }

    // Cap at 10 minutes to prevent runaway memory in VST hosts
    const int64_t maxSamples = static_cast<int64_t>(reader->sampleRate * 600.0);
    const int numSamples = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, maxSamples));
    const int numChannels = std::clamp(static_cast<int>(reader->numChannels), 1, 2);

    if (numSamples <= 0)
    {
        errorOut = "Audio file is empty.";
        return false;
    }

    juce::AudioBuffer<float> newBuf(numChannels, numSamples);
    reader->read(&newBuf, 0, numSamples, 0, true, numChannels > 1);

    setPlaying(false);
    cancelTranscription();

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        loadedAudio = std::move(newBuf);
        loadedSampleRate = reader->sampleRate;
        cachedPosteriors.clear();
        cachedDrumFeatures.clear();
        sourceName = file.getFileNameWithoutExtension();
        statusText = isDrumMode()
            ? ("Loaded " + file.getFileName() + "  |  Analyzing Drums...")
            : ("Loaded " + file.getFileName() + "  |  Running Basic Pitch AI...");
    }

    const double dur = getAudioDurationSec();
    playheadSec.store(0.0, std::memory_order_relaxed);
    setLoopRegion(0.0, dur);
    publishPlaybackSnapshot();
    startTranscription();
    return true;
}

void MidMakerAudioProcessor::startRecording()
{
    setPlaying(false);
    cancelTranscription();

    recordFifo.reset();
    recordedLeft.clear();
    recordedRight.clear();
    recordedLeft.reserve(static_cast<size_t>(currentSampleRate * 15.0));
    recordedRight.reserve(static_cast<size_t>(currentSampleRate * 15.0));
    recordingSampleRate = currentSampleRate;
    recordedSampleCount.store(0, std::memory_order_relaxed);
    recordingActive.store(true, std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        statusText = "Recording incoming audio...";
    }
    triggerAsyncUpdate();
}

void MidMakerAudioProcessor::drainRecordingFifo()
{
    const int ready = recordFifo.getNumReady();
    if (ready <= 0)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    recordFifo.prepareToRead(ready, start1, size1, start2, size2);

    const float* ringL = recordRing.getReadPointer(0);
    const float* ringR = recordRing.getReadPointer(1);

    if (size1 > 0)
    {
        recordedLeft.insert(recordedLeft.end(), ringL + start1, ringL + start1 + size1);
        recordedRight.insert(recordedRight.end(), ringR + start1, ringR + start1 + size1);
    }
    if (size2 > 0)
    {
        recordedLeft.insert(recordedLeft.end(), ringL + start2, ringL + start2 + size2);
        recordedRight.insert(recordedRight.end(), ringR + start2, ringR + start2 + size2);
    }

    recordFifo.finishedRead(size1 + size2);
}

void MidMakerAudioProcessor::stopRecordingAndTranscribe()
{
    if (!recordingActive.exchange(false, std::memory_order_relaxed))
        return;

    drainRecordingFifo();

    const int n = static_cast<int>(recordedLeft.size());
    if (n < 512)
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        statusText = "Recording too short  |  Try recording a phrase or dropping an audio file";
        triggerAsyncUpdate();
        return;
    }

    juce::AudioBuffer<float> captured(2, n);
    std::copy(recordedLeft.begin(), recordedLeft.end(), captured.getWritePointer(0));
    std::copy(recordedRight.begin(), recordedRight.end(), captured.getWritePointer(1));

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        loadedAudio = std::move(captured);
        loadedSampleRate = recordingSampleRate;
        cachedPosteriors.clear();
        cachedDrumFeatures.clear();
        sourceName = "LiveCapture";
        statusText = "Captured " + juce::String(static_cast<double>(n) / recordingSampleRate, 1)
                   + (isDrumMode() ? "s  |  Analyzing Drums..." : "s  |  Running Basic Pitch AI...");
    }

    playheadSec.store(0.0, std::memory_order_relaxed);
    setLoopRegion(0.0, getAudioDurationSec());
    publishPlaybackSnapshot();
    startTranscription();
}

double MidMakerAudioProcessor::getRecordedDurationSec() const noexcept
{
    const double sr = (recordingSampleRate > 0.0) ? recordingSampleRate : 44100.0;
    return static_cast<double>(recordedSampleCount.load(std::memory_order_relaxed)) / sr;
}

//==============================================================================
void MidMakerAudioProcessor::setAnalysisMode(AnalysisMode mode, bool reanalyzeIfLoaded)
{
    if (analysisMode.exchange(mode, std::memory_order_relaxed) == mode)
        return;

    setPlaying(false);
    bool hasAudio = false;
    bool canRedecodeCached = false;

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        hasAudio = (loadedAudio.getNumSamples() > 0);
        if (mode == AnalysisMode::Drums && cachedDrumFeatures.isValid())
            canRedecodeCached = true;
        else if (mode == AnalysisMode::Melodic && cachedPosteriors.isValid())
            canRedecodeCached = true;

        if (canRedecodeCached)
        {
            hasManualEdits = false;
            undoStack.clear();
            redoStack.clear();
            redecodeNotesInternal();
            updateChordsInternal();
            statusText = (mode == AnalysisMode::Drums)
                ? ("Drum Mode: " + juce::String(currentNotes.size()) + " hits")
                : ("Melodic AI: " + juce::String(currentNotes.size()) + " notes, " + juce::String(detectedChords.size()) + " chords");
        }
        else if (!hasAudio)
        {
            statusText = (mode == AnalysisMode::Drums)
                ? "Drum Mode ready  |  Drop drum loop or hit Record"
                : "Basic Pitch AI ready  |  Drop audio or hit Record";
        }
    }

    publishPlaybackSnapshot();
    triggerAsyncUpdate();

    if (reanalyzeIfLoaded && hasAudio && !canRedecodeCached)
        startTranscription();
}

void MidMakerAudioProcessor::startTranscription()
{
    cancelTranscription();

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (loadedAudio.getNumSamples() == 0)
            return;
        statusText = isDrumMode()
            ? "Analyzing transients in Drum / Percussion Mode..."
            : "Analyzing audio with Basic Pitch AI...";
    }

    cancelTranscriptionFlag.store(false, std::memory_order_relaxed);
    transcriptionProgress.store(0.0f, std::memory_order_relaxed);
    transcribingActive.store(true, std::memory_order_relaxed);

    worker = std::make_unique<TranscriptionWorker>(*this);
    worker->startThread(juce::Thread::Priority::normal);
    triggerAsyncUpdate();
}

void MidMakerAudioProcessor::cancelTranscription()
{
    cancelTranscriptionFlag.store(true, std::memory_order_relaxed);
    if (worker != nullptr)
    {
        worker->stopThread(4000);
        worker.reset();
    }
    transcribingActive.store(false, std::memory_order_relaxed);
}

void MidMakerAudioProcessor::redecodeNotesInternal()
{
    PostProcessSettings pp = postProcessSettings;
    if (pp.syncToHostBpm)
        pp.bpm = hostBpm.load(std::memory_order_relaxed);

    if (isDrumMode())
    {
        if (!cachedDrumFeatures.isValid())
            return;
        rawDecodedNotes = DrumEngine::decodeDrums(cachedDrumFeatures, drumSettings);
        currentNotes = MusicTheory::applyPostProcessing(rawDecodedNotes, pp, true);
    }
    else
    {
        if (!cachedPosteriors.isValid())
            return;
        rawDecodedNotes = BasicPitchEngine::decodeNotes(cachedPosteriors, transcriptionSettings);
        currentNotes = MusicTheory::applyPostProcessing(rawDecodedNotes, pp, false);
    }
}

void MidMakerAudioProcessor::updateChordsInternal()
{
    if (isDrumMode() || currentNotes.empty())
    {
        detectedChords.clear();
        return;
    }

    const double bpm = postProcessSettings.syncToHostBpm
        ? hostBpm.load(std::memory_order_relaxed)
        : postProcessSettings.bpm;

    const int activeRoot = (postProcessSettings.scaleType != ScaleType::Chromatic)
        ? postProcessSettings.scaleRoot
        : detectedKey.root;
    const ScaleType activeScale = (postProcessSettings.scaleType != ScaleType::Chromatic)
        ? postProcessSettings.scaleType
        : detectedKey.scale;

    detectedChords = MusicTheory::detectChords(currentNotes, bpm, activeRoot, activeScale);
}

void MidMakerAudioProcessor::publishPlaybackSnapshot()
{
    std::shared_ptr<juce::AudioBuffer<float>> audioPtr;
    double sr = 44100.0;
    std::shared_ptr<std::vector<NoteEvent>> notesPtr;
    LiveMidiSettings liveCopy;
    const bool drumFlag = isDrumMode();

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (loadedAudio.getNumSamples() > 0)
        {
            audioPtr = std::make_shared<juce::AudioBuffer<float>>();
            audioPtr->makeCopyOf(loadedAudio);
        }
        sr = loadedSampleRate;
        notesPtr = std::make_shared<std::vector<NoteEvent>>(currentNotes);
        liveCopy = liveMidiSettings;
    }

    const juce::SpinLock::ScopedLockType lock(snapshotLock);
    activeSnapshot.audio = std::move(audioPtr);
    activeSnapshot.audioSampleRate = sr;
    activeSnapshot.notes = std::move(notesPtr);
    activeSnapshot.liveSettings = liveCopy;
    activeSnapshot.isDrumMode = drumFlag;
}

//==============================================================================
juce::String MidMakerAudioProcessor::getStatusText() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return statusText;
}

juce::String MidMakerAudioProcessor::getSourceName() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return sourceName;
}

TranscriptionSettings MidMakerAudioProcessor::getTranscriptionSettings() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return transcriptionSettings;
}

void MidMakerAudioProcessor::setTranscriptionSettings(const TranscriptionSettings& s, bool redecodeImmediately)
{
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        transcriptionSettings = s;
        if (redecodeImmediately && !isDrumMode() && cachedPosteriors.isValid())
        {
            hasManualEdits = false;
            redecodeNotesInternal();
            updateChordsInternal();
            statusText = "Decoded " + juce::String(currentNotes.size()) + " notes  |  " + juce::String(detectedChords.size()) + " chords";
            changed = true;
        }
    }
    if (changed)
    {
        publishPlaybackSnapshot();
        triggerAsyncUpdate();
    }
}

DrumSettings MidMakerAudioProcessor::getDrumSettings() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return drumSettings;
}

void MidMakerAudioProcessor::setDrumSettings(const DrumSettings& s, bool redecodeImmediately)
{
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        drumSettings = s;
        if (redecodeImmediately && isDrumMode() && cachedDrumFeatures.isValid())
        {
            hasManualEdits = false;
            redecodeNotesInternal();
            statusText = "Drum Mode: " + juce::String(currentNotes.size()) + " hits";
            changed = true;
        }
    }
    if (changed)
    {
        publishPlaybackSnapshot();
        triggerAsyncUpdate();
    }
}

PostProcessSettings MidMakerAudioProcessor::getPostProcessSettings() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return postProcessSettings;
}

void MidMakerAudioProcessor::setPostProcessSettings(const PostProcessSettings& s, bool reapplyImmediately)
{
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        postProcessSettings = s;
        if (reapplyImmediately && !rawDecodedNotes.empty() && !hasManualEdits)
        {
            PostProcessSettings pp = postProcessSettings;
            if (pp.syncToHostBpm)
                pp.bpm = hostBpm.load(std::memory_order_relaxed);
            currentNotes = MusicTheory::applyPostProcessing(rawDecodedNotes, pp, isDrumMode());
            updateChordsInternal();
            changed = true;
        }
        else
        {
            updateChordsInternal();
            changed = true;
        }
    }
    if (changed)
    {
        publishPlaybackSnapshot();
        triggerAsyncUpdate();
    }
}

void MidMakerAudioProcessor::applyPostProcessingToEditedNotes()
{
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        undoStack.push_back(currentNotes);
        if (undoStack.size() > 40)
            undoStack.pop_front();
        redoStack.clear();

        PostProcessSettings pp = postProcessSettings;
        if (pp.syncToHostBpm)
            pp.bpm = hostBpm.load(std::memory_order_relaxed);
        currentNotes = MusicTheory::applyPostProcessing(currentNotes, pp, isDrumMode());
        updateChordsInternal();
    }
    publishPlaybackSnapshot();
    triggerAsyncUpdate();
}

LiveMidiSettings MidMakerAudioProcessor::getLiveMidiSettings() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return liveMidiSettings;
}

void MidMakerAudioProcessor::setLiveMidiSettings(const LiveMidiSettings& s)
{
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        liveMidiSettings = s;
    }
    publishPlaybackSnapshot();
}

DetectedKey MidMakerAudioProcessor::getDetectedKey() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return detectedKey;
}

DetectedKey MidMakerAudioProcessor::autoDetectAndApplyKey(bool enableSnap)
{
    DetectedKey key;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        key = MusicTheory::detectKey(currentNotes);
        detectedKey = key;
        postProcessSettings.scaleRoot = key.root;
        postProcessSettings.scaleType = key.scale;
        if (enableSnap)
            postProcessSettings.snapToScale = true;

        if (!rawDecodedNotes.empty() && !hasManualEdits)
        {
            PostProcessSettings pp = postProcessSettings;
            if (pp.syncToHostBpm)
                pp.bpm = hostBpm.load(std::memory_order_relaxed);
            currentNotes = MusicTheory::applyPostProcessing(rawDecodedNotes, pp, isDrumMode());
        }
        else if (enableSnap && !isDrumMode())
        {
            undoStack.push_back(currentNotes);
            if (undoStack.size() > 40)
                undoStack.pop_front();
            redoStack.clear();
            for (auto& n : currentNotes)
                n.midiNote = MusicTheory::snapNoteToScale(n.midiNote, key.root, key.scale);
        }
        updateChordsInternal();

        statusText = "Detected key: " + MusicTheory::pitchClassName(key.root) + " "
                   + MusicTheory::scaleName(key.scale)
                   + " (" + juce::String(static_cast<int>(std::round(key.confidence * 100.0f))) + "%)";
    }
    publishPlaybackSnapshot();
    triggerAsyncUpdate();
    return key;
}

std::vector<ChordEvent> MidMakerAudioProcessor::getDetectedChords() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return detectedChords;
}

void MidMakerAudioProcessor::auditionChord(int rootPitchClass, bool isMinor, float velocity)
{
    if (isDrumMode())
        return;

    const auto triad = MusicTheory::buildTriadMidiNotes(rootPitchClass, isMinor, 48);
    for (int m : triad)
        auditionNoteOn(m, velocity);

    juce::Timer::callAfterDelay(420, [this, triad] {
        for (int m : triad)
            auditionNoteOff(m);
    });
}

void MidMakerAudioProcessor::insertChordAtPlayhead(int rootPitchClass, bool isMinor)
{
    if (isDrumMode())
        return;

    const double startSec = playheadSec.load(std::memory_order_relaxed);
    double beatDur = 1.0;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        const double bpm = std::clamp(postProcessSettings.syncToHostBpm ? hostBpm.load(std::memory_order_relaxed) : postProcessSettings.bpm, 40.0, 240.0);
        beatDur = 2.0 * (60.0 / bpm); // 2-beat chord block

        undoStack.push_back(currentNotes);
        if (undoStack.size() > 40)
            undoStack.pop_front();
        redoStack.clear();

        for (auto& n : currentNotes)
            n.selected = false;

        const auto triad = MusicTheory::buildTriadMidiNotes(rootPitchClass, isMinor, 48);
        for (int m : triad)
        {
            NoteEvent ev;
            ev.id = allocateNoteId();
            ev.midiNote = m;
            ev.startSec = startSec;
            ev.durationSec = beatDur;
            ev.velocity = 0.78f;
            ev.amplitude = 0.78f;
            ev.selected = true;
            currentNotes.push_back(ev);
        }
        hasManualEdits = true;
        updateChordsInternal();
    }

    auditionChord(rootPitchClass, isMinor, 0.75f);
    publishPlaybackSnapshot();
    triggerAsyncUpdate();
}

//==============================================================================
std::vector<NoteEvent> MidMakerAudioProcessor::getNotes() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return currentNotes;
}

void MidMakerAudioProcessor::setEditedNotes(const std::vector<NoteEvent>& newNotes, bool pushUndo)
{
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (pushUndo)
        {
            undoStack.push_back(currentNotes);
            if (undoStack.size() > 40)
                undoStack.pop_front();
            redoStack.clear();
        }
        currentNotes = newNotes;
        hasManualEdits = true;
        updateChordsInternal();
    }
    publishPlaybackSnapshot();
    triggerAsyncUpdate();
}

void MidMakerAudioProcessor::resetEditsToRawDecoded()
{
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (isDrumMode() ? !cachedDrumFeatures.isValid() : !cachedPosteriors.isValid())
            return;
        undoStack.push_back(currentNotes);
        hasManualEdits = false;
        redecodeNotesInternal();
        updateChordsInternal();
    }
    publishPlaybackSnapshot();
    triggerAsyncUpdate();
}

bool MidMakerAudioProcessor::canUndo() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return !undoStack.empty();
}

bool MidMakerAudioProcessor::canRedo() const
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return !redoStack.empty();
}

void MidMakerAudioProcessor::undo()
{
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (undoStack.empty())
            return;
        redoStack.push_back(currentNotes);
        currentNotes = std::move(undoStack.back());
        undoStack.pop_back();
    }
    publishPlaybackSnapshot();
    triggerAsyncUpdate();
}

void MidMakerAudioProcessor::redo()
{
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        if (redoStack.empty())
            return;
        undoStack.push_back(currentNotes);
        currentNotes = std::move(redoStack.back());
        redoStack.pop_back();
    }
    publishPlaybackSnapshot();
    triggerAsyncUpdate();
}

//==============================================================================
double MidMakerAudioProcessor::getAudioDurationSec() const noexcept
{
    std::lock_guard<std::mutex> lock(stateMutex);
    if (loadedAudio.getNumSamples() <= 0 || loadedSampleRate <= 0.0)
        return 0.0;
    return static_cast<double>(loadedAudio.getNumSamples()) / loadedSampleRate;
}

double MidMakerAudioProcessor::getTotalTimelineDurationSec() const noexcept
{
    std::lock_guard<std::mutex> lock(stateMutex);
    double dur = (loadedAudio.getNumSamples() > 0 && loadedSampleRate > 0.0)
        ? (static_cast<double>(loadedAudio.getNumSamples()) / loadedSampleRate)
        : 0.0;
    for (const auto& n : currentNotes)
        dur = std::max(dur, n.endSec() + 0.5);
    return std::max(8.0, dur);
}

bool MidMakerAudioProcessor::hasAudioLoaded() const noexcept
{
    std::lock_guard<std::mutex> lock(stateMutex);
    return loadedAudio.getNumSamples() > 0;
}

std::vector<std::pair<float, float>> MidMakerAudioProcessor::getWaveformPeaks(int numBuckets) const
{
    std::vector<std::pair<float, float>> peaks;
    if (numBuckets <= 0)
        return peaks;

    std::lock_guard<std::mutex> lock(stateMutex);
    const int totalSamples = loadedAudio.getNumSamples();
    if (totalSamples <= 0 || loadedAudio.getNumChannels() <= 0)
        return peaks;

    peaks.resize(static_cast<size_t>(numBuckets), { 0.0f, 0.0f });
    const int numCh = loadedAudio.getNumChannels();
    const double samplesPerBucket = static_cast<double>(totalSamples) / static_cast<double>(numBuckets);

    for (int b = 0; b < numBuckets; ++b)
    {
        const int s0 = static_cast<int>(std::floor(static_cast<double>(b) * samplesPerBucket));
        const int s1 = std::min(totalSamples, std::max(s0 + 1, static_cast<int>(std::ceil(static_cast<double>(b + 1) * samplesPerBucket))));
        float lo = 0.0f, hi = 0.0f;
        const int step = std::max(1, (s1 - s0) / 128);
        for (int i = s0; i < s1; i += step)
        {
            float v = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                v += loadedAudio.getSample(ch, i);
            v /= static_cast<float>(numCh);
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        peaks[static_cast<size_t>(b)] = { lo, hi };
    }
    return peaks;
}

//==============================================================================
void MidMakerAudioProcessor::setPlaying(bool shouldPlay)
{
    if (!shouldPlay)
    {
        playingActive.store(false, std::memory_order_relaxed);
        needsAllNotesOff.store(true, std::memory_order_relaxed);
    }
    else
    {
        needsAllNotesOff.store(true, std::memory_order_relaxed);
        playingActive.store(true, std::memory_order_relaxed);
    }
}

void MidMakerAudioProcessor::setPlayheadSec(double sec)
{
    const double maxDur = getTotalTimelineDurationSec();
    playheadSec.store(std::clamp(sec, 0.0, maxDur), std::memory_order_relaxed);
    needsAllNotesOff.store(true, std::memory_order_relaxed);
}

void MidMakerAudioProcessor::scrubToSec(double sec)
{
    const double maxDur = getTotalTimelineDurationSec();
    const double clamped = std::clamp(sec, 0.0, maxDur);
    playheadSec.store(clamped, std::memory_order_relaxed);
    needsAllNotesOff.store(true, std::memory_order_relaxed);

    if (!playingActive.load(std::memory_order_relaxed))
    {
        const double prev = scrubGrainTargetSec.load(std::memory_order_relaxed);
        if (!scrubGrainPending.load(std::memory_order_relaxed) && std::abs(clamped - prev) >= 0.012)
        {
            scrubGrainTargetSec.store(clamped, std::memory_order_relaxed);
            scrubGrainPending.store(true, std::memory_order_relaxed);
        }
    }
}

void MidMakerAudioProcessor::stopScrubbing()
{
    scrubGrainPending.store(false, std::memory_order_relaxed);
}

void MidMakerAudioProcessor::setLoopRegion(double startSec, double endSec)
{
    const double s = std::max(0.0, std::min(startSec, endSec));
    const double e = std::max(s, std::max(startSec, endSec));
    loopStartSec.store(s, std::memory_order_relaxed);
    loopEndSec.store(e, std::memory_order_relaxed);
}

std::pair<double, double> MidMakerAudioProcessor::getLoopRegion() const
{
    return { loopStartSec.load(std::memory_order_relaxed), loopEndSec.load(std::memory_order_relaxed) };
}

void MidMakerAudioProcessor::auditionNoteOn(int midiNote, float velocity)
{
    int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
    auditionFifo.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0)
    {
        auditionQueue[static_cast<size_t>(s1)] = { midiNote, velocity, true };
        auditionFifo.finishedWrite(1);
    }
}

void MidMakerAudioProcessor::auditionNoteOff(int midiNote)
{
    int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
    auditionFifo.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0)
    {
        auditionQueue[static_cast<size_t>(s1)] = { midiNote, 0.0f, false };
        auditionFifo.finishedWrite(1);
    }
}

juce::File MidMakerAudioProcessor::exportMidiToTempFile() const
{
    std::vector<NoteEvent> notesCopy;
    std::vector<ChordEvent> chordsCopy;
    double bpm = 120.0;
    bool bends = true;
    bool drums = isDrumMode();
    juce::String baseName;

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        notesCopy = currentNotes;
        chordsCopy = detectedChords;
        bpm = postProcessSettings.syncToHostBpm ? hostBpm.load(std::memory_order_relaxed) : postProcessSettings.bpm;
        bends = transcriptionSettings.includePitchBends;
        baseName = sourceName.isEmpty() ? "MidMaker" : sourceName;
    }

    const juce::String suffix = drums ? "_MidMaker_Drums.mid" : "_MidMaker.mid";
    const juce::String safeName = juce::File::createLegalFileName(baseName) + suffix;
    const juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("MidMakerExports");
    dir.createDirectory();
    const juce::File target = dir.getChildFile(safeName);
    MusicTheory::writeMidiFile(notesCopy, bpm, bends, target, drums, chordsCopy);
    return target;
}

bool MidMakerAudioProcessor::exportMidiToFile(const juce::File& targetFile) const
{
    std::vector<NoteEvent> notesCopy;
    std::vector<ChordEvent> chordsCopy;
    double bpm = 120.0;
    bool bends = true;
    bool drums = isDrumMode();
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        notesCopy = currentNotes;
        chordsCopy = detectedChords;
        bpm = postProcessSettings.syncToHostBpm ? hostBpm.load(std::memory_order_relaxed) : postProcessSettings.bpm;
        bends = transcriptionSettings.includePitchBends;
    }
    return MusicTheory::writeMidiFile(notesCopy, bpm, bends, targetFile, drums, chordsCopy);
}

//==============================================================================
void MidMakerAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    juce::ValueTree state("MidMakerState");
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        state.setProperty("onsetThreshold", transcriptionSettings.onsetThreshold, nullptr);
        state.setProperty("frameThreshold", transcriptionSettings.frameThreshold, nullptr);
        state.setProperty("minNoteLengthMs", transcriptionSettings.minNoteLengthMs, nullptr);
        state.setProperty("minMidiNote", transcriptionSettings.minMidiNote, nullptr);
        state.setProperty("maxMidiNote", transcriptionSettings.maxMidiNote, nullptr);
        state.setProperty("includePitchBends", transcriptionSettings.includePitchBends, nullptr);
        state.setProperty("melodiaTrick", transcriptionSettings.melodiaTrick, nullptr);

        state.setProperty("bpm", postProcessSettings.bpm, nullptr);
        state.setProperty("syncToHostBpm", postProcessSettings.syncToHostBpm, nullptr);
        state.setProperty("quantizeGrid", static_cast<int>(postProcessSettings.quantizeGrid), nullptr);
        state.setProperty("quantizeStrength", postProcessSettings.quantizeStrength, nullptr);
        state.setProperty("scaleRoot", postProcessSettings.scaleRoot, nullptr);
        state.setProperty("scaleType", static_cast<int>(postProcessSettings.scaleType), nullptr);
        state.setProperty("snapToScale", postProcessSettings.snapToScale, nullptr);
        state.setProperty("transpose", postProcessSettings.transposeSemitones, nullptr);

        state.setProperty("liveEnabled", liveMidiSettings.enabled, nullptr);
        state.setProperty("liveMonitor", liveMidiSettings.monitorSynth, nullptr);
        state.setProperty("livePitchBend", liveMidiSettings.sendPitchBend, nullptr);
        state.setProperty("liveGateDb", liveMidiSettings.gateThresholdDb, nullptr);
        state.setProperty("audioMidiMix", audioMidiMix.load(std::memory_order_relaxed), nullptr);

        juce::ValueTree notesTree("Notes");
        for (const auto& n : currentNotes)
        {
            juce::ValueTree nt("Note");
            nt.setProperty("m", n.midiNote, nullptr);
            nt.setProperty("s", n.startSec, nullptr);
            nt.setProperty("d", n.durationSec, nullptr);
            nt.setProperty("v", n.velocity, nullptr);
            notesTree.appendChild(nt, nullptr);
        }
        state.appendChild(notesTree, nullptr);
    }

    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void MidMakerAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        auto state = juce::ValueTree::fromXml(*xml);
        if (!state.isValid() || !state.hasType("MidMakerState"))
            return;

        {
            std::lock_guard<std::mutex> lock(stateMutex);
            transcriptionSettings.onsetThreshold = static_cast<float>(state.getProperty("onsetThreshold", 0.50f));
            transcriptionSettings.frameThreshold = static_cast<float>(state.getProperty("frameThreshold", 0.30f));
            transcriptionSettings.minNoteLengthMs = static_cast<float>(state.getProperty("minNoteLengthMs", 127.7f));
            transcriptionSettings.minMidiNote = static_cast<int>(state.getProperty("minMidiNote", 21));
            transcriptionSettings.maxMidiNote = static_cast<int>(state.getProperty("maxMidiNote", 108));
            transcriptionSettings.includePitchBends = static_cast<bool>(state.getProperty("includePitchBends", true));
            transcriptionSettings.melodiaTrick = static_cast<bool>(state.getProperty("melodiaTrick", true));

            postProcessSettings.bpm = static_cast<double>(state.getProperty("bpm", 120.0));
            postProcessSettings.syncToHostBpm = static_cast<bool>(state.getProperty("syncToHostBpm", true));
            postProcessSettings.quantizeGrid = static_cast<QuantizeGrid>(static_cast<int>(state.getProperty("quantizeGrid", 0)));
            postProcessSettings.quantizeStrength = static_cast<float>(state.getProperty("quantizeStrength", 1.0f));
            postProcessSettings.scaleRoot = static_cast<int>(state.getProperty("scaleRoot", 0));
            postProcessSettings.scaleType = static_cast<ScaleType>(static_cast<int>(state.getProperty("scaleType", 0)));
            postProcessSettings.snapToScale = static_cast<bool>(state.getProperty("snapToScale", false));
            postProcessSettings.transposeSemitones = static_cast<int>(state.getProperty("transpose", 0));

            liveMidiSettings.enabled = static_cast<bool>(state.getProperty("liveEnabled", false));
            liveMidiSettings.monitorSynth = static_cast<bool>(state.getProperty("liveMonitor", false));
            liveMidiSettings.sendPitchBend = static_cast<bool>(state.getProperty("livePitchBend", true));
            liveMidiSettings.gateThresholdDb = static_cast<float>(state.getProperty("liveGateDb", -36.0f));
            audioMidiMix.store(static_cast<float>(state.getProperty("audioMidiMix", 0.5f)), std::memory_order_relaxed);

            auto notesTree = state.getChildWithName("Notes");
            if (notesTree.isValid() && notesTree.getNumChildren() > 0)
            {
                currentNotes.clear();
                for (int i = 0; i < notesTree.getNumChildren(); ++i)
                {
                    auto nt = notesTree.getChild(i);
                    NoteEvent ev;
                    ev.id = allocateNoteId();
                    ev.midiNote = static_cast<int>(nt.getProperty("m", 60));
                    ev.startSec = static_cast<double>(nt.getProperty("s", 0.0));
                    ev.durationSec = static_cast<double>(nt.getProperty("d", 0.25));
                    ev.velocity = static_cast<float>(nt.getProperty("v", 0.8f));
                    currentNotes.push_back(ev);
                }
                hasManualEdits = true;
            }
        }
        publishPlaybackSnapshot();
        triggerAsyncUpdate();
    }
}

void MidMakerAudioProcessor::handleAsyncUpdate()
{
    if (onStateChanged)
        onStateChanged();
}

} // namespace midmaker

// JUCE plugin entry point
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new midmaker::MidMakerAudioProcessor();
}
