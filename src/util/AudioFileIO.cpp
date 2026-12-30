#include "AudioFileIO.h"

#include <cmath>
#include <memory>

namespace vocalcloner
{

namespace
{
void registerSupportedFormats (juce::AudioFormatManager& fm)
{
    fm.registerBasicFormats();
}
} // namespace

bool AudioFileIO::writeWavFile (const juce::File& targetFile,
                                const juce::AudioBuffer<float>& buffer,
                                double sampleRate,
                                int bitsPerSample,
                                juce::String* outError)
{
    if (buffer.getNumChannels() <= 0 || buffer.getNumSamples() <= 0 || sampleRate <= 0.0)
    {
        if (outError != nullptr) *outError = "Cannot write empty audio buffer.";
        return false;
    }

    targetFile.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = targetFile.createOutputStream();
    if (stream == nullptr)
    {
        if (outError != nullptr) *outError = "Failed to create output file: " + targetFile.getFullPathName();
        return false;
    }

    juce::WavAudioFormat wav;
    auto options = juce::AudioFormatWriterOptions()
                       .withSampleRate (sampleRate)
                       .withNumChannels (buffer.getNumChannels())
                       .withBitsPerSample (bitsPerSample);
    auto writer = wav.createWriterFor (stream, options);

    if (writer == nullptr)
    {
        if (outError != nullptr) *outError = "Failed to initialize WAV writer.";
        return false;
    }

    const bool ok = writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    if (! ok && outError != nullptr)
        *outError = "Failed while writing WAV samples.";
    return ok;
}

bool AudioFileIO::encodeWavToMemory (juce::MemoryBlock& dest,
                                     const juce::AudioBuffer<float>& buffer,
                                     double sampleRate,
                                     int bitsPerSample,
                                     juce::String* outError)
{
    if (buffer.getNumChannels() <= 0 || buffer.getNumSamples() <= 0 || sampleRate <= 0.0)
    {
        if (outError != nullptr) *outError = "Cannot encode empty audio buffer.";
        return false;
    }

    dest.reset();
    std::unique_ptr<juce::OutputStream> memStream = std::make_unique<juce::MemoryOutputStream> (dest, false);
    juce::WavAudioFormat wav;
    auto options = juce::AudioFormatWriterOptions()
                       .withSampleRate (sampleRate)
                       .withNumChannels (buffer.getNumChannels())
                       .withBitsPerSample (bitsPerSample);
    auto writer = wav.createWriterFor (memStream, options);

    if (writer == nullptr)
    {
        if (outError != nullptr) *outError = "Failed to initialize in-memory WAV writer.";
        return false;
    }

    const bool ok = writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    writer.reset(); // flushes header sizes into MemoryOutputStream
    if (! ok && outError != nullptr)
        *outError = "Failed while writing in-memory WAV samples.";
    return ok;
}

bool AudioFileIO::readAudioFile (const juce::File& sourceFile,
                                 juce::AudioBuffer<float>& outBuffer,
                                 double targetSampleRate,
                                 double* outOriginalSampleRate,
                                 juce::String* outError)
{
    if (! sourceFile.existsAsFile())
    {
        if (outError != nullptr) *outError = "Audio file does not exist: " + sourceFile.getFullPathName();
        return false;
    }

    juce::AudioFormatManager fm;
    registerSupportedFormats (fm);

    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (sourceFile));
    if (reader == nullptr)
    {
        if (outError != nullptr) *outError = "Unsupported or unreadable audio file format.";
        return false;
    }

    const int numChannels = static_cast<int> (reader->numChannels);
    const int numSamples = static_cast<int> (reader->lengthInSamples);
    if (numChannels <= 0 || numSamples <= 0)
    {
        if (outError != nullptr) *outError = "Audio file contains no samples.";
        return false;
    }

    juce::AudioBuffer<float> raw (numChannels, numSamples);
    reader->read (&raw, 0, numSamples, 0, true, true);

    if (outOriginalSampleRate != nullptr)
        *outOriginalSampleRate = reader->sampleRate;

    if (targetSampleRate > 0.0 && std::abs (reader->sampleRate - targetSampleRate) > 1.0)
        outBuffer = resampleBuffer (raw, reader->sampleRate, targetSampleRate);
    else
        outBuffer = std::move (raw);

    return true;
}

bool AudioFileIO::decodeAudioFromMemory (const juce::MemoryBlock& data,
                                         juce::AudioBuffer<float>& outBuffer,
                                         double targetSampleRate,
                                         double* outOriginalSampleRate,
                                         juce::String* outError)
{
    if (data.getSize() == 0)
    {
        if (outError != nullptr) *outError = "Empty audio response payload.";
        return false;
    }

    juce::AudioFormatManager fm;
    registerSupportedFormats (fm);

    auto memStream = std::make_unique<juce::MemoryInputStream> (data, false);
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (std::move (memStream)));

    // Fallback: write temp file with extension heuristic if stream reader failed
    if (reader == nullptr)
    {
        juce::String ext = ".wav";
        const auto* bytes = static_cast<const unsigned char*> (data.getData());
        if (data.getSize() >= 3
            && ((bytes[0] == 'I' && bytes[1] == 'D' && bytes[2] == '3')
                || (bytes[0] == 0xFF && (bytes[1] & 0xE0) == 0xE0)))
        {
            ext = ".mp3";
        }
        else if (data.getSize() >= 4 && bytes[0] == 'f' && bytes[1] == 'L' && bytes[2] == 'a' && bytes[3] == 'C')
        {
            ext = ".flac";
        }

        const auto tmp = juce::File::createTempFile (ext);
        if (tmp.replaceWithData (data.getData(), data.getSize()))
        {
            const bool ok = readAudioFile (tmp, outBuffer, targetSampleRate, outOriginalSampleRate, outError);
            tmp.deleteFile();
            return ok;
        }

        if (outError != nullptr) *outError = "Failed to decode audio response (expected WAV/MP3/FLAC).";
        return false;
    }

    const int numChannels = static_cast<int> (reader->numChannels);
    const int numSamples = static_cast<int> (reader->lengthInSamples);
    if (numChannels <= 0 || numSamples <= 0)
    {
        if (outError != nullptr) *outError = "Decoded audio response is empty.";
        return false;
    }

    juce::AudioBuffer<float> raw (numChannels, numSamples);
    reader->read (&raw, 0, numSamples, 0, true, true);

    if (outOriginalSampleRate != nullptr)
        *outOriginalSampleRate = reader->sampleRate;

    if (targetSampleRate > 0.0 && std::abs (reader->sampleRate - targetSampleRate) > 1.0)
        outBuffer = resampleBuffer (raw, reader->sampleRate, targetSampleRate);
    else
        outBuffer = std::move (raw);

    return true;
}

juce::AudioBuffer<float> AudioFileIO::resampleBuffer (const juce::AudioBuffer<float>& input,
                                                      double sourceSampleRate,
                                                      double targetSampleRate)
{
    if (sourceSampleRate <= 0.0 || targetSampleRate <= 0.0 || std::abs (sourceSampleRate - targetSampleRate) < 1.0)
        return input;

    const double ratio = sourceSampleRate / targetSampleRate;
    const int numChannels = input.getNumChannels();
    const int outSamples = std::max (1, static_cast<int> (std::round (static_cast<double> (input.getNumSamples()) / ratio)));

    juce::AudioBuffer<float> resampled (numChannels, outSamples);
    resampled.clear();

    for (int ch = 0; ch < numChannels; ++ch)
    {
        juce::LagrangeInterpolator interpolator;
        interpolator.reset();
        interpolator.process (ratio, input.getReadPointer (ch), resampled.getWritePointer (ch), outSamples);
    }

    return resampled;
}

} // namespace vocalcloner
