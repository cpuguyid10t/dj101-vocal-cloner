#pragma once

#include "ClipEngine.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <memory>

namespace vocalcloner
{

/**
 * Wait-free backing/song track player & offline mixdown engine for Standalone Studio mode.
 * Allows loading a beat or full vocal track, scrubbing to any point, overdubbing or
 * replacing words with cloned punch-ins, and exporting a 24-bit WAV mixdown.
 */
class TrackDeck
{
public:
    TrackDeck();

    void prepare (double sampleRate);
    void reset();

    // --- Message / UI thread API ---
    void loadTrack (const juce::String& name,
                    const juce::AudioBuffer<float>& audio,
                    double sampleRate);
    void clearTrack();

    bool hasTrack() const { return activeBuffer != nullptr && activeBuffer->getNumSamples() > 0; }
    juce::String getTrackName() const { return trackName; }
    int64_t getLengthInSamples() const { return trackLengthSamples.load (std::memory_order_acquire); }
    double getSampleRate() const { return currentSampleRate; }
    std::shared_ptr<const juce::AudioBuffer<float>> getTrackBuffer() const { return activeBuffer; }

    void play();
    void pause();
    void stop();
    void setPlayheadSample (int64_t samplePos);

    bool isPlaying() const { return playing.load (std::memory_order_acquire); }
    int64_t getPlayheadSample() const { return playheadSample.load (std::memory_order_acquire); }

    void setTrackGain (float linearGain) { trackGain.store (juce::jlimit (0.0f, 1.5f, linearGain), std::memory_order_relaxed); }
    float getTrackGain() const { return trackGain.load (std::memory_order_relaxed); }

    /** false = Mix Over Beat (add cloned vocals on top), true = Replace Track (crossfade track out during punch-ins). */
    void setReplaceMode (bool shouldReplace) { replaceMode.store (shouldReplace, std::memory_order_release); }
    bool isReplaceMode() const { return replaceMode.load (std::memory_order_acquire); }

    // --- Audio thread API (wait-free, zero allocations) ---
    /**
     * Renders the loaded track into destBuffer and advances the playhead.
     * Returns the starting sample position of this block.
     */
    int64_t renderBlock (juce::AudioBuffer<float>& destBuffer, bool mixIntoExisting);

    /** Offline master mixdown combining the loaded track + all enabled converted punch-in clips. */
    static juce::AudioBuffer<float> renderMixdown (const TrackDeck& deck,
                                                   const ClipEngine& clips,
                                                   float dryWetMix,
                                                   float outputGainLinear);

private:
    void publishTrack (std::shared_ptr<const juce::AudioBuffer<float>> buf);

    double currentSampleRate = 44100.0;
    juce::String trackName;
    std::shared_ptr<const juce::AudioBuffer<float>> activeBuffer;

    std::atomic<int64_t> trackLengthSamples { 0 };
    std::atomic<int64_t> playheadSample { 0 };
    std::atomic<bool> playing { false };
    std::atomic<float> trackGain { 0.85f };
    std::atomic<bool> replaceMode { false };

    struct TrackSlot
    {
        std::shared_ptr<const juce::AudioBuffer<float>> buffer;
        std::atomic<int> readers { 0 };
    };
    std::array<TrackSlot, 4> slots;
    std::atomic<int> activeSlot { 0 };
};

} // namespace vocalcloner
