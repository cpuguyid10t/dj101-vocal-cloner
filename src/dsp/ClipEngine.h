#pragma once

#include "PitchCorrector.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace vocalcloner
{

enum class ClipState : int
{
    Recorded = 0,
    Converting,
    Ready,
    Failed
};

enum class AuditionSource : int
{
    Cloned = 0,
    TunedDry,
    OriginalDry
};

struct VocalClip
{
    int id = 0;
    juce::String name;
    int64_t startSampleInHost = 0;
    double sampleRate = 44100.0;
    float fadeInMs = 25.0f;
    float fadeOutMs = 25.0f;
    bool enabled = true;
    ClipState state = ClipState::Recorded;
    juce::String statusMessage;
    juce::String pitchSummary;
    juce::String voiceUsed;

    std::shared_ptr<const juce::AudioBuffer<float>> rawAudio;
    std::shared_ptr<const juce::AudioBuffer<float>> tunedAudio;
    std::shared_ptr<const juce::AudioBuffer<float>> convertedAudio;

    std::shared_ptr<const juce::AudioBuffer<float>> getAudioForSource (AuditionSource source) const;
    int getLengthInSamples() const;
};

struct ActivePlaybackClip
{
    int clipId = 0;
    int64_t startSample = 0;
    int fadeInSamples = 0;
    int fadeOutSamples = 0;
    std::shared_ptr<const juce::AudioBuffer<float>> audio;
};

struct PlaybackSnapshot
{
    std::vector<ActivePlaybackClip> timelineClips;
    std::shared_ptr<const juce::AudioBuffer<float>> auditionBuffer;
    int auditionClipId = -1;
};

/**
 * Lock-free audio-thread recorder + wait-free timeline-anchored multi-clip playback engine
 * designed for vocal punch-ins (replacing individual words/phrases with smooth crossfades).
 */
class ClipEngine
{
public:
    ClipEngine();

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    // --- Message / UI thread API ---
    void startRecording (int64_t hostSamplePosition, const juce::String& label = {});
    int stopRecordingAndCommitClip(); // returns new clip ID, or 0 if too short
    bool isRecording() const { return recordingActive.load (std::memory_order_acquire); }

    /** Must be called periodically from a UI/message timer (e.g. every 25ms) to drain lock-free record FIFO. */
    void drainRecordFifo();

    int addImportedClip (const juce::String& name,
                         const juce::AudioBuffer<float>& audio,
                         double sampleRate,
                         int64_t startSampleInHost = 0);

    std::vector<VocalClip> getClipsSnapshot() const;
    const VocalClip* findClip (int clipId) const;
    VocalClip* findClipMutable (int clipId);

    void setClipEnabled (int clipId, bool enabled);
    void setClipFadeMs (int clipId, float fadeInMs, float fadeOutMs);
    void setClipStartSample (int clipId, int64_t startSample);
    void setClipTunedAudio (int clipId,
                            std::shared_ptr<const juce::AudioBuffer<float>> tuned,
                            const juce::String& pitchSummary);
    void setClipConverting (int clipId, const juce::String& statusMsg);
    void setClipConvertedAudio (int clipId,
                                std::shared_ptr<const juce::AudioBuffer<float>> converted,
                                const juce::String& voiceName);
    void setClipFailed (int clipId, const juce::String& errorMsg);
    void removeClip (int clipId);
    void clearAllClips();

    // Standalone / direct audition transport
    void startAudition (int clipId, AuditionSource source);
    void stopAudition();
    bool isAuditionPlaying() const { return auditionPlaying.load (std::memory_order_acquire); }
    int getAuditionPositionSamples() const { return auditionPosition.load (std::memory_order_relaxed); }

    /** Rebuilds the immutable audio-thread playback snapshot. Call after modifying clips. */
    void publishSnapshot();

    // --- Audio thread API (wait-free, zero allocations) ---
    void processAudio (juce::AudioBuffer<float>& buffer,
                       bool hostIsPlaying,
                       int64_t hostTimeInSamples,
                       float dryWetMix,
                       float outputGainLinear,
                       bool bypassClips,
                       bool overdubAddMode = false,
                       bool skipRecordCapture = false);

    /** Captures only the raw input samples into the lock-free recording FIFO (used when overdubbing over a backing track). */
    void captureInputOnly (const juce::AudioBuffer<float>& inputBuffer,
                           bool transportIsPlaying,
                           int64_t transportSamplePos);

    int getRecordingLengthSamples() const { return static_cast<int> (stagingChannels.empty() ? 0 : stagingChannels[0].size()); }

private:
    static float computeEdgeFadeGain (int sampleOffset, int totalLength, int fadeInSamples, int fadeOutSamples);

    double currentSampleRate = 44100.0;
    int configuredChannels = 2;

    // Lock-free recording FIFO (audio thread writes, message thread drains)
    juce::AbstractFifo recordFifo { 1 };
    juce::AudioBuffer<float> recordRingBuffer;
    std::atomic<bool> recordingActive { false };
    std::atomic<bool> recordStartCaptured { false };
    std::atomic<int64_t> pendingRecordStartSample { 0 };

    // Message-thread staging storage for active recording
    int64_t activeRecordStartSample = 0;
    juce::String activeRecordLabel;
    std::vector<std::vector<float>> stagingChannels;

    // Message-thread clip list
    std::vector<VocalClip> clips;
    int nextClipId = 1;

    // Audition playback state
    std::atomic<bool> auditionPlaying { false };
    std::atomic<int> auditionPosition { 0 };
    std::shared_ptr<const juce::AudioBuffer<float>> activeAuditionBuffer;
    int activeAuditionClipId = -1;

    // 4-slot wait-free snapshot publisher
    struct SnapshotSlot
    {
        std::shared_ptr<const PlaybackSnapshot> snapshot;
        std::atomic<int> readers { 0 };
    };
    std::array<SnapshotSlot, 4> snapshotSlots;
    std::atomic<int> activeSlotIndex { 0 };
};

} // namespace vocalcloner
