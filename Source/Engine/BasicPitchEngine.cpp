#include "BasicPitchEngine.h"

#include "BinaryData.h"
#include <juce_dsp/juce_dsp.h>

#ifdef _WIN32
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

#ifndef ORT_API_MANUAL_INIT
 #define ORT_API_MANUAL_INIT 1
#endif
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numeric>

namespace midmaker
{

namespace
{

// Static anchor inside our binary (EXE or VST3 DLL) so we locate onnxruntime.dll in the exact same directory
void moduleAddressAnchor() {}

struct OrtDllLoader
{
    std::mutex mutex;
    bool initialized = false;
    juce::String error;
#ifdef _WIN32
    HMODULE hDll = nullptr;
#endif

    bool ensureLoaded()
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (initialized)
            return true;

#ifdef _WIN32
        HMODULE selfModule = nullptr;
        wchar_t modulePath[MAX_PATH] = {};
        if (GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&moduleAddressAnchor),
                &selfModule))
        {
            GetModuleFileNameW(selfModule, modulePath, MAX_PATH);
        }

        juce::File moduleFile { juce::String(modulePath) };
        juce::File siblingDll = moduleFile.getParentDirectory().getChildFile("onnxruntime.dll");

        if (siblingDll.existsAsFile())
        {
            hDll = LoadLibraryExW(
                siblingDll.getFullPathName().toWideCharPointer(),
                nullptr,
                LOAD_WITH_ALTERED_SEARCH_PATH);
        }

        if (hDll == nullptr)
            hDll = LoadLibraryW(L"onnxruntime.dll");

        if (hDll == nullptr)
        {
            error = "Could not load onnxruntime.dll (searched next to binary: "
                    + siblingDll.getFullPathName() + ").";
            return false;
        }

        using GetApiBaseFn = const OrtApiBase* (ORT_API_CALL*)();
        auto getApiBase = reinterpret_cast<GetApiBaseFn>(GetProcAddress(hDll, "OrtGetApiBase"));
        if (getApiBase == nullptr)
        {
            error = "onnxruntime.dll does not export OrtGetApiBase.";
            return false;
        }

        const OrtApiBase* apiBase = getApiBase();
        if (apiBase == nullptr)
        {
            error = "OrtGetApiBase() returned null.";
            return false;
        }

        const OrtApi* api = apiBase->GetApi(ORT_API_VERSION);
        if (api == nullptr)
        {
            // Fallback to a widely compatible older API version if newer DLL differs
            api = apiBase->GetApi(17);
        }
        if (api == nullptr)
        {
            error = "Failed to obtain compatible OrtApi from onnxruntime.dll.";
            return false;
        }

        Ort::InitApi(api);
        initialized = true;
        return true;
#else
        error = "Dynamic ONNX Runtime loader currently implemented for Windows.";
        return false;
#endif
    }
};

OrtDllLoader& getOrtLoader()
{
    static OrtDllLoader loader;
    return loader;
}

std::vector<float> mixAndResampleTo22050(const juce::AudioBuffer<float>& input, double sourceSampleRate)
{
    const int numSamples = input.getNumSamples();
    const int numChannels = input.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0 || sourceSampleRate <= 0.0)
        return {};

    // Mix down to mono
    std::vector<float> mono(static_cast<size_t>(numSamples), 0.0f);
    const float invCh = 1.0f / static_cast<float>(numChannels);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* src = input.getReadPointer(ch);
        for (int i = 0; i < numSamples; ++i)
            mono[static_cast<size_t>(i)] += src[i] * invCh;
    }

    if (std::abs(sourceSampleRate - static_cast<double>(BasicPitchEngine::kModelSampleRate)) < 1.0)
        return mono;

    // Apply 4th-order Butterworth anti-aliasing lowpass before downsampling
    if (sourceSampleRate > static_cast<double>(BasicPitchEngine::kModelSampleRate))
    {
        const double cutoff = 0.45 * static_cast<double>(BasicPitchEngine::kModelSampleRate);
        auto coeffs = juce::dsp::IIR::Coefficients<float>::makeLowPass(sourceSampleRate, static_cast<float>(cutoff));
        juce::dsp::IIR::Filter<float> filter1(coeffs);
        juce::dsp::IIR::Filter<float> filter2(coeffs);
        filter1.reset();
        filter2.reset();
        for (float& s : mono)
            s = filter2.processSample(filter1.processSample(s));
    }

    const double ratio = sourceSampleRate / static_cast<double>(BasicPitchEngine::kModelSampleRate);
    const int outLength = std::max(1, static_cast<int>(std::ceil(static_cast<double>(numSamples) / ratio)));
    std::vector<float> resampled(static_cast<size_t>(outLength), 0.0f);

    // Pad input slightly for Lagrange interpolator tail safety
    std::vector<float> padded = mono;
    padded.resize(padded.size() + 16, 0.0f);

    juce::LagrangeInterpolator interpolator;
    interpolator.reset();
    interpolator.process(ratio, padded.data(), resampled.data(), outLength);

    return resampled;
}

// Port of Basic Pitch's get_infered_onsets(onsets, frames, n_diff=2)
std::vector<float> computeInferredOnsets(
    const std::vector<float>& onsets,
    const std::vector<float>& frames,
    int numFrames,
    int nDiff = 2)
{
    const size_t total = static_cast<size_t>(numFrames) * BasicPitchEngine::kNumNotes;
    std::vector<float> diffs(total, 0.0f);

    float maxDiff = 0.0f;
    float maxOnset = 0.0f;
    for (float v : onsets)
        maxOnset = std::max(maxOnset, v);

    for (int t = 0; t < numFrames; ++t)
    {
        for (int f = 0; f < BasicPitchEngine::kNumNotes; ++f)
        {
            const float cur = frames[static_cast<size_t>(t) * BasicPitchEngine::kNumNotes + static_cast<size_t>(f)];
            float minPrev = cur;
            for (int d = 1; d <= nDiff; ++d)
            {
                const int prevT = t - d;
                const float prevVal = (prevT >= 0)
                    ? frames[static_cast<size_t>(prevT) * BasicPitchEngine::kNumNotes + static_cast<size_t>(f)]
                    : 0.0f;
                minPrev = std::min(minPrev, prevVal);
            }
            const float diff = (t < nDiff) ? 0.0f : std::max(0.0f, cur - minPrev);
            diffs[static_cast<size_t>(t) * BasicPitchEngine::kNumNotes + static_cast<size_t>(f)] = diff;
            maxDiff = std::max(maxDiff, diff);
        }
    }

    const float scale = (maxDiff > 1e-6f && maxOnset > 1e-6f) ? (maxOnset / maxDiff) : 1.0f;
    std::vector<float> merged(total, 0.0f);
    for (size_t i = 0; i < total; ++i)
        merged[i] = std::max(onsets[i], diffs[i] * scale);

    return merged;
}

// Port of Basic Pitch's get_pitch_bends(contours, notes, n_bins_tolerance=25)
void populatePitchBends(
    const std::vector<float>& contours,
    int numFrames,
    NoteEvent& note,
    int startFrame,
    int endFrame)
{
    constexpr int kBinsPerSemitone = 3;
    constexpr int kTolerance = 25;
    constexpr int kWindowLen = 2 * kTolerance + 1;

    // Triangular/Gaussian-like preference centered on the note's nominal contour bin
    std::array<float, kWindowLen> weights {};
    for (int i = 0; i < kWindowLen; ++i)
    {
        const float dist = std::abs(static_cast<float>(i - kTolerance)) / static_cast<float>(kTolerance + 1);
        weights[static_cast<size_t>(i)] = 1.0f - 0.5f * dist;
    }

    const int noteBin = note.midiNote - BasicPitchEngine::kMidiOffset;
    const int centerContourBin = noteBin * kBinsPerSemitone + 1;
    const int clampedStart = std::clamp(startFrame, 0, numFrames - 1);
    const int clampedEnd = std::clamp(endFrame, clampedStart + 1, numFrames);

    note.pitchBends.clear();
    note.pitchBends.reserve(static_cast<size_t>(clampedEnd - clampedStart));

    for (int t = clampedStart; t < clampedEnd; ++t)
    {
        const float* row = &contours[static_cast<size_t>(t) * BasicPitchEngine::kNumContours];
        float bestScore = -1.0f;
        int bestOffset = 0;

        for (int offset = -kTolerance; offset <= kTolerance; ++offset)
        {
            const int bin = centerContourBin + offset;
            if (bin < 0 || bin >= BasicPitchEngine::kNumContours)
                continue;
            const float score = row[bin] * weights[static_cast<size_t>(offset + kTolerance)];
            if (score > bestScore)
            {
                bestScore = score;
                bestOffset = offset;
            }
        }

        // Clamp extreme octave/harmonic jumps to +/- 6 bins (+/- 2 semitones)
        bestOffset = std::clamp(bestOffset, -6, 6);
        note.pitchBends.push_back(bestOffset);
    }
}

} // namespace

struct BasicPitchEngine::Impl
{
    std::mutex sessionMutex;
    std::unique_ptr<Ort::Env> env;
    std::unique_ptr<Ort::Session> session;
    std::string inputName = "serving_default_input_2:0";
    std::string noteOutName = "StatefulPartitionedCall:1";
    std::string onsetOutName = "StatefulPartitionedCall:2";
    std::string contourOutName = "StatefulPartitionedCall:0";
    bool ready = false;
    juce::String lastError;
};

BasicPitchEngine::BasicPitchEngine()
    : impl(std::make_unique<Impl>())
{
}

BasicPitchEngine::~BasicPitchEngine() = default;

bool BasicPitchEngine::initialize(juce::String& errorMessageOut)
{
    std::lock_guard<std::mutex> lock(impl->sessionMutex);
    if (impl->ready)
        return true;

    auto& loader = getOrtLoader();
    if (!loader.ensureLoaded())
    {
        impl->lastError = loader.error;
        errorMessageOut = impl->lastError;
        return false;
    }

    try
    {
        impl->env = std::make_unique<Ort::Env>(ORT_LOGGING_LEVEL_WARNING, "MidMakerBasicPitch");
        Ort::SessionOptions opts;
        opts.SetIntraOpNumThreads(std::max(1, std::min(4, juce::SystemStats::getNumCpus())));
        opts.SetInterOpNumThreads(1);
        opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);

        impl->session = std::make_unique<Ort::Session>(
            *impl->env,
            BinaryData::nmp_onnx,
            static_cast<size_t>(BinaryData::nmp_onnxSize),
            opts);

        // Verify input/output tensor names dynamically so we never fail on subtle export naming differences
        Ort::AllocatorWithDefaultOptions allocator;
        if (impl->session->GetInputCount() > 0)
        {
            auto inName = impl->session->GetInputNameAllocated(0, allocator);
            if (inName && inName.get()[0] != '\0')
                impl->inputName = inName.get();
        }

        const size_t outCount = impl->session->GetOutputCount();
        std::vector<std::string> outNames;
        std::vector<std::vector<int64_t>> outShapes;
        for (size_t i = 0; i < outCount; ++i)
        {
            auto name = impl->session->GetOutputNameAllocated(i, allocator);
            outNames.emplace_back(name ? name.get() : "");
            auto typeInfo = impl->session->GetOutputTypeInfo(i);
            auto tensorInfo = typeInfo.GetTensorTypeAndShapeInfo();
            outShapes.push_back(tensorInfo.GetShape());
        }

        // Standard Spotify Basic Pitch ONNX mapping:
        // StatefulPartitionedCall:0 -> contour [B, 172, 264]
        // StatefulPartitionedCall:1 -> note    [B, 172, 88]
        // StatefulPartitionedCall:2 -> onset   [B, 172, 88]
        bool foundNote = false, foundOnset = false, foundContour = false;
        for (size_t i = 0; i < outNames.size(); ++i)
        {
            const auto& n = outNames[i];
            const auto lastDim = (!outShapes[i].empty()) ? outShapes[i].back() : -1;
            if (lastDim == kNumContours || n == "StatefulPartitionedCall:0" || n.find("contour") != std::string::npos)
            {
                impl->contourOutName = n;
                foundContour = true;
            }
            else if (n == "StatefulPartitionedCall:1" || n.find("note") != std::string::npos)
            {
                impl->noteOutName = n;
                foundNote = true;
            }
            else if (n == "StatefulPartitionedCall:2" || n.find("onset") != std::string::npos)
            {
                impl->onsetOutName = n;
                foundOnset = true;
            }
        }

        if (!(foundNote && foundOnset && foundContour))
        {
            impl->lastError = "Unexpected Basic Pitch ONNX output layout.";
            errorMessageOut = impl->lastError;
            return false;
        }

        impl->ready = true;
        impl->lastError.clear();
        return true;
    }
    catch (const Ort::Exception& e)
    {
        impl->lastError = juce::String("ONNX Runtime error: ") + e.what();
        errorMessageOut = impl->lastError;
        return false;
    }
    catch (const std::exception& e)
    {
        impl->lastError = juce::String("Basic Pitch init failed: ") + e.what();
        errorMessageOut = impl->lastError;
        return false;
    }
}

bool BasicPitchEngine::isReady() const noexcept
{
    return impl != nullptr && impl->ready;
}

juce::String BasicPitchEngine::getLastError() const
{
    return impl ? impl->lastError : juce::String();
}

double BasicPitchEngine::frameToTimeSec(int unwrappedFrame) noexcept
{
    if (unwrappedFrame <= 0)
        return 0.0;
    const int w = unwrappedFrame / kKeptFramesPerWindow;
    const int fInWindow = (unwrappedFrame % kKeptFramesPerWindow) + kHalfOverlapFrames;
    const double samplePos = static_cast<double>(w) * static_cast<double>(kHopSamples)
                           - static_cast<double>(kHalfOverlapSamples)
                           + static_cast<double>(fInWindow) * static_cast<double>(kFftHop);
    return std::max(0.0, samplePos / static_cast<double>(kModelSampleRate));
}

bool BasicPitchEngine::runInference(
    const juce::AudioBuffer<float>& audio,
    double sampleRate,
    BasicPitchPosteriors& outPosteriors,
    const std::function<void(float)>& progressCallback,
    const std::atomic<bool>* cancelFlag)
{
    outPosteriors.clear();

    if (!impl->ready)
    {
        juce::String err;
        if (!initialize(err))
            return false;
    }

    if (audio.getNumSamples() == 0 || sampleRate <= 0.0)
        return false;

    const auto resampled = mixAndResampleTo22050(audio, sampleRate);
    if (resampled.empty())
        return false;

    const double originalDurationSec = static_cast<double>(resampled.size()) / static_cast<double>(kModelSampleRate);

    // Zero-pad front with kHalfOverlapSamples (3840 samples) matching Spotify Basic Pitch windowing
    std::vector<float> padded;
    padded.reserve(resampled.size() + static_cast<size_t>(kHalfOverlapSamples) + static_cast<size_t>(kAudioNSamples));
    padded.insert(padded.end(), static_cast<size_t>(kHalfOverlapSamples), 0.0f);
    padded.insert(padded.end(), resampled.begin(), resampled.end());

    const size_t totalNeededLength = resampled.size() + static_cast<size_t>(kHalfOverlapSamples);
    const int numWindows = std::max(1, static_cast<int>((totalNeededLength + static_cast<size_t>(kHopSamples) - 1) / static_cast<size_t>(kHopSamples)));

    const int maxPossibleFrames = numWindows * kKeptFramesPerWindow;
    outPosteriors.frames.reserve(static_cast<size_t>(maxPossibleFrames) * kNumNotes);
    outPosteriors.onsets.reserve(static_cast<size_t>(maxPossibleFrames) * kNumNotes);
    outPosteriors.contours.reserve(static_cast<size_t>(maxPossibleFrames) * kNumContours);

    std::vector<float> windowBuf(static_cast<size_t>(kAudioNSamples), 0.0f);
    const std::array<int64_t, 3> inputShape = { 1, kAudioNSamples, 1 };

    const char* inputNames[1] = { impl->inputName.c_str() };
    const char* outputNames[3] = {
        impl->noteOutName.c_str(),
        impl->onsetOutName.c_str(),
        impl->contourOutName.c_str()
    };

    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    try
    {
        std::lock_guard<std::mutex> lock(impl->sessionMutex);

        for (int w = 0; w < numWindows; ++w)
        {
            if (cancelFlag != nullptr && cancelFlag->load(std::memory_order_relaxed))
            {
                outPosteriors.clear();
                return false;
            }

            std::fill(windowBuf.begin(), windowBuf.end(), 0.0f);
            const size_t startSample = static_cast<size_t>(w) * static_cast<size_t>(kHopSamples);
            if (startSample < padded.size())
            {
                const size_t copyCount = std::min(static_cast<size_t>(kAudioNSamples), padded.size() - startSample);
                std::copy_n(padded.data() + startSample, copyCount, windowBuf.data());
            }

            Ort::Value inputTensor = Ort::Value::CreateTensor<float>(
                memInfo,
                windowBuf.data(),
                windowBuf.size(),
                inputShape.data(),
                inputShape.size());

            auto outputs = impl->session->Run(
                Ort::RunOptions { nullptr },
                inputNames,
                &inputTensor,
                1,
                outputNames,
                3);

            const float* noteData = outputs[0].GetTensorData<float>();
            const float* onsetData = outputs[1].GetTensorData<float>();
            const float* contourData = outputs[2].GetTensorData<float>();

            // Trim kHalfOverlapFrames (15) from each side -> 142 unwrapped frames per window
            for (int f = kHalfOverlapFrames; f < kWindowFrames - kHalfOverlapFrames; ++f)
            {
                const size_t noteRow = static_cast<size_t>(f) * kNumNotes;
                const size_t contourRow = static_cast<size_t>(f) * kNumContours;

                outPosteriors.frames.insert(outPosteriors.frames.end(), noteData + noteRow, noteData + noteRow + kNumNotes);
                outPosteriors.onsets.insert(outPosteriors.onsets.end(), onsetData + noteRow, onsetData + noteRow + kNumNotes);
                outPosteriors.contours.insert(outPosteriors.contours.end(), contourData + contourRow, contourData + contourRow + kNumContours);
            }

            if (progressCallback)
                progressCallback(static_cast<float>(w + 1) / static_cast<float>(numWindows));
        }
    }
    catch (const Ort::Exception& e)
    {
        impl->lastError = juce::String("ONNX inference error: ") + e.what();
        outPosteriors.clear();
        return false;
    }

    // Trim trailing frames strictly past the original audio duration
    int totalFrames = numWindows * kKeptFramesPerWindow;
    while (totalFrames > 1 && frameToTimeSec(totalFrames - 1) > originalDurationSec + 0.02)
        --totalFrames;

    outPosteriors.numFrames = totalFrames;
    outPosteriors.audioDurationSec = originalDurationSec;
    outPosteriors.frames.resize(static_cast<size_t>(totalFrames) * kNumNotes);
    outPosteriors.onsets.resize(static_cast<size_t>(totalFrames) * kNumNotes);
    outPosteriors.contours.resize(static_cast<size_t>(totalFrames) * kNumContours);
    return true;
}

std::vector<NoteEvent> BasicPitchEngine::decodeNotes(
    const BasicPitchPosteriors& posteriors,
    const TranscriptionSettings& settings)
{
    std::vector<NoteEvent> notes;
    if (!posteriors.isValid())
        return notes;

    const int nFrames = posteriors.numFrames;
    const float onsetThresh = std::clamp(settings.onsetThreshold, 0.02f, 0.99f);
    const float frameThresh = std::clamp(settings.frameThreshold, 0.02f, 0.99f);
    const int minNoteLenFrames = std::max(1, static_cast<int>(std::round((settings.minNoteLengthMs * 0.001) * (static_cast<double>(kModelSampleRate) / static_cast<double>(kFftHop)))));
    const int energyTol = std::max(1, settings.energyTolerance);
    const int minBin = std::clamp(settings.minMidiNote - kMidiOffset, 0, kNumNotes - 1);
    const int maxBin = std::clamp(settings.maxMidiNote - kMidiOffset, minBin, kNumNotes - 1);

    const std::vector<float> effectiveOnsets = settings.inferOnsets
        ? computeInferredOnsets(posteriors.onsets, posteriors.frames, nFrames)
        : posteriors.onsets;

    std::vector<float> remainingEnergy = posteriors.frames;
    auto at = [](const std::vector<float>& m, int t, int f) -> float {
        return m[static_cast<size_t>(t) * kNumNotes + static_cast<size_t>(f)];
    };
    auto atMut = [](std::vector<float>& m, int t, int f) -> float& {
        return m[static_cast<size_t>(t) * kNumNotes + static_cast<size_t>(f)];
    };

    // Mask out-of-range frequency bins
    for (int t = 0; t < nFrames; ++t)
    {
        for (int f = 0; f < minBin; ++f)
            atMut(remainingEnergy, t, f) = 0.0f;
        for (int f = maxBin + 1; f < kNumNotes; ++f)
            atMut(remainingEnergy, t, f) = 0.0f;
    }

    // 1. Find onset peaks (local maxima along time axis >= onsetThresh)
    struct Peak { int t; int f; };
    std::vector<Peak> onsetPeaks;
    for (int t = 0; t < nFrames - 1; ++t)
    {
        for (int f = minBin; f <= maxBin; ++f)
        {
            const float val = at(effectiveOnsets, t, f);
            if (val < onsetThresh)
                continue;
            const float prev = (t > 0) ? at(effectiveOnsets, t - 1, f) : 0.0f;
            const float next = (t + 1 < nFrames) ? at(effectiveOnsets, t + 1, f) : 0.0f;
            if (val >= prev && val >= next)
                onsetPeaks.push_back({ t, f });
        }
    }

    uint64_t nextNoteId = 1;

    // Helper to finalize a note event
    auto emitNote = [&](int startF, int endF, int freqBin) {
        if (endF - startF < minNoteLenFrames)
            return;

        float sumAmp = 0.0f;
        float maxAmp = 0.0f;
        for (int k = startF; k < endF; ++k)
        {
            const float a = at(posteriors.frames, k, freqBin);
            sumAmp += a;
            maxAmp = std::max(maxAmp, a);
        }
        const float meanAmp = sumAmp / static_cast<float>(std::max(1, endF - startF));
        const float vel = std::clamp(0.25f + 0.75f * (0.65f * meanAmp + 0.35f * maxAmp), 0.12f, 1.0f);

        NoteEvent ev;
        ev.id = nextNoteId++;
        ev.midiNote = freqBin + kMidiOffset;
        ev.startSec = frameToTimeSec(startF);
        const double endSec = frameToTimeSec(endF);
        ev.durationSec = std::max(0.025, endSec - ev.startSec);
        ev.amplitude = meanAmp;
        ev.velocity = vel;

        if (settings.includePitchBends && !posteriors.contours.empty())
            populatePitchBends(posteriors.contours, nFrames, ev, startF, endF);

        notes.push_back(std::move(ev));
    };

    // 2. Process onset peaks in reverse time order (matching Spotify Basic Pitch note_creation.py)
    for (auto it = onsetPeaks.rbegin(); it != onsetPeaks.rend(); ++it)
    {
        const int noteStart = it->t;
        const int freqIdx = it->f;

        if (noteStart >= nFrames - 1)
            continue;

        int i = noteStart + 1;
        int k = 0; // consecutive frames below threshold
        while (i < nFrames - 1 && k < energyTol)
        {
            if (at(remainingEnergy, i, freqIdx) < frameThresh)
                ++k;
            else
                k = 0;
            ++i;
        }

        i -= k; // trim trailing below-threshold frames

        if (i - noteStart <= minNoteLenFrames)
            continue;

        // Zero consumed energy on this pitch and its adjacent +/-1 semitone bleeding bins
        for (int t = noteStart; t < i; ++t)
        {
            atMut(remainingEnergy, t, freqIdx) = 0.0f;
            if (freqIdx > 0)
                atMut(remainingEnergy, t, freqIdx - 1) = 0.0f;
            if (freqIdx + 1 < kNumNotes)
                atMut(remainingEnergy, t, freqIdx + 1) = 0.0f;
        }

        emitNote(noteStart, i, freqIdx);
    }

    // 3. Melodia trick: pick up sustained notes whose attack was softer than onsetThreshold
    if (settings.melodiaTrick)
    {
        while (true)
        {
            float maxVal = 0.0f;
            int peakT = -1;
            int peakF = -1;
            for (int t = 0; t < nFrames; ++t)
            {
                for (int f = minBin; f <= maxBin; ++f)
                {
                    const float v = at(remainingEnergy, t, f);
                    if (v > maxVal)
                    {
                        maxVal = v;
                        peakT = t;
                        peakF = f;
                    }
                }
            }

            if (maxVal <= frameThresh || peakT < 0)
                break;

            // Expand forward
            int iFwd = peakT + 1;
            int k = 0;
            while (iFwd < nFrames - 1 && k < energyTol)
            {
                if (at(remainingEnergy, iFwd, peakF) < frameThresh)
                    ++k;
                else
                    k = 0;
                ++iFwd;
            }
            iFwd -= k;

            // Expand backward
            int iBack = peakT - 1;
            k = 0;
            while (iBack > 0 && k < energyTol)
            {
                if (at(remainingEnergy, iBack, peakF) < frameThresh)
                    ++k;
                else
                    k = 0;
                --iBack;
            }
            iBack += k;
            const int noteStart = std::max(0, iBack);
            const int noteEnd = std::min(nFrames, std::max(noteStart + 1, iFwd));

            for (int t = noteStart; t < noteEnd; ++t)
            {
                atMut(remainingEnergy, t, peakF) = 0.0f;
                if (peakF > 0)
                    atMut(remainingEnergy, t, peakF - 1) = 0.0f;
                if (peakF + 1 < kNumNotes)
                    atMut(remainingEnergy, t, peakF + 1) = 0.0f;
            }

            emitNote(noteStart, noteEnd, peakF);
        }
    }

    // Sort chronologically
    std::sort(notes.begin(), notes.end(), [](const NoteEvent& a, const NoteEvent& b) {
        if (std::abs(a.startSec - b.startSec) > 1e-6)
            return a.startSec < b.startSec;
        return a.midiNote < b.midiNote;
    });

    return notes;
}

} // namespace midmaker
