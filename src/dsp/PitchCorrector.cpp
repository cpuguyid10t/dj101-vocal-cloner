#include "PitchCorrector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace vocalcloner
{

namespace
{
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kPi = 3.14159265358979323846f;

float readLinearInterpolated (const std::vector<float>& buf, float index)
{
    const int size = static_cast<int> (buf.size());
    if (size == 0)
        return 0.0f;

    while (index < 0.0f)
        index += static_cast<float> (size);
    while (index >= static_cast<float> (size))
        index -= static_cast<float> (size);

    const int i0 = static_cast<int> (index);
    const int i1 = (i0 + 1) % size;
    const float frac = index - static_cast<float> (i0);
    return buf[static_cast<size_t> (i0)] * (1.0f - frac) + buf[static_cast<size_t> (i1)] * frac;
}

float medianOfFive (float a, float b, float c, float d, float e)
{
    std::array<float, 5> vals { a, b, c, d, e };
    std::sort (vals.begin(), vals.end());
    return vals[2];
}
} // namespace

juce::StringArray PitchCorrector::getKeyNames()
{
    return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

juce::StringArray PitchCorrector::getScaleNames()
{
    return {
        "Chromatic",
        "Major",
        "Natural Minor",
        "Harmonic Minor",
        "Major Pentatonic",
        "Minor Pentatonic",
        "Dorian",
        "Mixolydian"
    };
}

juce::String PitchCorrector::midiNoteToName (int midiNote)
{
    if (midiNote < 0 || midiNote > 127)
        return "--";

    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int noteClass = midiNote % 12;
    const int octave = (midiNote / 12) - 1;
    return juce::String (names[noteClass]) + juce::String (octave);
}

std::vector<int> PitchCorrector::getScaleIntervals (ScaleType scale)
{
    switch (scale)
    {
        case ScaleType::Chromatic:       return { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
        case ScaleType::Major:           return { 0, 2, 4, 5, 7, 9, 11 };
        case ScaleType::NaturalMinor:    return { 0, 2, 3, 5, 7, 8, 10 };
        case ScaleType::HarmonicMinor:   return { 0, 2, 3, 5, 7, 8, 11 };
        case ScaleType::MajorPentatonic: return { 0, 2, 4, 7, 9 };
        case ScaleType::MinorPentatonic: return { 0, 3, 5, 7, 10 };
        case ScaleType::Dorian:          return { 0, 2, 3, 5, 7, 9, 10 };
        case ScaleType::Mixolydian:      return { 0, 2, 4, 5, 7, 9, 10 };
    }
    return { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
}

float PitchCorrector::frequencyToMidi (float hz)
{
    if (hz <= 1.0f)
        return 0.0f;
    return 69.0f + 12.0f * std::log2 (hz / 440.0f);
}

float PitchCorrector::midiToFrequency (float midiNote)
{
    return 440.0f * std::pow (2.0f, (midiNote - 69.0f) / 12.0f);
}

PitchEstimate PitchCorrector::detectPitchYin (const float* samples,
                                            int numSamples,
                                            double sampleRate,
                                            float minHz,
                                            float maxHz,
                                            float yinThreshold)
{
    PitchEstimate result;
    if (samples == nullptr || numSamples < 64 || sampleRate <= 0.0)
        return result;

    // Gate very quiet / silent frames (-48 dBFS)
    double energy = 0.0;
    for (int i = 0; i < numSamples; ++i)
        energy += static_cast<double> (samples[i]) * static_cast<double> (samples[i]);
    const float rms = static_cast<float> (std::sqrt (energy / static_cast<double> (numSamples)));
    if (rms < 0.004f)
        return result;

    const int minLag = std::max (2, static_cast<int> (std::floor (sampleRate / std::max (maxHz, 50.0f))));
    const int maxLag = std::min (numSamples / 2 - 1, static_cast<int> (std::ceil (sampleRate / std::max (minHz, 30.0f))));
    if (maxLag <= minLag + 2)
        return result;

    const int halfWindow = numSamples - maxLag;
    if (halfWindow < minLag)
        return result;

    std::vector<float> diff (static_cast<size_t> (maxLag + 1), 0.0f);
    std::vector<float> cmndf (static_cast<size_t> (maxLag + 1), 1.0f);

    double runningSum = 0.0;
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        double sum = 0.0;
        for (int j = 0; j < halfWindow; ++j)
        {
            const double d = static_cast<double> (samples[j]) - static_cast<double> (samples[j + tau]);
            sum += d * d;
        }
        diff[static_cast<size_t> (tau)] = static_cast<float> (sum);
        runningSum += sum;
        if (runningSum > 1e-12)
            cmndf[static_cast<size_t> (tau)] = static_cast<float> (sum * static_cast<double> (tau) / runningSum);
        else
            cmndf[static_cast<size_t> (tau)] = 1.0f;
    }

    // Find first local minimum below threshold
    int bestTau = -1;
    for (int tau = minLag; tau < maxLag; ++tau)
    {
        if (cmndf[static_cast<size_t> (tau)] < yinThreshold)
        {
            while (tau + 1 < maxLag && cmndf[static_cast<size_t> (tau + 1)] < cmndf[static_cast<size_t> (tau)])
                ++tau;
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        // Fallback: global minimum if reasonably periodic
        float globalMin = 1.0f;
        for (int tau = minLag; tau <= maxLag; ++tau)
        {
            if (cmndf[static_cast<size_t> (tau)] < globalMin)
            {
                globalMin = cmndf[static_cast<size_t> (tau)];
                bestTau = tau;
            }
        }
        if (bestTau < 0 || globalMin > yinThreshold * 1.4f)
            return result;
    }

    // Parabolic interpolation around bestTau
    float refinedTau = static_cast<float> (bestTau);
    if (bestTau > 1 && bestTau < maxLag)
    {
        const float s0 = cmndf[static_cast<size_t> (bestTau - 1)];
        const float s1 = cmndf[static_cast<size_t> (bestTau)];
        const float s2 = cmndf[static_cast<size_t> (bestTau + 1)];
        const float denom = 2.0f * (s0 - 2.0f * s1 + s2);
        if (std::abs (denom) > 1e-9f)
        {
            const float delta = (s0 - s2) / denom;
            refinedTau += juce::jlimit (-0.5f, 0.5f, delta);
        }
    }

    if (refinedTau <= 0.0f)
        return result;

    const float freq = static_cast<float> (sampleRate) / refinedTau;
    if (freq < minHz || freq > maxHz)
        return result;

    result.frequencyHz = freq;
    result.confidence = juce::jlimit (0.0f, 1.0f, 1.0f - cmndf[static_cast<size_t> (bestTau)]);
    result.voiced = true;
    return result;
}

float PitchCorrector::quantizeFrequencyToScale (float inputHz,
                                                const PitchCorrectionSettings& settings,
                                                float* outCentsCorrection,
                                                int* outNearestMidi)
{
    if (inputHz <= 1.0f)
    {
        if (outCentsCorrection != nullptr) *outCentsCorrection = 0.0f;
        if (outNearestMidi != nullptr) *outNearestMidi = -1;
        return inputHz;
    }

    const float midi = frequencyToMidi (inputHz);
    const auto intervals = getScaleIntervals (settings.scale);
    const int root = ((settings.keyRoot % 12) + 12) % 12;

    const int baseOctave = static_cast<int> (std::floor (midi / 12.0f));
    float bestNote = std::round (midi);
    float bestDist = 1e9f;

    for (int oct = baseOctave - 1; oct <= baseOctave + 1; ++oct)
    {
        for (int interval : intervals)
        {
            const float candidate = static_cast<float> (oct * 12 + root + interval);
            const float dist = std::abs (candidate - midi);
            if (dist < bestDist)
            {
                bestDist = dist;
                bestNote = candidate;
            }
        }
    }

    const float rawCentsDelta = (bestNote - midi) * 100.0f;
    const float strength = juce::jlimit (0.0f, 1.0f, settings.strength);

    // Deadzone preserves micro-vibrato when strength < 1.0
    const float effectiveDeadzone = settings.deadzoneCents * (1.0f - 0.85f * strength);
    float appliedCents = rawCentsDelta * strength;
    if (std::abs (rawCentsDelta) < effectiveDeadzone)
        appliedCents = 0.0f;

    if (outCentsCorrection != nullptr)
        *outCentsCorrection = appliedCents;
    if (outNearestMidi != nullptr)
        *outNearestMidi = static_cast<int> (std::round (bestNote));

    const float targetMidi = midi + appliedCents / 100.0f;
    return midiToFrequency (targetMidi);
}

void PitchCorrector::processOffline (juce::AudioBuffer<float>& buffer,
                                     double sampleRate,
                                     const PitchCorrectionSettings& settings,
                                     PitchAnalysisReport* outReport)
{
    if (outReport != nullptr)
        *outReport = PitchAnalysisReport {};

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (! settings.enabled || settings.strength <= 0.001f || numChannels <= 0 || numSamples < 256 || sampleRate <= 0.0)
        return;

    // 1. Build mono analysis mixdown
    std::vector<float> mono (static_cast<size_t> (numSamples), 0.0f);
    const float invCh = 1.0f / static_cast<float> (numChannels);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* src = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            mono[static_cast<size_t> (i)] += src[i] * invCh;
    }

    // 2. Analyze pitch contour at 5 ms hops
    const int hopSamples = std::max (64, static_cast<int> (std::round (sampleRate * 0.005)));
    const int maxLag = static_cast<int> (std::ceil (sampleRate / std::max (settings.minHz, 40.0f)));
    const int frameSize = std::max (512, 2 * maxLag + 16);
    const int numFrames = std::max (1, (numSamples + hopSamples - 1) / hopSamples);

    std::vector<PitchEstimate> estimates (static_cast<size_t> (numFrames));
    std::vector<float> frameBuf (static_cast<size_t> (frameSize), 0.0f);

    for (int f = 0; f < numFrames; ++f)
    {
        const int center = f * hopSamples;
        const int start = center - frameSize / 2;
        for (int i = 0; i < frameSize; ++i)
        {
            const int idx = start + i;
            frameBuf[static_cast<size_t> (i)] = (idx >= 0 && idx < numSamples) ? mono[static_cast<size_t> (idx)] : 0.0f;
        }
        estimates[static_cast<size_t> (f)] = detectPitchYin (frameBuf.data(),
                                                             frameSize,
                                                             sampleRate,
                                                             settings.minHz,
                                                             settings.maxHz,
                                                             0.18f);
    }

    // 3. Median filter pitch contour across voiced frames to reject octave glitches
    std::vector<float> cleanHz (static_cast<size_t> (numFrames), 0.0f);
    std::vector<bool> voiced (static_cast<size_t> (numFrames), false);

    for (int f = 0; f < numFrames; ++f)
    {
        if (! estimates[static_cast<size_t> (f)].voiced)
            continue;

        // Require at least 1 voiced neighbor to drop isolated clicks
        const bool prevV = (f > 0 && estimates[static_cast<size_t> (f - 1)].voiced);
        const bool nextV = (f + 1 < numFrames && estimates[static_cast<size_t> (f + 1)].voiced);
        if (! prevV && ! nextV)
            continue;

        auto getHz = [&] (int idx) -> float
        {
            idx = juce::jlimit (0, numFrames - 1, idx);
            return estimates[static_cast<size_t> (idx)].voiced ? estimates[static_cast<size_t> (idx)].frequencyHz
                                                               : estimates[static_cast<size_t> (f)].frequencyHz;
        };

        cleanHz[static_cast<size_t> (f)] = medianOfFive (getHz (f - 2), getHz (f - 1), getHz (f), getHz (f + 1), getHz (f + 2));
        voiced[static_cast<size_t> (f)] = true;
    }

    // 4. Compute smoothed target pitch shift ratio per frame
    std::vector<float> frameRatios (static_cast<size_t> (numFrames), 1.0f);
    const float hopMs = static_cast<float> (hopSamples) * 1000.0f / static_cast<float> (sampleRate);
    const float retuneMs = juce::jlimit (1.0f, 250.0f, settings.retuneSpeedMs);
    const float alpha = 1.0f - std::exp (-hopMs / retuneMs);

    float smoothedRatio = 1.0f;
    bool wasVoiced = false;
    double sumAbsCents = 0.0;
    float maxAbsCents = 0.0f;
    int voicedCount = 0;

    for (int f = 0; f < numFrames; ++f)
    {
        if (! voiced[static_cast<size_t> (f)] || cleanHz[static_cast<size_t> (f)] <= 1.0f)
        {
            frameRatios[static_cast<size_t> (f)] = 1.0f;
            wasVoiced = false;
            continue;
        }

        float cents = 0.0f;
        const float targetHz = quantizeFrequencyToScale (cleanHz[static_cast<size_t> (f)], settings, &cents);
        const float rawRatio = juce::jlimit (0.5f, 2.0f, targetHz / cleanHz[static_cast<size_t> (f)]);

        if (! wasVoiced)
            smoothedRatio = rawRatio;
        else
            smoothedRatio += alpha * (rawRatio - smoothedRatio);

        frameRatios[static_cast<size_t> (f)] = smoothedRatio;
        wasVoiced = true;

        const float absCents = std::abs (cents);
        sumAbsCents += static_cast<double> (absCents);
        maxAbsCents = std::max (maxAbsCents, absCents);
        ++voicedCount;
    }

    if (outReport != nullptr)
    {
        outReport->totalFrames = numFrames;
        outReport->voicedFrames = voicedCount;
        outReport->averageCorrectionCents = (voicedCount > 0) ? static_cast<float> (sumAbsCents / voicedCount) : 0.0f;
        outReport->maxCorrectionCents = maxAbsCents;
    }

    if (voicedCount == 0)
        return;

    auto frameIndexForSample = [&] (int sampleIdx) -> int
    {
        return juce::jlimit (0, numFrames - 1, sampleIdx / hopSamples);
    };

    // 5. Place analysis pitch marks (epochs) phase-aligned to local waveform peaks
    struct PitchMark
    {
        int position = 0;
        float period = 256.0f;
        bool isVoiced = false;
    };

    std::vector<PitchMark> marks;
    marks.reserve (static_cast<size_t> (numSamples / 100 + 32));

    const int unvoicedHop = std::max (64, static_cast<int> (std::round (sampleRate * 0.005)));
    int cursor = 0;

    while (cursor < numSamples)
    {
        const int fIdx = frameIndexForSample (cursor);
        if (voiced[static_cast<size_t> (fIdx)] && cleanHz[static_cast<size_t> (fIdx)] > 1.0f)
        {
            const float period = static_cast<float> (sampleRate) / cleanHz[static_cast<size_t> (fIdx)];
            const int searchRadius = std::max (2, static_cast<int> (std::round (period * 0.25f)));
            const int lo = std::max (0, cursor - searchRadius);
            const int hi = std::min (numSamples - 1, cursor + searchRadius);

            int peakPos = cursor;
            float peakVal = -1e9f;
            for (int i = lo; i <= hi; ++i)
            {
                if (mono[static_cast<size_t> (i)] > peakVal)
                {
                    peakVal = mono[static_cast<size_t> (i)];
                    peakPos = i;
                }
            }

            if (! marks.empty() && peakPos <= marks.back().position)
                peakPos = std::min (numSamples - 1, marks.back().position + std::max (1, static_cast<int> (std::round (period * 0.6f))));

            marks.push_back ({ peakPos, period, true });
            cursor = peakPos + std::max (16, static_cast<int> (std::round (period)));
        }
        else
        {
            marks.push_back ({ cursor, static_cast<float> (unvoicedHop), false });
            cursor += unvoicedHop;
        }
    }

    if (marks.size() < 2)
        return;

    // 6. Pitch-Synchronous Overlap-Add (TD-PSOLA) synthesis
    juce::AudioBuffer<float> output (numChannels, numSamples);
    output.clear();
    std::vector<float> weightSum (static_cast<size_t> (numSamples), 0.0f);

    size_t markIdx = 0;
    double synPos = 0.0;

    while (synPos < static_cast<double> (numSamples))
    {
        const int synCenter = static_cast<int> (std::round (synPos));

        // Advance markIdx to the analysis mark closest to synPos
        while (markIdx + 1 < marks.size()
               && std::abs (marks[markIdx + 1].position - synCenter) <= std::abs (marks[markIdx].position - synCenter))
        {
            ++markIdx;
        }

        const auto& mark = marks[markIdx];
        const int fIdx = frameIndexForSample (synCenter);

        if (! mark.isVoiced)
        {
            // Pass unvoiced segment through untouched with smooth Hann OLA
            const int halfW = std::max (32, static_cast<int> (std::round (mark.period)));
            const float invTwoHalfW = 1.0f / static_cast<float> (2 * halfW);

            for (int offset = -halfW; offset <= halfW; ++offset)
            {
                const int idx = synCenter + offset;
                if (idx < 0 || idx >= numSamples)
                    continue;

                const float w = 0.5f * (1.0f - std::cos (kTwoPi * static_cast<float> (offset + halfW) * invTwoHalfW));
                weightSum[static_cast<size_t> (idx)] += w;
                for (int ch = 0; ch < numChannels; ++ch)
                    output.addSample (ch, idx, buffer.getSample (ch, idx) * w);
            }

            synPos += static_cast<double> (mark.period);
        }
        else
        {
            const float ratio = frameRatios[static_cast<size_t> (fIdx)];
            const float synPeriod = juce::jlimit (16.0f, static_cast<float> (sampleRate) / 40.0f, mark.period / ratio);

            // Use analysis period for Hann grain width (slightly widened when pitching down to avoid gaps)
            const int halfW = std::max (16, static_cast<int> (std::round (std::min (mark.period * 1.45f, std::max (mark.period, synPeriod)))));
            const float invTwoHalfW = 1.0f / static_cast<float> (2 * halfW);

            for (int offset = -halfW; offset <= halfW; ++offset)
            {
                const int dstIdx = synCenter + offset;
                const int srcIdx = mark.position + offset;
                if (dstIdx < 0 || dstIdx >= numSamples || srcIdx < 0 || srcIdx >= numSamples)
                    continue;

                const float w = 0.5f * (1.0f - std::cos (kTwoPi * static_cast<float> (offset + halfW) * invTwoHalfW));
                weightSum[static_cast<size_t> (dstIdx)] += w;
                for (int ch = 0; ch < numChannels; ++ch)
                    output.addSample (ch, dstIdx, buffer.getSample (ch, srcIdx) * w);
            }

            synPos += static_cast<double> (synPeriod);
        }
    }

    // 7. Normalize OLA output and copy back into buffer
    for (int i = 0; i < numSamples; ++i)
    {
        const float w = weightSum[static_cast<size_t> (i)];
        if (w > 1e-4f)
        {
            const float invW = 1.0f / w;
            for (int ch = 0; ch < numChannels; ++ch)
                buffer.setSample (ch, i, output.getSample (ch, i) * invW);
        }
    }
}

// =============================================================================
// RealtimePitchProcessor
// =============================================================================

void RealtimePitchProcessor::prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
{
    currentSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
    configuredChannels = std::max (1, numChannels);

    // ~40ms analysis window for low singing notes down to ~75Hz
    analysisWindowSize = std::max (1024, static_cast<int> (std::ceil (currentSampleRate * 0.042)));
    analysisHopSize = std::max (256, static_cast<int> (std::round (currentSampleRate * 0.012)));

    analysisRing.assign (static_cast<size_t> (analysisWindowSize), 0.0f);
    analysisScratch.assign (static_cast<size_t> (analysisWindowSize), 0.0f);
    analysisWritePos = 0;
    samplesSinceAnalysis = 0;

    grainSizeSamples = static_cast<float> (std::round (currentSampleRate * 0.036)); // 36ms grain
    delayBufferSize = std::max (4096, static_cast<int> (grainSizeSamples * 4.0f));
    delayLines.assign (static_cast<size_t> (configuredChannels),
                       std::vector<float> (static_cast<size_t> (delayBufferSize), 0.0f));

    reset();
}

void RealtimePitchProcessor::reset()
{
    std::fill (analysisRing.begin(), analysisRing.end(), 0.0f);
    std::fill (analysisScratch.begin(), analysisScratch.end(), 0.0f);
    for (auto& dl : delayLines)
        std::fill (dl.begin(), dl.end(), 0.0f);

    analysisWritePos = 0;
    samplesSinceAnalysis = 0;
    delayWritePos = 0;
    grainPhasor = 0.0f;
    targetRatio = 1.0f;
    smoothedRatio = 1.0f;
    wetMixSmoothed = 0.0f;
    lastVoiced = false;
}

void RealtimePitchProcessor::runPitchDetection (const PitchCorrectionSettings& settings,
                                                LivePitchTelemetry& telemetry)
{
    // Unwrap circular ring buffer chronologically into analysisScratch
    const int n = analysisWindowSize;
    for (int i = 0; i < n; ++i)
    {
        const int idx = (analysisWritePos + i) % n;
        analysisScratch[static_cast<size_t> (i)] = analysisRing[static_cast<size_t> (idx)];
    }

    const auto est = PitchCorrector::detectPitchYin (analysisScratch.data(),
                                                     n,
                                                     currentSampleRate,
                                                     settings.minHz,
                                                     settings.maxHz,
                                                     0.18f);

    if (est.voiced)
    {
        float cents = 0.0f;
        int nearestMidi = -1;
        const float targetHz = PitchCorrector::quantizeFrequencyToScale (est.frequencyHz,
                                                                         settings,
                                                                         &cents,
                                                                         &nearestMidi);
        targetRatio = juce::jlimit (0.5f, 2.0f, targetHz / est.frequencyHz);
        lastVoiced = true;

        telemetry.detectedHz.store (est.frequencyHz, std::memory_order_relaxed);
        telemetry.targetHz.store (targetHz, std::memory_order_relaxed);
        telemetry.centsError.store (-cents, std::memory_order_relaxed);
        telemetry.nearestMidiNote.store (nearestMidi, std::memory_order_relaxed);
        telemetry.voiced.store (true, std::memory_order_relaxed);
    }
    else
    {
        targetRatio = 1.0f;
        lastVoiced = false;
        telemetry.voiced.store (false, std::memory_order_relaxed);
    }
}

void RealtimePitchProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           const PitchCorrectionSettings& settings,
                                           LivePitchTelemetry& telemetry)
{
    const int numSamples = buffer.getNumSamples();
    const int numChannels = std::min (buffer.getNumChannels(), configuredChannels);
    if (numSamples <= 0 || numChannels <= 0 || analysisRing.empty())
        return;

    const float invCh = 1.0f / static_cast<float> (numChannels);
    const float retuneSec = juce::jlimit (0.005f, 0.25f, settings.retuneSpeedMs * 0.001f);
    const float ratioCoeff = 1.0f - std::exp (-1.0f / (retuneSec * static_cast<float> (currentSampleRate)));
    const float mixCoeff = 1.0f - std::exp (-1.0f / (0.015f * static_cast<float> (currentSampleRate)));
    const bool applyLiveShift = settings.enabled && settings.liveMonitorCorrection && settings.strength > 0.001f;

    for (int i = 0; i < numSamples; ++i)
    {
        // 1. Feed mono analysis ring
        float monoSample = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            monoSample += buffer.getSample (ch, i);
        monoSample *= invCh;

        analysisRing[static_cast<size_t> (analysisWritePos)] = monoSample;
        analysisWritePos = (analysisWritePos + 1) % analysisWindowSize;
        if (++samplesSinceAnalysis >= analysisHopSize)
        {
            samplesSinceAnalysis = 0;
            runPitchDetection (settings, telemetry);
        }

        // 2. Always keep delay line fresh for click-free engagement
        for (int ch = 0; ch < numChannels; ++ch)
            delayLines[static_cast<size_t> (ch)][static_cast<size_t> (delayWritePos)] = buffer.getSample (ch, i);

        // Smooth ratio and wet engage mix
        const float desiredRatio = (applyLiveShift && lastVoiced) ? targetRatio : 1.0f;
        smoothedRatio += ratioCoeff * (desiredRatio - smoothedRatio);

        const float desiredWet = (applyLiveShift && lastVoiced && std::abs (smoothedRatio - 1.0f) > 0.001f) ? 1.0f : 0.0f;
        wetMixSmoothed += mixCoeff * (desiredWet - wetMixSmoothed);

        // Advance dual-tap phasor (rate = (1 - ratio) / grainSize)
        const float phaseDelta = (1.0f - smoothedRatio) / grainSizeSamples;
        grainPhasor += phaseDelta;
        grainPhasor -= std::floor (grainPhasor);

        if (wetMixSmoothed > 1e-4f)
        {
            const float p0 = grainPhasor;
            float p1 = p0 + 0.5f;
            if (p1 >= 1.0f)
                p1 -= 1.0f;

            // Hann windows (sum to 1.0 when 180 deg out of phase!)
            const float w0 = 0.5f * (1.0f - std::cos (kTwoPi * p0));
            const float w1 = 0.5f * (1.0f - std::cos (kTwoPi * p1));

            const float d0 = 4.0f + p0 * grainSizeSamples;
            const float d1 = 4.0f + p1 * grainSizeSamples;

            const float readIdx0 = static_cast<float> (delayWritePos) - d0;
            const float readIdx1 = static_cast<float> (delayWritePos) - d1;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float dry = buffer.getSample (ch, i);
                const float s0 = readLinearInterpolated (delayLines[static_cast<size_t> (ch)], readIdx0);
                const float s1 = readLinearInterpolated (delayLines[static_cast<size_t> (ch)], readIdx1);
                const float shifted = s0 * w0 + s1 * w1;
                buffer.setSample (ch, i, dry * (1.0f - wetMixSmoothed) + shifted * wetMixSmoothed);
            }
        }

        delayWritePos = (delayWritePos + 1) % delayBufferSize;
    }
}

} // namespace vocalcloner
