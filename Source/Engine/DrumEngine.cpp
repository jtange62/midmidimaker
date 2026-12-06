#include "DrumEngine.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace midmaker
{

namespace
{
// Adaptive local median + mean threshold for crisp onset peak picking across dynamic grooves
std::vector<int> pickFluxPeaks(
    const std::vector<float>& flux,
    float sensitivity,
    int minSpacingFrames,
    float floorScale = 0.08f)
{
    std::vector<int> peaks;
    const int n = static_cast<int>(flux.size());
    if (n < 5)
        return peaks;

    float globalMax = 0.0f;
    float globalSum = 0.0f;
    for (float v : flux)
    {
        globalMax = std::max(globalMax, v);
        globalSum += v;
    }
    if (globalMax < 1e-5f)
        return peaks;

    const float globalMean = globalSum / static_cast<float>(n);
    // Higher sensitivity -> lower threshold multiplier
    const float sensClamped = std::clamp(sensitivity, 0.05f, 0.98f);
    const float localMult = 3.2f - sensClamped * 2.15f; // ~1.1 at 0.98 sens, ~3.1 at 0.05 sens
    const float absFloor = std::max(globalMax * (floorScale * (1.25f - sensClamped)), globalMean * 0.55f);

    const int halfWin = 12;
    int lastPeak = -minSpacingFrames;

    for (int t = 1; t < n - 1; ++t)
    {
        const float v = flux[static_cast<size_t>(t)];
        if (v < absFloor)
            continue;
        if (v < flux[static_cast<size_t>(t - 1)] || v <= flux[static_cast<size_t>(t + 1)])
            continue;

        const int w0 = std::max(0, t - halfWin);
        const int w1 = std::min(n, t + halfWin + 1);
        float localSum = 0.0f;
        for (int k = w0; k < w1; ++k)
            localSum += flux[static_cast<size_t>(k)];
        const float localMean = localSum / static_cast<float>(std::max(1, w1 - w0));

        if (v >= localMean * localMult)
        {
            if (t - lastPeak >= minSpacingFrames)
            {
                peaks.push_back(t);
                lastPeak = t;
            }
            else if (!peaks.empty() && v > flux[static_cast<size_t>(peaks.back())])
            {
                peaks.back() = t;
                lastPeak = t;
            }
        }
    }

    return peaks;
}
} // namespace

bool DrumEngine::analyzeAudio(
    const juce::AudioBuffer<float>& audio,
    double sampleRate,
    DrumFeatures& outFeatures,
    const std::function<void(float)>& progressCallback,
    const std::atomic<bool>* cancelFlag)
{
    outFeatures.clear();

    const int numSamples = audio.getNumSamples();
    const int numCh = audio.getNumChannels();
    if (numSamples < kFftSize || numCh <= 0 || sampleRate <= 8000.0)
        return false;

    // Mix down to mono
    std::vector<float> mono(static_cast<size_t>(numSamples), 0.0f);
    const float invCh = 1.0f / static_cast<float>(numCh);
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* src = audio.getReadPointer(ch);
        for (int i = 0; i < numSamples; ++i)
            mono[static_cast<size_t>(i)] += src[i] * invCh;
    }

    const int numFrames = std::max(1, (numSamples - kFftSize) / kHopSize + 1);
    outFeatures.numFrames = numFrames;
    outFeatures.sampleRate = sampleRate;
    outFeatures.hopSec = static_cast<double>(kHopSize) / sampleRate;
    outFeatures.audioDurationSec = static_cast<double>(numSamples) / sampleRate;

    outFeatures.fluxSub.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.fluxLowMid.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.fluxMid.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.fluxSnap.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.fluxHigh.assign(static_cast<size_t>(numFrames), 0.0f);

    outFeatures.energySub.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.energyLowMid.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.energySnap.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.energyHigh.assign(static_cast<size_t>(numFrames), 0.0f);
    outFeatures.energyTotal.assign(static_cast<size_t>(numFrames), 0.0f);

    // Precompute Hann window
    std::array<float, kFftSize> hann {};
    constexpr double kTwoPi = 6.28318530717958647692;
    for (int i = 0; i < kFftSize; ++i)
        hann[static_cast<size_t>(i)] = 0.5f * (1.0f - static_cast<float>(std::cos(kTwoPi * i / (kFftSize - 1))));

    juce::dsp::FFT fft(kFftOrder);
    std::array<float, kFftSize * 2> fftData {};
    constexpr int kBins = kFftSize / 2 + 1;
    std::array<float, kBins> prevMag {};

    const double binHz = sampleRate / static_cast<double>(kFftSize);
    auto freqToBin = [&](double hz) {
        return std::clamp(static_cast<int>(std::round(hz / binHz)), 1, kBins - 1);
    };

    const int bSub0 = freqToBin(30.0);
    const int bSub1 = freqToBin(135.0);
    const int bLowMid1 = freqToBin(360.0);
    const int bMid1 = freqToBin(2200.0);
    const int bSnap1 = freqToBin(6500.0);
    const int bHigh1 = std::min(kBins - 1, freqToBin(16000.0));

    for (int f = 0; f < numFrames; ++f)
    {
        if (cancelFlag != nullptr && (f & 63) == 0 && cancelFlag->load(std::memory_order_relaxed))
        {
            outFeatures.clear();
            return false;
        }

        const int start = f * kHopSize;
        fftData.fill(0.0f);
        for (int i = 0; i < kFftSize; ++i)
            fftData[static_cast<size_t>(i)] = mono[static_cast<size_t>(start + i)] * hann[static_cast<size_t>(i)];

        fft.performFrequencyOnlyForwardTransform(fftData.data(), true);

        float flSub = 0.0f, flLM = 0.0f, flMid = 0.0f, flSnap = 0.0f, flHi = 0.0f;
        float eSub = 0.0f, eLM = 0.0f, eSnap = 0.0f, eHi = 0.0f, eTot = 0.0f;

        for (int b = bSub0; b <= bHigh1; ++b)
        {
            // Log-compressed magnitude for balanced onset flux; Parseval power (mag^2) for true physical band energy shares
            const float rawMag = fftData[static_cast<size_t>(b)];
            const float pwr = rawMag * rawMag;
            const float mag = std::log1p(rawMag * 2.5f);
            const float diff = std::max(0.0f, mag - prevMag[static_cast<size_t>(b)]);
            prevMag[static_cast<size_t>(b)] = mag;

            eTot += pwr;
            if (b <= bSub1)        { flSub += diff;  eSub += pwr; }
            else if (b <= bLowMid1){ flLM += diff;   eLM += pwr; }
            else if (b <= bMid1)   { flMid += diff; }
            else if (b <= bSnap1)  { flSnap += diff; eSnap += pwr; }
            else                   { flHi += diff;   eHi += pwr; }
        }

        const auto idx = static_cast<size_t>(f);
        outFeatures.fluxSub[idx]    = flSub  / static_cast<float>(std::max(1, bSub1 - bSub0 + 1));
        outFeatures.fluxLowMid[idx] = flLM   / static_cast<float>(std::max(1, bLowMid1 - bSub1));
        outFeatures.fluxMid[idx]    = flMid  / static_cast<float>(std::max(1, bMid1 - bLowMid1));
        outFeatures.fluxSnap[idx]   = flSnap / static_cast<float>(std::max(1, bSnap1 - bMid1));
        outFeatures.fluxHigh[idx]   = flHi   / static_cast<float>(std::max(1, bHigh1 - bSnap1));

        outFeatures.energySub[idx]    = eSub;
        outFeatures.energyLowMid[idx] = eLM;
        outFeatures.energySnap[idx]   = eSnap;
        outFeatures.energyHigh[idx]   = eHi;
        outFeatures.energyTotal[idx]  = eTot;

        if (progressCallback && (f & 63) == 0)
            progressCallback(static_cast<float>(f + 1) / static_cast<float>(numFrames));
    }

    if (progressCallback)
        progressCallback(1.0f);

    return true;
}

std::vector<NoteEvent> DrumEngine::decodeDrums(
    const DrumFeatures& f,
    const DrumSettings& settings)
{
    std::vector<NoteEvent> hits;
    if (!f.isValid())
        return hits;

    const int n = f.numFrames;
    const int minSpacing = std::max(2, static_cast<int>(std::round((settings.minSpacingMs * 0.001) / f.hopSec)));
    const float sens = std::clamp(settings.sensitivity, 0.05f, 0.98f);
    uint64_t nextId = 50000;

    auto maxOf = [](const std::vector<float>& v) {
        float m = 1e-6f;
        for (float x : v) m = std::max(m, x);
        return m;
    };

    const float maxSub = maxOf(f.fluxSub);
    const float maxSnap = maxOf(f.fluxSnap);
    const float maxHigh = maxOf(f.fluxHigh);
    const float maxLM = maxOf(f.fluxLowMid);

    auto addHit = [&](int frame, int midiNote, float normStrength, double durSec) {
        NoteEvent ev;
        ev.id = nextId++;
        ev.midiNote = midiNote;
        ev.startSec = std::max(0.0, static_cast<double>(frame) * f.hopSec);
        ev.durationSec = durSec;
        ev.amplitude = std::clamp(normStrength, 0.15f, 1.0f);
        ev.velocity = std::clamp(0.28f + 0.72f * ev.amplitude, 0.2f, 1.0f);
        hits.push_back(ev);
    };

    auto bandShare = [&](const std::vector<float>& bandE, int t) {
        float bSum = 0.0f, tSum = 0.0f;
        const int t1 = std::min(n - 1, t + 2);
        for (int k = t; k <= t1; ++k)
        {
            bSum += bandE[static_cast<size_t>(k)];
            tSum += f.energyTotal[static_cast<size_t>(k)];
        }
        return (tSum > 1e-6f) ? (bSum / tSum) : 0.0f;
    };

    // 1. KICK (Sub 30-135 Hz strong flux + genuine low-end energy dominance)
    std::vector<int> kickFrames;
    if (settings.detectKick)
    {
        const float kickSens = std::clamp(sens * settings.kickGain, 0.05f, 0.98f);
        const auto peaks = pickFluxPeaks(f.fluxSub, kickSens, minSpacing, 0.18f);
        for (int t : peaks)
        {
            const float subShare = bandShare(f.energySub, t);
            if (subShare >= 0.22f)
            {
                addHit(t, DrumNotes::Kick, f.fluxSub[static_cast<size_t>(t)] / maxSub, 0.14);
                kickFrames.push_back(t);
            }
        }
    }

    // 2. SNARE & TOMS (Low-mid body + upper snap distinguishes Snare vs Tom and rejects pure kicks/hats)
    std::vector<int> snareFrames;
    if (settings.detectSnare || settings.detectToms)
    {
        std::vector<float> snareCurve(static_cast<size_t>(n), 0.0f);
        for (int i = 0; i < n; ++i)
        {
            const auto idx = static_cast<size_t>(i);
            snareCurve[idx] = 0.55f * (f.fluxSnap[idx] / maxSnap) + 0.45f * (f.fluxLowMid[idx] / maxLM);
        }

        const float snSens = std::clamp(sens * settings.snareGain, 0.05f, 0.98f);
        const auto peaks = pickFluxPeaks(snareCurve, snSens, minSpacing, 0.20f);
        for (int t : peaks)
        {
            const float subShare  = bandShare(f.energySub, t);
            const float lmShare   = bandShare(f.energyLowMid, t);
            const float snapShare = bandShare(f.energySnap, t);
            const float hiShare   = bandShare(f.energyHigh, t);

            bool nearKick = false;
            for (int kf : kickFrames)
                if (std::abs(kf - t) <= 2) { nearKick = true; break; }

            // Reject kick click bleed or pure high-frequency hi-hat transients
            const float wireShare = snapShare + hiShare;
            if (nearKick && wireShare < 0.20f)
                continue;
            if (hiShare > 0.62f && lmShare < 0.06f)
                continue;

            // Snare has body + broadband wire energy (2.2-16 kHz); Tom is tonal low-mid without wires
            if (wireShare >= 0.10f && (lmShare >= 0.05f || snapShare >= hiShare * 0.55f))
            {
                if (settings.detectSnare)
                {
                    addHit(t, DrumNotes::Snare, snareCurve[static_cast<size_t>(t)], 0.14);
                    snareFrames.push_back(t);
                }
            }
            else if (settings.detectToms && lmShare >= 0.18f && lmShare > subShare * 0.85f && wireShare < 0.10f)
            {
                const auto idx = static_cast<size_t>(t);
                const int tomNote = (f.fluxMid[idx] > f.fluxLowMid[idx]) ? DrumNotes::HighTom : DrumNotes::LowTom;
                addHit(t, tomNote, f.fluxLowMid[idx] / maxLM, 0.18);
            }
        }
    }

    // 3. HI-HATS (Closed vs Open) & CYMBALS (Crash / Ride)
    if (settings.detectHats || settings.detectCymbals)
    {
        const float hatSens = std::clamp(sens * settings.hatGain, 0.05f, 0.98f);
        const auto peaks = pickFluxPeaks(f.fluxHigh, hatSens, std::max(2, minSpacing - 1), 0.16f);

        const int sustainLookahead = std::max(3, static_cast<int>(std::round(0.12 / f.hopSec)));

        for (int t : peaks)
        {
            const auto idx = static_cast<size_t>(t);
            const float hiShare   = bandShare(f.energyHigh, t);
            const float snapShare = bandShare(f.energySnap, t);
            const float subShare  = bandShare(f.energySub, t);

            // Reject low-frequency kick clicks or snare wire bleed that aren't predominantly high-band
            bool nearKick = false;
            for (int kf : kickFrames)
                if (std::abs(kf - t) <= 2) { nearKick = true; break; }
            bool nearSnare = false;
            for (int sf : snareFrames)
                if (std::abs(sf - t) <= 2) { nearSnare = true; break; }

            if (nearKick && hiShare < 0.35f)
                continue;
            if (nearSnare && hiShare < 0.48f)
                continue;
            if (hiShare < 0.25f)
                continue;

            const float hiE = f.energyHigh[idx];
            const int tailF = std::min(n - 1, t + sustainLookahead);
            const float sustainRatio = (hiE > 1e-6f) ? (f.energyHigh[static_cast<size_t>(tailF)] / hiE) : 0.0f;
            const float normStr = f.fluxHigh[idx] / maxHigh;

            if (settings.detectCymbals && sustainRatio > 0.45f && snapShare > 0.25f && normStr > 0.55f)
            {
                const int cymNote = (subShare > 0.12f || normStr > 0.78f) ? DrumNotes::Crash : DrumNotes::Ride;
                addHit(t, cymNote, normStr, 0.45);
            }
            else if (settings.detectHats)
            {
                const bool isOpen = sustainRatio > 0.34f;
                addHit(t, isOpen ? DrumNotes::OpenHat : DrumNotes::ClosedHat, normStr, isOpen ? 0.28 : 0.09);
            }
        }
    }

    std::sort(hits.begin(), hits.end(), [](const NoteEvent& a, const NoteEvent& b) {
        if (std::abs(a.startSec - b.startSec) > 1e-6)
            return a.startSec < b.startSec;
        return a.midiNote < b.midiNote;
    });

    return hits;
}

} // namespace midmaker
