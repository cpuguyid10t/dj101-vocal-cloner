#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

namespace vocalcloner
{

class AudioFileIO
{
public:
    /** Writes a buffer as 16-bit PCM WAV to disk (for multipart upload or export). */
    static bool writeWavFile (const juce::File& targetFile,
                              const juce::AudioBuffer<float>& buffer,
                              double sampleRate,
                              int bitsPerSample = 16,
                              juce::String* outError = nullptr);

    /** Writes a buffer as 16-bit PCM WAV into a MemoryBlock. */
    static bool encodeWavToMemory (juce::MemoryBlock& dest,
                                   const juce::AudioBuffer<float>& buffer,
                                   double sampleRate,
                                   int bitsPerSample = 16,
                                   juce::String* outError = nullptr);

    /** Decodes WAV, MP3, AIFF, or FLAC from a file and resamples to targetSampleRate (if > 0). */
    static bool readAudioFile (const juce::File& sourceFile,
                               juce::AudioBuffer<float>& outBuffer,
                               double targetSampleRate,
                               double* outOriginalSampleRate = nullptr,
                               juce::String* outError = nullptr);

    /** Decodes WAV, MP3, AIFF, or FLAC from raw memory bytes and resamples to targetSampleRate (if > 0). */
    static bool decodeAudioFromMemory (const juce::MemoryBlock& data,
                                       juce::AudioBuffer<float>& outBuffer,
                                       double targetSampleRate,
                                       double* outOriginalSampleRate = nullptr,
                                       juce::String* outError = nullptr);

    /** High-quality Lagrange resampling helper. */
    static juce::AudioBuffer<float> resampleBuffer (const juce::AudioBuffer<float>& input,
                                                    double sourceSampleRate,
                                                    double targetSampleRate);
};

} // namespace vocalcloner
