#include "ClipEngine.h"

#include <algorithm>
#include <cmath>

namespace vocalcloner
{

namespace
{
constexpr float kPi = 3.14159265358979323846f;
}

std::shared_ptr<const juce::AudioBuffer<float>> VocalClip::getAudioForSource (AuditionSource source) const
{
    switch (source)
    {
        case AuditionSource::Cloned:
            if (convertedAudio != nullptr) return convertedAudio;
            if (tunedAudio != nullptr) return tunedAudio;
            return rawAudio;
        case AuditionSource::TunedDry:
            if (tunedAudio != nullptr) return tunedAudio;
            return rawAudio;
        case AuditionSource::OriginalDry:
            return rawAudio;
    }
    return rawAudio;
}

int VocalClip::getLengthInSamples() const
{
    if (convertedAudio != nullptr)
        return convertedAudio->getNumSamples();
    if (rawAudio != nullptr)
        return rawAudio->getNumSamples();
    return 0;
}

ClipEngine::ClipEngine()
{
    for (auto& slot : snapshotSlots)
        slot.snapshot = std::make_shared<PlaybackSnapshot>();
}

void ClipEngine::prepare (double sampleRate, int /*maxBlockSize*/, int numChannels)
{
    currentSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
    configuredChannels = std::max (1, numChannels);

    // 4-second lock-free FIFO so UI timer stalls never drop audio samples
    const int fifoSize = std::max (65536, static_cast<int> (std::ceil (currentSampleRate * 4.0)));
    recordFifo.setTotalSize (fifoSize);
    recordRingBuffer.setSize (configuredChannels, fifoSize, false, true, true);

    stagingChannels.assign (static_cast<size_t> (configuredChannels), {});
    publishSnapshot();
}

void ClipEngine::reset()
{
    recordingActive.store (false, std::memory_order_release);
    auditionPlaying.store (false, std::memory_order_release);
    auditionPosition.store (0, std::memory_order_relaxed);
    recordFifo.reset();
}

void ClipEngine::startRecording (int64_t hostSamplePosition, const juce::String& label)
{
    stopAudition();
    recordFifo.reset();

    stagingChannels.assign (static_cast<size_t> (configuredChannels), {});
    for (auto& ch : stagingChannels)
        ch.reserve (static_cast<size_t> (currentSampleRate * 10.0));

    activeRecordStartSample = hostSamplePosition;
    activeRecordLabel = label;
    pendingRecordStartSample.store (hostSamplePosition, std::memory_order_relaxed);
    recordStartCaptured.store (false, std::memory_order_release);
    recordingActive.store (true, std::memory_order_release);
}

void ClipEngine::drainRecordFifo()
{
    if (! recordingActive.load (std::memory_order_acquire) && recordFifo.getNumReady() == 0)
        return;

    if (recordStartCaptured.load (std::memory_order_acquire))
        activeRecordStartSample = pendingRecordStartSample.load (std::memory_order_relaxed);

    const int numReady = recordFifo.getNumReady();
    if (numReady <= 0)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    recordFifo.prepareToRead (numReady, start1, size1, start2, size2);

    const int channels = std::min (static_cast<int> (stagingChannels.size()), recordRingBuffer.getNumChannels());
    for (int ch = 0; ch < channels; ++ch)
    {
        auto& dst = stagingChannels[static_cast<size_t> (ch)];
        const float* src = recordRingBuffer.getReadPointer (ch);
        if (size1 > 0)
            dst.insert (dst.end(), src + start1, src + start1 + size1);
        if (size2 > 0)
            dst.insert (dst.end(), src + start2, src + start2 + size2);
    }

    recordFifo.finishedRead (size1 + size2);
}

int ClipEngine::stopRecordingAndCommitClip()
{
    recordingActive.store (false, std::memory_order_release);
    drainRecordFifo();

    if (stagingChannels.empty() || stagingChannels[0].size() < static_cast<size_t> (currentSampleRate * 0.1))
    {
        for (auto& ch : stagingChannels)
            ch.clear();
        return 0;
    }

    const int numChannels = static_cast<int> (stagingChannels.size());
    const int numSamples = static_cast<int> (stagingChannels[0].size());
    auto buf = std::make_shared<juce::AudioBuffer<float>> (numChannels, numSamples);

    for (int ch = 0; ch < numChannels; ++ch)
    {
        const int copyLen = std::min (numSamples, static_cast<int> (stagingChannels[static_cast<size_t> (ch)].size()));
        std::copy_n (stagingChannels[static_cast<size_t> (ch)].data(), copyLen, buf->getWritePointer (ch));
        stagingChannels[static_cast<size_t> (ch)].clear();
    }

    VocalClip clip;
    clip.id = nextClipId++;
    clip.name = activeRecordLabel.isNotEmpty()
                    ? activeRecordLabel
                    : ("Take " + juce::String (clip.id) + " (" + juce::String (static_cast<double> (activeRecordStartSample) / currentSampleRate, 2) + "s)");
    clip.startSampleInHost = activeRecordStartSample;
    clip.sampleRate = currentSampleRate;
    clip.rawAudio = std::move (buf);
    clip.state = ClipState::Recorded;
    clip.statusMessage = "Ready to convert";

    clips.push_back (std::move (clip));
    publishSnapshot();
    return clips.back().id;
}

int ClipEngine::addImportedClip (const juce::String& name,
                                 const juce::AudioBuffer<float>& audio,
                                 double sampleRate,
                                 int64_t startSampleInHost)
{
    if (audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0)
        return 0;

    auto buf = std::make_shared<juce::AudioBuffer<float>> (audio.getNumChannels(), audio.getNumSamples());
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        buf->copyFrom (ch, 0, audio, ch, 0, audio.getNumSamples());

    VocalClip clip;
    clip.id = nextClipId++;
    clip.name = name.isNotEmpty() ? name : ("Clip " + juce::String (clip.id));
    clip.startSampleInHost = startSampleInHost;
    clip.sampleRate = (sampleRate > 0.0) ? sampleRate : currentSampleRate;
    clip.rawAudio = std::move (buf);
    clip.state = ClipState::Recorded;
    clip.statusMessage = "Imported - ready to convert";

    clips.push_back (std::move (clip));
    publishSnapshot();
    return clips.back().id;
}

std::vector<VocalClip> ClipEngine::getClipsSnapshot() const
{
    return clips;
}

const VocalClip* ClipEngine::findClip (int clipId) const
{
    for (const auto& c : clips)
        if (c.id == clipId)
            return &c;
    return nullptr;
}

VocalClip* ClipEngine::findClipMutable (int clipId)
{
    for (auto& c : clips)
        if (c.id == clipId)
            return &c;
    return nullptr;
}

void ClipEngine::setClipEnabled (int clipId, bool enabled)
{
    if (auto* c = findClipMutable (clipId))
    {
        c->enabled = enabled;
        publishSnapshot();
    }
}

void ClipEngine::setClipFadeMs (int clipId, float fadeInMs, float fadeOutMs)
{
    if (auto* c = findClipMutable (clipId))
    {
        c->fadeInMs = juce::jlimit (0.0f, 500.0f, fadeInMs);
        c->fadeOutMs = juce::jlimit (0.0f, 500.0f, fadeOutMs);
        publishSnapshot();
    }
}

void ClipEngine::setClipStartSample (int clipId, int64_t startSample)
{
    if (auto* c = findClipMutable (clipId))
    {
        c->startSampleInHost = std::max<int64_t> (0, startSample);
        publishSnapshot();
    }
}

void ClipEngine::setClipTunedAudio (int clipId,
                                    std::shared_ptr<const juce::AudioBuffer<float>> tuned,
                                    const juce::String& pitchSummary)
{
    if (auto* c = findClipMutable (clipId))
    {
        c->tunedAudio = std::move (tuned);
        c->pitchSummary = pitchSummary;
        publishSnapshot();
    }
}

void ClipEngine::setClipConverting (int clipId, const juce::String& statusMsg)
{
    if (auto* c = findClipMutable (clipId))
    {
        c->state = ClipState::Converting;
        c->statusMessage = statusMsg;
    }
}

void ClipEngine::setClipConvertedAudio (int clipId,
                                        std::shared_ptr<const juce::AudioBuffer<float>> converted,
                                        const juce::String& voiceName)
{
    if (auto* c = findClipMutable (clipId))
    {
        c->convertedAudio = std::move (converted);
        c->state = ClipState::Ready;
        c->voiceUsed = voiceName;
        c->statusMessage = "Converted (" + voiceName + ")";
        publishSnapshot();
    }
}

void ClipEngine::setClipFailed (int clipId, const juce::String& errorMsg)
{
    if (auto* c = findClipMutable (clipId))
    {
        c->state = ClipState::Failed;
        c->statusMessage = errorMsg;
    }
}

void ClipEngine::removeClip (int clipId)
{
    if (activeAuditionClipId == clipId)
        stopAudition();

    clips.erase (std::remove_if (clips.begin(), clips.end(),
                                 [clipId] (const VocalClip& c) { return c.id == clipId; }),
                 clips.end());
    publishSnapshot();
}

void ClipEngine::clearAllClips()
{
    stopAudition();
    clips.clear();
    publishSnapshot();
}

void ClipEngine::startAudition (int clipId, AuditionSource source)
{
    const auto* clip = findClip (clipId);
    if (clip == nullptr)
        return;

    auto audio = clip->getAudioForSource (source);
    if (audio == nullptr || audio->getNumSamples() <= 0)
        return;

    activeAuditionBuffer = std::move (audio);
    activeAuditionClipId = clipId;
    auditionPosition.store (0, std::memory_order_relaxed);
    publishSnapshot();
    auditionPlaying.store (true, std::memory_order_release);
}

void ClipEngine::stopAudition()
{
    auditionPlaying.store (false, std::memory_order_release);
    auditionPosition.store (0, std::memory_order_relaxed);
}

void ClipEngine::publishSnapshot()
{
    auto next = std::make_shared<PlaybackSnapshot>();
    next->auditionBuffer = activeAuditionBuffer;
    next->auditionClipId = activeAuditionClipId;

    for (const auto& c : clips)
    {
        if (! c.enabled || c.convertedAudio == nullptr || c.convertedAudio->getNumSamples() <= 0)
            continue;

        ActivePlaybackClip ap;
        ap.clipId = c.id;
        ap.startSample = c.startSampleInHost;
        ap.fadeInSamples = static_cast<int> (std::round (c.fadeInMs * 0.001 * currentSampleRate));
        ap.fadeOutSamples = static_cast<int> (std::round (c.fadeOutMs * 0.001 * currentSampleRate));
        ap.audio = c.convertedAudio;
        next->timelineClips.push_back (std::move (ap));
    }

    const int currentIdx = activeSlotIndex.load (std::memory_order_relaxed);
    int targetIdx = (currentIdx + 1) % static_cast<int> (snapshotSlots.size());

    // Pick a slot that currently has zero audio-thread readers
    for (int attempt = 0; attempt < static_cast<int> (snapshotSlots.size()); ++attempt)
    {
        const int candidate = (currentIdx + 1 + attempt) % static_cast<int> (snapshotSlots.size());
        if (candidate != currentIdx && snapshotSlots[static_cast<size_t> (candidate)].readers.load (std::memory_order_acquire) == 0)
        {
            targetIdx = candidate;
            break;
        }
    }

    snapshotSlots[static_cast<size_t> (targetIdx)].snapshot = std::move (next);
    activeSlotIndex.store (targetIdx, std::memory_order_release);
}

float ClipEngine::computeEdgeFadeGain (int sampleOffset, int totalLength, int fadeInSamples, int fadeOutSamples)
{
    float gain = 1.0f;

    if (fadeInSamples > 1 && sampleOffset < fadeInSamples)
    {
        const float t = static_cast<float> (sampleOffset) / static_cast<float> (fadeInSamples);
        gain *= 0.5f * (1.0f - std::cos (kPi * juce::jlimit (0.0f, 1.0f, t)));
    }

    const int samplesFromEnd = totalLength - 1 - sampleOffset;
    if (fadeOutSamples > 1 && samplesFromEnd < fadeOutSamples)
    {
        const float t = static_cast<float> (samplesFromEnd) / static_cast<float> (fadeOutSamples);
        gain *= 0.5f * (1.0f - std::cos (kPi * juce::jlimit (0.0f, 1.0f, t)));
    }

    return gain;
}

void ClipEngine::captureInputOnly (const juce::AudioBuffer<float>& inputBuffer,
                                   bool transportIsPlaying,
                                   int64_t transportSamplePos)
{
    const int numSamples = inputBuffer.getNumSamples();
    const int numChannels = inputBuffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (! recordingActive.load (std::memory_order_acquire))
        return;

    bool expected = false;
    if (recordStartCaptured.compare_exchange_strong (expected, true, std::memory_order_acq_rel))
    {
        if (transportIsPlaying)
            pendingRecordStartSample.store (transportSamplePos, std::memory_order_relaxed);
    }

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    recordFifo.prepareToWrite (numSamples, start1, size1, start2, size2);

    const int writeCh = std::min (numChannels, recordRingBuffer.getNumChannels());
    for (int ch = 0; ch < writeCh; ++ch)
    {
        const float* src = inputBuffer.getReadPointer (ch);
        if (size1 > 0)
            recordRingBuffer.copyFrom (ch, start1, src, size1);
        if (size2 > 0)
            recordRingBuffer.copyFrom (ch, start2, src + size1, size2);
    }
    recordFifo.finishedWrite (size1 + size2);
}

void ClipEngine::processAudio (juce::AudioBuffer<float>& buffer,
                               bool hostIsPlaying,
                               int64_t hostTimeInSamples,
                               float dryWetMix,
                               float outputGainLinear,
                               bool bypassClips,
                               bool overdubAddMode,
                               bool skipRecordCapture)
{
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    // 1. Lock-free capture into FIFO while armed/recording
    if (! skipRecordCapture)
        captureInputOnly (buffer, hostIsPlaying, hostTimeInSamples);

    // 2. Acquire wait-free snapshot
    const int slotIdx = activeSlotIndex.load (std::memory_order_acquire);
    auto& slot = snapshotSlots[static_cast<size_t> (slotIdx)];
    slot.readers.fetch_add (1, std::memory_order_acq_rel);
    const auto* snap = slot.snapshot.get();

    const float wet = juce::jlimit (0.0f, 1.0f, dryWetMix);

    if (snap != nullptr && ! bypassClips)
    {
        // 2a. Direct audition playback (standalone or previewing a take)
        if (auditionPlaying.load (std::memory_order_acquire) && snap->auditionBuffer != nullptr)
        {
            const auto& aud = *snap->auditionBuffer;
            const int totalAudSamples = aud.getNumSamples();
            const int audChannels = aud.getNumChannels();
            int pos = auditionPosition.load (std::memory_order_relaxed);

            for (int i = 0; i < numSamples; ++i)
            {
                if (pos >= totalAudSamples)
                {
                    auditionPlaying.store (false, std::memory_order_release);
                    pos = 0;
                    break;
                }

                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const int srcCh = std::min (ch, audChannels - 1);
                    buffer.setSample (ch, i, aud.getSample (srcCh, pos));
                }
                ++pos;
            }
            auditionPosition.store (pos, std::memory_order_relaxed);
        }
        // 2b. Timeline-synced punch-in clip replacement or overdub mixing
        else if (hostIsPlaying && ! snap->timelineClips.empty())
        {
            const int64_t blockStart = hostTimeInSamples;
            const int64_t blockEnd = blockStart + numSamples;

            for (const auto& clip : snap->timelineClips)
            {
                const int clipLen = clip.audio->getNumSamples();
                const int64_t clipStart = clip.startSample;
                const int64_t clipEnd = clipStart + clipLen;

                if (clipEnd <= blockStart || clipStart >= blockEnd)
                    continue;

                const int64_t overlapStart = std::max (blockStart, clipStart);
                const int64_t overlapEnd = std::min (blockEnd, clipEnd);
                const int clipChannels = clip.audio->getNumChannels();

                for (int64_t timelinePos = overlapStart; timelinePos < overlapEnd; ++timelinePos)
                {
                    const int dstIdx = static_cast<int> (timelinePos - blockStart);
                    const int srcIdx = static_cast<int> (timelinePos - clipStart);
                    const float edgeFade = computeEdgeFadeGain (srcIdx, clipLen, clip.fadeInSamples, clip.fadeOutSamples);
                    const float blend = edgeFade * wet;

                    for (int ch = 0; ch < numChannels; ++ch)
                    {
                        const int srcCh = std::min (ch, clipChannels - 1);
                        const float drySample = buffer.getSample (ch, dstIdx);
                        const float wetSample = clip.audio->getSample (srcCh, srcIdx);
                        const float mixed = overdubAddMode
                                                ? (drySample + wetSample * blend)
                                                : (drySample * (1.0f - blend) + wetSample * blend);
                        buffer.setSample (ch, dstIdx, mixed);
                    }
                }
            }
        }
    }

    slot.readers.fetch_sub (1, std::memory_order_acq_rel);

    if (std::abs (outputGainLinear - 1.0f) > 1e-4f)
        buffer.applyGain (outputGainLinear);
}

} // namespace vocalcloner
