#include "TrackDeck.h"

#include <algorithm>
#include <cmath>

namespace vocalcloner
{

namespace
{
constexpr float kPi = 3.14159265358979323846f;

float edgeFade (int sampleOffset, int totalLength, int fadeInSamples, int fadeOutSamples)
{
    float gain = 1.0f;
    if (fadeInSamples > 1 && sampleOffset < fadeInSamples)
    {
        const float t = static_cast<float> (sampleOffset) / static_cast<float> (fadeInSamples);
        gain *= 0.5f * (1.0f - std::cos (kPi * juce::jlimit (0.0f, 1.0f, t)));
    }
    const int fromEnd = totalLength - 1 - sampleOffset;
    if (fadeOutSamples > 1 && fromEnd < fadeOutSamples)
    {
        const float t = static_cast<float> (fromEnd) / static_cast<float> (fadeOutSamples);
        gain *= 0.5f * (1.0f - std::cos (kPi * juce::jlimit (0.0f, 1.0f, t)));
    }
    return gain;
}
} // namespace

TrackDeck::TrackDeck() = default;

void TrackDeck::prepare (double sampleRate)
{
    currentSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
}

void TrackDeck::reset()
{
    playing.store (false, std::memory_order_release);
}

void TrackDeck::publishTrack (std::shared_ptr<const juce::AudioBuffer<float>> buf)
{
    const int cur = activeSlot.load (std::memory_order_relaxed);
    int next = (cur + 1) % static_cast<int> (slots.size());
    for (int i = 0; i < static_cast<int> (slots.size()); ++i)
    {
        const int cand = (cur + 1 + i) % static_cast<int> (slots.size());
        if (cand != cur && slots[static_cast<size_t> (cand)].readers.load (std::memory_order_acquire) == 0)
        {
            next = cand;
            break;
        }
    }
    slots[static_cast<size_t> (next)].buffer = std::move (buf);
    activeSlot.store (next, std::memory_order_release);
}

void TrackDeck::loadTrack (const juce::String& name,
                           const juce::AudioBuffer<float>& audio,
                           double sampleRate)
{
    stop();
    if (audio.getNumChannels() <= 0 || audio.getNumSamples() <= 0)
        return;

    auto copy = std::make_shared<juce::AudioBuffer<float>> (audio.getNumChannels(), audio.getNumSamples());
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        copy->copyFrom (ch, 0, audio, ch, 0, audio.getNumSamples());

    trackName = name;
    currentSampleRate = (sampleRate > 0.0) ? sampleRate : currentSampleRate;
    activeBuffer = copy;
    trackLengthSamples.store (audio.getNumSamples(), std::memory_order_release);
    playheadSample.store (0, std::memory_order_release);
    publishTrack (std::move (copy));
}

void TrackDeck::clearTrack()
{
    stop();
    trackName.clear();
    activeBuffer.reset();
    trackLengthSamples.store (0, std::memory_order_release);
    playheadSample.store (0, std::memory_order_release);
    publishTrack (nullptr);
}

void TrackDeck::play()
{
    if (trackLengthSamples.load (std::memory_order_acquire) <= 0)
        return;
    if (playheadSample.load (std::memory_order_acquire) >= trackLengthSamples.load (std::memory_order_acquire))
        playheadSample.store (0, std::memory_order_release);
    playing.store (true, std::memory_order_release);
}

void TrackDeck::pause()
{
    playing.store (false, std::memory_order_release);
}

void TrackDeck::stop()
{
    playing.store (false, std::memory_order_release);
    playheadSample.store (0, std::memory_order_release);
}

void TrackDeck::setPlayheadSample (int64_t samplePos)
{
    const int64_t len = trackLengthSamples.load (std::memory_order_acquire);
    playheadSample.store (juce::jlimit<int64_t> (0, std::max<int64_t> (0, len), samplePos), std::memory_order_release);
}

int64_t TrackDeck::renderBlock (juce::AudioBuffer<float>& destBuffer, bool mixIntoExisting)
{
    const int numSamples = destBuffer.getNumSamples();
    const int numChannels = destBuffer.getNumChannels();
    const int64_t startPos = playheadSample.load (std::memory_order_acquire);

    if (! playing.load (std::memory_order_acquire) || numSamples <= 0 || numChannels <= 0)
        return startPos;

    const int slotIdx = activeSlot.load (std::memory_order_acquire);
    auto& slot = slots[static_cast<size_t> (slotIdx)];
    slot.readers.fetch_add (1, std::memory_order_acq_rel);
    const auto* track = slot.buffer.get();

    if (track == nullptr || track->getNumSamples() <= 0)
    {
        slot.readers.fetch_sub (1, std::memory_order_acq_rel);
        playing.store (false, std::memory_order_release);
        return startPos;
    }

    const int64_t trackLen = track->getNumSamples();
    const int trackCh = track->getNumChannels();
    const float gain = trackGain.load (std::memory_order_relaxed);

    if (! mixIntoExisting)
        destBuffer.clear();

    const int64_t available = std::max<int64_t> (0, trackLen - startPos);
    const int toCopy = static_cast<int> (std::min<int64_t> (numSamples, available));

    if (toCopy > 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const int srcCh = std::min (ch, trackCh - 1);
            if (mixIntoExisting)
                destBuffer.addFrom (ch, 0, *track, srcCh, static_cast<int> (startPos), toCopy, gain);
            else
                destBuffer.copyFrom (ch, 0, *track, srcCh, static_cast<int> (startPos), toCopy);
        }
        if (! mixIntoExisting && std::abs (gain - 1.0f) > 1e-4f)
            destBuffer.applyGain (0, toCopy, gain);
    }

    const int64_t nextPos = startPos + numSamples;
    if (nextPos >= trackLen)
    {
        playheadSample.store (trackLen, std::memory_order_release);
        playing.store (false, std::memory_order_release);
    }
    else
    {
        playheadSample.store (nextPos, std::memory_order_release);
    }

    slot.readers.fetch_sub (1, std::memory_order_acq_rel);
    return startPos;
}

juce::AudioBuffer<float> TrackDeck::renderMixdown (const TrackDeck& deck,
                                                   const ClipEngine& clipEngine,
                                                   float dryWetMix,
                                                   float outputGainLinear)
{
    const auto trackBuf = deck.getTrackBuffer();
    const auto clips = clipEngine.getClipsSnapshot();
    const double sr = deck.getSampleRate();

    int64_t totalSamples = (trackBuf != nullptr) ? trackBuf->getNumSamples() : 0;
    for (const auto& c : clips)
    {
        if (c.enabled && c.convertedAudio != nullptr)
            totalSamples = std::max<int64_t> (totalSamples, c.startSampleInHost + c.convertedAudio->getNumSamples());
    }

    if (totalSamples <= 0)
        return {};

    juce::AudioBuffer<float> mix (2, static_cast<int> (totalSamples));
    mix.clear();

    const float tGain = deck.getTrackGain();
    if (trackBuf != nullptr && trackBuf->getNumSamples() > 0)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const int srcCh = std::min (ch, trackBuf->getNumChannels() - 1);
            mix.addFrom (ch, 0, *trackBuf, srcCh, 0, trackBuf->getNumSamples(), tGain);
        }
    }

    const float wet = juce::jlimit (0.0f, 1.0f, dryWetMix);
    const bool replace = deck.isReplaceMode();

    for (const auto& c : clips)
    {
        if (! c.enabled || c.convertedAudio == nullptr || c.convertedAudio->getNumSamples() <= 0)
            continue;

        const auto& aud = *c.convertedAudio;
        const int clipLen = aud.getNumSamples();
        const int fadeIn = static_cast<int> (std::round (c.fadeInMs * 0.001 * sr));
        const int fadeOut = static_cast<int> (std::round (c.fadeOutMs * 0.001 * sr));
        const int64_t start = std::max<int64_t> (0, c.startSampleInHost);

        for (int i = 0; i < clipLen; ++i)
        {
            const int dstIdx = static_cast<int> (start + i);
            if (dstIdx >= mix.getNumSamples())
                break;

            const float blend = edgeFade (i, clipLen, fadeIn, fadeOut) * wet;
            for (int ch = 0; ch < 2; ++ch)
            {
                const int srcCh = std::min (ch, aud.getNumChannels() - 1);
                const float base = mix.getSample (ch, dstIdx);
                const float vocal = aud.getSample (srcCh, i);
                const float out = replace ? (base * (1.0f - blend) + vocal * blend)
                                          : (base + vocal * blend);
                mix.setSample (ch, dstIdx, out);
            }
        }
    }

    if (std::abs (outputGainLinear - 1.0f) > 1e-4f)
        mix.applyGain (outputGainLinear);

    // Gentle transparent safety ceiling so exported WAVs never harsh-clip
    const float peak = mix.getMagnitude (0, mix.getNumSamples());
    if (peak > 0.99f)
        mix.applyGain (0.98f / peak);

    return mix;
}

} // namespace vocalcloner
