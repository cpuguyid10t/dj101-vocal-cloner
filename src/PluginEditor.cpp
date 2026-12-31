#include "PluginEditor.h"
#include "BinaryData.h"

#include <cmath>

// =============================================================================
// DJ101LookAndFeel
// =============================================================================

DJ101LookAndFeel::DJ101LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, kBgObsidian);
    setColour (juce::Label::textColourId, kChromeWhite);
    setColour (juce::TextEditor::backgroundColourId, kBgObsidian);
    setColour (juce::TextEditor::textColourId, kChromeWhite);
    setColour (juce::TextEditor::outlineColourId, kBorderChrome);
    setColour (juce::TextEditor::focusedOutlineColourId, kElectricBlue);
    setColour (juce::ComboBox::backgroundColourId, kPanelRaised);
    setColour (juce::ComboBox::textColourId, kChromeWhite);
    setColour (juce::ComboBox::outlineColourId, kBorderChrome);
    setColour (juce::ComboBox::arrowColourId, kElectricBlue);
    setColour (juce::PopupMenu::backgroundColourId, kPanelDark);
    setColour (juce::PopupMenu::textColourId, kChromeWhite);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kRoyalBlue);
    setColour (juce::ListBox::backgroundColourId, kBgObsidian);
    setColour (juce::ListBox::outlineColourId, kBorderChrome);
    setColour (juce::Slider::textBoxTextColourId, kChromeWhite);
    setColour (juce::Slider::textBoxBackgroundColourId, kBgObsidian);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

void DJ101LookAndFeel::drawRotarySlider (juce::Graphics& g,
                                         int x, int y, int width, int height,
                                         float sliderPosProportional,
                                         float rotaryStartAngle,
                                         float rotaryEndAngle,
                                         juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const float cx = bounds.getCentreX();
    const float cy = bounds.getCentreY();
    const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // Outer track arc
    juce::Path bgArc;
    bgArc.addCentredArc (cx, cy, radius - 2.0f, radius - 2.0f, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (kBorderChrome);
    g.strokePath (bgArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Active electric blue value arc
    juce::Path valArc;
    valArc.addCentredArc (cx, cy, radius - 2.0f, radius - 2.0f, 0.0f, rotaryStartAngle, angle, true);
    g.setColour (slider.isEnabled() ? kElectricBlue : kSilverMuted.withAlpha (0.4f));
    g.strokePath (valArc, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Vinyl disc knob body with concentric groove rings
    const float discR = radius - 7.0f;
    if (discR > 4.0f)
    {
        juce::ColourGradient discGrad (juce::Colour (0xff1a2236), cx - discR * 0.4f, cy - discR * 0.4f,
                                       juce::Colour (0xff06080d), cx + discR * 0.5f, cy + discR * 0.5f, true);
        g.setGradientFill (discGrad);
        g.fillEllipse (cx - discR, cy - discR, discR * 2.0f, discR * 2.0f);

        // Subtle vinyl grooves
        g.setColour (kChromeWhite.withAlpha (0.07f));
        g.drawEllipse (cx - discR * 0.78f, cy - discR * 0.78f, discR * 1.56f, discR * 1.56f, 0.8f);
        g.drawEllipse (cx - discR * 0.56f, cy - discR * 0.56f, discR * 1.12f, discR * 1.12f, 0.8f);

        // Chrome rim
        g.setColour (kChromeWhite.withAlpha (0.28f));
        g.drawEllipse (cx - discR, cy - discR, discR * 2.0f, discR * 2.0f, 1.0f);

        // Center spindle cap
        const float capR = discR * 0.28f;
        g.setColour (kRoyalBlue.withAlpha (0.9f));
        g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

        // Indicator needle
        juce::Path pointer;
        pointer.addRoundedRectangle (-1.6f, -discR + 2.0f, 3.2f, discR * 0.52f, 1.4f);
        pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (cx, cy));
        g.setColour (kChromeWhite);
        g.fillPath (pointer);
    }
}

void DJ101LookAndFeel::drawButtonBackground (juce::Graphics& g,
                                             juce::Button& button,
                                             const juce::Colour& backgroundColour,
                                             bool isHovered,
                                             bool isDown)
{
    auto area = button.getLocalBounds().toFloat().reduced (1.0f);
    auto base = backgroundColour;
    if (! button.isEnabled())
        base = base.withAlpha (0.4f);
    else if (isDown)
        base = base.darker (0.2f);
    else if (isHovered)
        base = base.brighter (0.14f);

    g.setColour (base);
    g.fillRoundedRectangle (area, 6.0f);

    g.setColour (isHovered ? kElectricBlue : kChromeWhite.withAlpha (0.22f));
    g.drawRoundedRectangle (area, 6.0f, 1.1f);
}

void DJ101LookAndFeel::drawToggleButton (juce::Graphics& g,
                                         juce::ToggleButton& button,
                                         bool isHovered,
                                         bool /*isDown*/)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const float pillW = 32.0f;
    const float pillH = 17.0f;
    const float pillY = bounds.getCentreY() - pillH * 0.5f;
    const juce::Rectangle<float> pill (2.0f, pillY, pillW, pillH);

    const bool on = button.getToggleState();
    g.setColour (on ? kRoyalBlue : kPanelRaised);
    g.fillRoundedRectangle (pill, pillH * 0.5f);

    g.setColour (on ? kElectricBlue.brighter (0.3f) : (isHovered ? kElectricBlue : kBorderChrome));
    g.drawRoundedRectangle (pill, pillH * 0.5f, 1.1f);

    const float knobD = pillH - 4.0f;
    const float knobX = on ? (pill.getRight() - knobD - 2.0f) : (pill.getX() + 2.0f);
    g.setColour (kChromeWhite);
    g.fillEllipse (knobX, pill.getY() + 2.0f, knobD, knobD);

    g.setColour (button.isEnabled() ? kChromeWhite : kSilverMuted);
    g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
    g.drawFittedText (button.getButtonText(),
                      static_cast<int> (pill.getRight() + 7.0f),
                      0,
                      button.getWidth() - static_cast<int> (pill.getRight() + 8.0f),
                      button.getHeight(),
                      juce::Justification::centredLeft,
                      1);
}

void DJ101LookAndFeel::drawComboBox (juce::Graphics& g,
                                     int width, int height,
                                     bool /*isButtonDown*/,
                                     int /*buttonX*/, int /*buttonY*/, int /*buttonW*/, int /*buttonH*/,
                                     juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
    g.setColour (kPanelRaised);
    g.fillRoundedRectangle (area, 5.0f);
    g.setColour (box.hasKeyboardFocus (false) ? kElectricBlue : kBorderChrome);
    g.drawRoundedRectangle (area, 5.0f, 1.0f);

    juce::Path arrow;
    const float ax = static_cast<float> (width) - 16.0f;
    const float ay = static_cast<float> (height) * 0.5f - 2.0f;
    arrow.startNewSubPath (ax, ay);
    arrow.lineTo (ax + 4.5f, ay + 5.0f);
    arrow.lineTo (ax + 9.0f, ay);
    g.setColour (kElectricBlue);
    g.strokePath (arrow, juce::PathStrokeType (1.8f));
}

// =============================================================================
// LivePitchTunerComponent
// =============================================================================

void LivePitchTunerComponent::updateTelemetry (const vocalcloner::LivePitchTelemetry& telemetry, bool pitchCorrectionEnabled)
{
    voiced = telemetry.voiced.load (std::memory_order_relaxed);
    nearestMidi = telemetry.nearestMidiNote.load (std::memory_order_relaxed);
    centsError = telemetry.centsError.load (std::memory_order_relaxed);
    detectedHz = telemetry.detectedHz.load (std::memory_order_relaxed);
    correctionEnabled = pitchCorrectionEnabled;
    repaint();
}

void LivePitchTunerComponent::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (DJ101LookAndFeel::kBgObsidian);
    g.fillRoundedRectangle (area, 7.0f);
    g.setColour (correctionEnabled ? DJ101LookAndFeel::kElectricBlue : DJ101LookAndFeel::kBorderChrome);
    g.drawRoundedRectangle (area, 7.0f, 1.2f);

    auto inner = area.reduced (8.0f, 5.0f);
    auto topRow = inner.removeFromTop (24.0f);

    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    g.setColour (DJ101LookAndFeel::kSilverMuted);
    g.drawText (correctionEnabled ? "PITCH TUNER | ON" : "LIVE TUNER",
                topRow.removeFromLeft (118.0f), juce::Justification::centredLeft);

    const juce::String noteStr = voiced ? vocalcloner::PitchCorrector::midiNoteToName (nearestMidi) : "--";
    const bool inTune = voiced && std::abs (centsError) < 12.0f;
    g.setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
    g.setColour (voiced ? (inTune ? DJ101LookAndFeel::kInTuneGreen : DJ101LookAndFeel::kChromeWhite)
                        : DJ101LookAndFeel::kSilverMuted);
    g.drawText (noteStr, topRow.removeFromLeft (46.0f), juce::Justification::centred);

    const juce::String centsStr = voiced
        ? ((centsError >= 0.0f ? "+" : "") + juce::String (static_cast<int> (std::round (centsError))) + "c")
        : "0c";
    g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    g.setColour (voiced ? (inTune ? DJ101LookAndFeel::kInTuneGreen : DJ101LookAndFeel::kElectricBlue)
                        : DJ101LookAndFeel::kSilverMuted);
    g.drawText (centsStr, topRow, juce::Justification::centredRight);

    // Cents meter bar (-50 .. +50)
    auto bar = inner.reduced (2.0f, 5.0f);
    g.setColour (DJ101LookAndFeel::kPanelRaised);
    g.fillRoundedRectangle (bar, 3.0f);

    const float midX = bar.getCentreX();
    g.setColour (DJ101LookAndFeel::kChromeWhite.withAlpha (0.4f));
    g.drawVerticalLine (static_cast<int> (midX), bar.getY(), bar.getBottom());

    if (voiced)
    {
        const float norm = juce::jlimit (-1.0f, 1.0f, centsError / 50.0f);
        const float indicatorX = midX + norm * (bar.getWidth() * 0.46f);
        g.setColour (inTune ? DJ101LookAndFeel::kInTuneGreen : DJ101LookAndFeel::kElectricBlue);
        g.fillRoundedRectangle (indicatorX - 3.5f, bar.getY() - 1.0f, 7.0f, bar.getHeight() + 2.0f, 3.0f);
    }
}

// =============================================================================
// WaveformViewComponent
// =============================================================================

WaveformViewComponent::WaveformViewComponent (VocalClonerAudioProcessor& proc)
    : processor (proc)
{
}

void WaveformViewComponent::setDisplayData (std::shared_ptr<const juce::AudioBuffer<float>> dryBuf,
                                            std::shared_ptr<const juce::AudioBuffer<float>> tunedBuf,
                                            std::shared_ptr<const juce::AudioBuffer<float>> clonedBuf,
                                            float fadeIn,
                                            float fadeOut,
                                            double sr,
                                            bool recordingNow,
                                            double recordSeconds,
                                            float auditionNormPos)
{
    dry = std::move (dryBuf);
    tuned = std::move (tunedBuf);
    cloned = std::move (clonedBuf);
    fadeInMs = fadeIn;
    fadeOutMs = fadeOut;
    sampleRate = (sr > 0.0) ? sr : 44100.0;
    isRecording = recordingNow;
    recordingSeconds = recordSeconds;
    playheadNorm = auditionNormPos;
    repaint();
}

void WaveformViewComponent::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (DJ101LookAndFeel::kBgObsidian);
    g.fillRoundedRectangle (area, 8.0f);

    // Subtle grid lines
    g.setColour (DJ101LookAndFeel::kBorderChrome.withAlpha (0.28f));
    g.drawHorizontalLine (static_cast<int> (area.getCentreY()), area.getX() + 6.0f, area.getRight() - 6.0f);

    auto drawBuffer = [&] (const juce::AudioBuffer<float>& buf, juce::Colour colour, float alpha)
    {
        const int totalSamples = buf.getNumSamples();
        const int w = static_cast<int> (area.getWidth()) - 12;
        if (totalSamples <= 0 || w <= 4)
            return;

        const float midY = area.getCentreY();
        const float halfH = area.getHeight() * 0.42f;
        const float* data = buf.getReadPointer (0);

        g.setColour (colour.withAlpha (alpha));
        const double samplesPerPixel = static_cast<double> (totalSamples) / static_cast<double> (w);

        for (int px = 0; px < w; ++px)
        {
            const int s0 = static_cast<int> (px * samplesPerPixel);
            const int s1 = std::min (totalSamples, std::max (s0 + 1, static_cast<int> ((px + 1) * samplesPerPixel)));
            float peak = 0.0f;
            for (int i = s0; i < s1; ++i)
                peak = std::max (peak, std::abs (data[i]));

            const float h = std::max (1.0f, peak * halfH);
            const float x = area.getX() + 6.0f + static_cast<float> (px);
            g.drawVerticalLine (static_cast<int> (x), midY - h, midY + h);
        }
    };

    if (isRecording)
    {
        g.setColour (DJ101LookAndFeel::kRecordRed.withAlpha (0.14f));
        g.fillRoundedRectangle (area, 8.0f);
        g.setColour (DJ101LookAndFeel::kRecordRed);
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        g.drawText ("REC  RECORDING VOCAL TAKE  (" + juce::String (recordingSeconds, 2) + " s)",
                    area, juce::Justification::centred);
    }
    else if (dry == nullptr && cloned == nullptr)
    {
        g.setColour (DJ101LookAndFeel::kSilverMuted);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::plain)));
        g.drawText ("Record a vocal punch-in or drop a WAV / MP3 file here",
                    area, juce::Justification::centred);
    }
    else
    {
        if (dry != nullptr)
            drawBuffer (*dry, DJ101LookAndFeel::kSilverMuted, cloned != nullptr ? 0.35f : 0.78f);
        if (tuned != nullptr && cloned == nullptr)
            drawBuffer (*tuned, DJ101LookAndFeel::kInTuneGreen, 0.72f);
        if (cloned != nullptr)
            drawBuffer (*cloned, DJ101LookAndFeel::kElectricBlue, 0.92f);

        // Draw punch-in fade-in / fade-out envelopes
        const int refLen = (cloned != nullptr) ? cloned->getNumSamples() : (dry != nullptr ? dry->getNumSamples() : 0);
        if (refLen > 0)
        {
            const float totalMs = static_cast<float> (refLen) * 1000.0f / static_cast<float> (sampleRate);
            const float fiFrac = juce::jlimit (0.0f, 0.35f, fadeInMs / std::max (1.0f, totalMs));
            const float foFrac = juce::jlimit (0.0f, 0.35f, fadeOutMs / std::max (1.0f, totalMs));

            const float leftX = area.getX() + 6.0f;
            const float rightX = area.getRight() - 6.0f;
            const float span = rightX - leftX;

            g.setColour (DJ101LookAndFeel::kChromeWhite.withAlpha (0.55f));
            g.drawLine (leftX, area.getBottom() - 6.0f, leftX + span * fiFrac, area.getY() + 6.0f, 1.2f);
            g.drawLine (rightX - span * foFrac, area.getY() + 6.0f, rightX, area.getBottom() - 6.0f, 1.2f);
        }

        // Legend pills
        g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        float lx = area.getX() + 10.0f;
        const float ly = area.getY() + 6.0f;
        if (dry != nullptr)
        {
            g.setColour (DJ101LookAndFeel::kSilverMuted);
            g.drawText ("DRY", static_cast<int> (lx), static_cast<int> (ly), 36, 14, juce::Justification::left);
            lx += 38.0f;
        }
        if (tuned != nullptr)
        {
            g.setColour (DJ101LookAndFeel::kInTuneGreen);
            g.drawText ("TUNED", static_cast<int> (lx), static_cast<int> (ly), 46, 14, juce::Justification::left);
            lx += 48.0f;
        }
        if (cloned != nullptr)
        {
            g.setColour (DJ101LookAndFeel::kElectricBlue);
            g.drawText ("CLONED", static_cast<int> (lx), static_cast<int> (ly), 56, 14, juce::Justification::left);
        }

        // Audition playhead
        if (playheadNorm >= 0.0f && playheadNorm <= 1.0f)
        {
            const float px = area.getX() + 6.0f + playheadNorm * (area.getWidth() - 12.0f);
            g.setColour (DJ101LookAndFeel::kChromeWhite);
            g.drawVerticalLine (static_cast<int> (px), area.getY() + 4.0f, area.getBottom() - 4.0f);
        }
    }

    g.setColour (dragOver ? DJ101LookAndFeel::kElectricBlue
                          : (isRecording ? DJ101LookAndFeel::kRecordRed : DJ101LookAndFeel::kBorderChrome));
    g.drawRoundedRectangle (area, 8.0f, dragOver || isRecording ? 2.0f : 1.2f);
}

bool WaveformViewComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".mp3") || f.endsWithIgnoreCase (".flac") || f.endsWithIgnoreCase (".aif"))
            return true;
    return false;
}

void WaveformViewComponent::fileDragEnter (const juce::StringArray&, int, int) { dragOver = true; repaint(); }
void WaveformViewComponent::fileDragExit (const juce::StringArray&)            { dragOver = false; repaint(); }

void WaveformViewComponent::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    if (! files.isEmpty())
    {
        juce::String err;
        processor.importAudioFile (juce::File (files[0]), err);
    }
    repaint();
}

// =============================================================================
// TrackTimelineComponent (Standalone Studio Song Timeline)
// =============================================================================

TrackTimelineComponent::TrackTimelineComponent (VocalClonerAudioProcessor& proc)
    : processor (proc)
{
}

juce::String TrackTimelineComponent::formatTime (double seconds)
{
    if (seconds < 0.0) seconds = 0.0;
    const int mins = static_cast<int> (seconds) / 60;
    const double rem = seconds - static_cast<double> (mins * 60);
    return juce::String::formatted ("%02d:%04.1f", mins, rem);
}

void TrackTimelineComponent::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (DJ101LookAndFeel::kBgObsidian);
    g.fillRoundedRectangle (area, 6.0f);

    const auto& deck = processor.getTrackDeck();
    const auto trackBuf = deck.getTrackBuffer();
    const int64_t trackLen = deck.getLengthInSamples();
    const double sr = std::max (1.0, deck.getSampleRate());

    if (trackBuf == nullptr || trackLen <= 0)
    {
        g.setColour (DJ101LookAndFeel::kSilverMuted);
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::plain)));
        g.drawText ("Standalone Studio: Click 'Load Track' or drop a beat / song WAV / MP3 here, then click anywhere to punch in",
                    area, juce::Justification::centred);
    }
    else
    {
        const int innerX = static_cast<int> (area.getX()) + 6;
        const int w = static_cast<int> (area.getWidth()) - 12;
        const float midY = area.getCentreY();
        const float halfH = area.getHeight() * 0.42f;
        const float* data = trackBuf->getReadPointer (0);

        // Draw backing track waveform
        if (w > 4)
        {
            g.setColour (DJ101LookAndFeel::kSilverMuted.withAlpha (0.55f));
            const double samplesPerPixel = static_cast<double> (trackLen) / static_cast<double> (w);
            for (int px = 0; px < w; ++px)
            {
                const int s0 = static_cast<int> (px * samplesPerPixel);
                const int s1 = std::min (static_cast<int> (trackLen), std::max (s0 + 1, static_cast<int> ((px + 1) * samplesPerPixel)));
                const int step = std::max (1, (s1 - s0) / 16);
                float peak = 0.0f;
                for (int i = s0; i < s1; i += step)
                    peak = std::max (peak, std::abs (data[i]));

                const float h = std::max (1.0f, peak * halfH);
                g.drawVerticalLine (innerX + px, midY - h, midY + h);
            }

            // Overlay punch-in clip regions on top of the song timeline
            const auto clips = processor.getClipEngine().getClipsSnapshot();
            for (const auto& c : clips)
            {
                const int clipLen = c.getLengthInSamples();
                if (clipLen <= 0)
                    continue;

                const float x0 = static_cast<float> (innerX) + static_cast<float> (c.startSampleInHost) / static_cast<float> (trackLen) * static_cast<float> (w);
                const float cw = std::max (4.0f, static_cast<float> (clipLen) / static_cast<float> (trackLen) * static_cast<float> (w));
                const juce::Rectangle<float> region (x0, area.getY() + 3.0f, cw, area.getHeight() - 6.0f);

                const auto col = (c.state == vocalcloner::ClipState::Ready)
                                     ? DJ101LookAndFeel::kElectricBlue
                                     : DJ101LookAndFeel::kWarnAmber;
                g.setColour (col.withAlpha (c.enabled ? 0.34f : 0.12f));
                g.fillRoundedRectangle (region, 3.0f);
                g.setColour (col.withAlpha (c.enabled ? 0.9f : 0.35f));
                g.drawRoundedRectangle (region, 3.0f, 1.0f);
            }

            // Playhead cursor
            const float normPos = juce::jlimit (0.0f, 1.0f,
                                                static_cast<float> (deck.getPlayheadSample()) / static_cast<float> (trackLen));
            const float phX = static_cast<float> (innerX) + normPos * static_cast<float> (w);
            g.setColour (processor.isRecording() ? DJ101LookAndFeel::kRecordRed : DJ101LookAndFeel::kChromeWhite);
            g.drawVerticalLine (static_cast<int> (phX), area.getY() + 2.0f, area.getBottom() - 2.0f);
        }

        // Track title + time readout overlay
        const juce::String info = deck.getTrackName() + "   |   "
                                  + formatTime (static_cast<double> (deck.getPlayheadSample()) / sr)
                                  + " / " + formatTime (static_cast<double> (trackLen) / sr);
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.setColour (DJ101LookAndFeel::kBgObsidian.withAlpha (0.72f));
        g.fillRoundedRectangle (area.getX() + 6.0f, area.getY() + 4.0f, 250.0f, 17.0f, 4.0f);
        g.setColour (DJ101LookAndFeel::kChromeWhite);
        g.drawText (info, static_cast<int> (area.getX()) + 12, static_cast<int> (area.getY()) + 4, 240, 17, juce::Justification::centredLeft, true);
    }

    g.setColour (dragOver ? DJ101LookAndFeel::kElectricBlue : DJ101LookAndFeel::kBorderChrome);
    g.drawRoundedRectangle (area, 6.0f, dragOver ? 2.0f : 1.0f);
}

void TrackTimelineComponent::scrubToMouseX (int mouseX)
{
    const int64_t len = processor.getTrackDeck().getLengthInSamples();
    if (len <= 0)
        return;

    const float frac = juce::jlimit (0.0f, 1.0f, static_cast<float> (mouseX - 6) / static_cast<float> (std::max (1, getWidth() - 12)));
    processor.getTrackDeck().setPlayheadSample (static_cast<int64_t> (std::llround (frac * static_cast<double> (len))));
    repaint();
}

void TrackTimelineComponent::mouseDown (const juce::MouseEvent& e) { scrubToMouseX (e.x); }
void TrackTimelineComponent::mouseDrag (const juce::MouseEvent& e) { scrubToMouseX (e.x); }

bool TrackTimelineComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".mp3") || f.endsWithIgnoreCase (".flac") || f.endsWithIgnoreCase (".aif"))
            return true;
    return false;
}

void TrackTimelineComponent::fileDragEnter (const juce::StringArray&, int, int) { dragOver = true; repaint(); }
void TrackTimelineComponent::fileDragExit (const juce::StringArray&)            { dragOver = false; repaint(); }

void TrackTimelineComponent::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    if (! files.isEmpty())
    {
        juce::String err;
        processor.loadBackingTrackFile (juce::File (files[0]), err);
    }
    repaint();
}

// =============================================================================
// ClipListModel
// =============================================================================

ClipListModel::ClipListModel (VocalClonerAudioProcessor& proc, std::function<void()> onRefresh)
    : processor (proc), refreshCallback (std::move (onRefresh))
{
}

void ClipListModel::setClips (std::vector<vocalcloner::VocalClip> newClips)
{
    clips = std::move (newClips);
}

void ClipListModel::paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int> (clips.size()))
        return;

    const auto& c = clips[static_cast<size_t> (rowNumber)];
    auto area = juce::Rectangle<int> (0, 0, width, height).reduced (3, 2);

    g.setColour (rowIsSelected ? DJ101LookAndFeel::kRoyalBlue.withAlpha (0.28f) : DJ101LookAndFeel::kPanelRaised);
    g.fillRoundedRectangle (area.toFloat(), 5.0f);
    if (rowIsSelected)
    {
        g.setColour (DJ101LookAndFeel::kElectricBlue);
        g.drawRoundedRectangle (area.toFloat(), 5.0f, 1.2f);
    }

    // Enable checkbox area [6..24]
    const juce::Rectangle<float> checkRect (static_cast<float> (area.getX() + 8),
                                            static_cast<float> (area.getCentreY() - 7), 14.0f, 14.0f);
    g.setColour (c.enabled ? DJ101LookAndFeel::kRoyalBlue : DJ101LookAndFeel::kBgObsidian);
    g.fillRoundedRectangle (checkRect, 3.0f);
    g.setColour (DJ101LookAndFeel::kChromeWhite.withAlpha (0.7f));
    g.drawRoundedRectangle (checkRect, 3.0f, 1.0f);
    if (c.enabled)
    {
        juce::Path tick;
        tick.startNewSubPath (checkRect.getX() + 3.0f, checkRect.getCentreY());
        tick.lineTo (checkRect.getCentreX() - 0.5f, checkRect.getBottom() - 3.5f);
        tick.lineTo (checkRect.getRight() - 3.0f, checkRect.getY() + 3.5f);
        g.setColour (DJ101LookAndFeel::kChromeWhite);
        g.strokePath (tick, juce::PathStrokeType (1.8f));
    }

    // Delete 'X' area [width-28..width-6]
    const juce::Rectangle<int> delRect (area.getRight() - 24, area.getY() + 4, 20, area.getHeight() - 8);
    g.setColour (DJ101LookAndFeel::kSilverMuted);
    g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    g.drawText ("X", delRect, juce::Justification::centred);

    // Status pill
    juce::Colour pillCol = DJ101LookAndFeel::kSilverMuted;
    juce::String pillText = "RECORDED";
    switch (c.state)
    {
        case vocalcloner::ClipState::Recorded:   pillCol = DJ101LookAndFeel::kSilverMuted;  pillText = "DRY"; break;
        case vocalcloner::ClipState::Converting: pillCol = DJ101LookAndFeel::kWarnAmber;    pillText = "CLONING"; break;
        case vocalcloner::ClipState::Ready:      pillCol = DJ101LookAndFeel::kInTuneGreen;  pillText = "CLONED"; break;
        case vocalcloner::ClipState::Failed:     pillCol = DJ101LookAndFeel::kRecordRed;    pillText = "ERROR"; break;
    }

    const juce::Rectangle<int> pillRect (delRect.getX() - 68, area.getCentreY() - 9, 64, 18);
    g.setColour (pillCol.withAlpha (0.18f));
    g.fillRoundedRectangle (pillRect.toFloat(), 4.0f);
    g.setColour (pillCol);
    g.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
    g.drawText (pillText, pillRect, juce::Justification::centred);

    // Clip title & details
    const double durSec = (c.sampleRate > 0.0) ? static_cast<double> (c.getLengthInSamples()) / c.sampleRate : 0.0;
    const double startSec = (c.sampleRate > 0.0) ? static_cast<double> (c.startSampleInHost) / c.sampleRate : 0.0;
    juce::String info = c.name + "  |  " + juce::String (durSec, 1) + "s @ " + juce::String (startSec, 2) + "s";
    if (c.pitchSummary.isNotEmpty())
        info += "  [" + c.pitchSummary + "]";

    g.setColour (c.enabled ? DJ101LookAndFeel::kChromeWhite : DJ101LookAndFeel::kSilverMuted);
    g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    g.drawText (info,
                area.getX() + 28, area.getY(),
                pillRect.getX() - (area.getX() + 32), area.getHeight(),
                juce::Justification::centredLeft, true);
}

void ClipListModel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (row < 0 || row >= static_cast<int> (clips.size()))
        return;

    const auto& c = clips[static_cast<size_t> (row)];
    if (e.x < 30)
    {
        processor.getClipEngine().setClipEnabled (c.id, ! c.enabled);
        if (refreshCallback) refreshCallback();
        return;
    }

    if (e.x > e.eventComponent->getWidth() - 32)
    {
        processor.getClipEngine().removeClip (c.id);
        if (processor.getSelectedClipId() == c.id)
            processor.setSelectedClipId (0);
        if (refreshCallback) refreshCallback();
        return;
    }

    processor.setSelectedClipId (c.id);
}

void ClipListModel::selectedRowsChanged (int lastRowSelected)
{
    if (lastRowSelected >= 0 && lastRowSelected < static_cast<int> (clips.size()))
        processor.setSelectedClipId (clips[static_cast<size_t> (lastRowSelected)].id);
}

// =============================================================================
// VocalClonerAudioProcessorEditor
// =============================================================================

VocalClonerAudioProcessorEditor::VocalClonerAudioProcessorEditor (VocalClonerAudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      trackTimelineView (p),
      waveformView (p)
{
    setLookAndFeel (&lookAndFeel);
    logoImage = juce::ImageCache::getFromMemory (VocalClonerData::dj101_logo_png, VocalClonerData::dj101_logo_pngSize);
    studioDeckVisible = audioProcessor.isStandaloneMode();

    // Header
    addAndMakeVisible (tunerView);
    configureRotaryKnob (dryWetSlider, dryWetLabel, "DRY / WET", "");
    configureRotaryKnob (outputGainSlider, outputGainLabel, "OUTPUT", " dB");
    addAndMakeVisible (bypassButton);

    studioDeckToggle.setClickingTogglesState (true);
    studioDeckToggle.setToggleState (studioDeckVisible, juce::dontSendNotification);
    studioDeckToggle.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    studioDeckToggle.setColour (juce::TextButton::buttonOnColourId, DJ101LookAndFeel::kRoyalBlue);
    studioDeckToggle.setTooltip ("Show or hide the Standalone Studio Track Deck (load beat/song, scrub, punch-in, export mix)");
    studioDeckToggle.onClick = [this]()
    {
        studioDeckVisible = studioDeckToggle.getToggleState();
        const int targetH = studioDeckVisible ? std::max (getHeight(), 810)
                                              : std::max (680, getHeight() - 130);
        setSize (getWidth(), targetH);
        updateStudioDeckVisibility();
    };
    addAndMakeVisible (studioDeckToggle);

    // Standalone Studio Track Deck
    addChildComponent (trackTimelineView);

    loadTrackButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kRoyalBlue.darker (0.15f));
    loadTrackButton.setTooltip ("Load a beat or vocal track (.wav, .mp3, .flac, .aif) onto the Studio Deck");
    loadTrackButton.onClick = [this]()
    {
        fileChooser = std::make_unique<juce::FileChooser> ("Load Backing Beat or Vocal Track", juce::File {}, "*.wav;*.mp3;*.flac;*.aif");
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f.existsAsFile())
                                      {
                                          juce::String err;
                                          audioProcessor.loadBackingTrackFile (f, err);
                                      }
                                  });
    };
    addChildComponent (loadTrackButton);

    playTrackButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    playTrackButton.setTooltip ("Play / Pause the loaded track (Spacebar)");
    playTrackButton.onClick = [this]()
    {
        auto& deck = audioProcessor.getTrackDeck();
        if (deck.isPlaying())
        {
            deck.pause();
        }
        else if (deck.hasTrack())
        {
            audioProcessor.getClipEngine().stopAudition();
            deck.play();
        }
    };
    addChildComponent (playTrackButton);

    stopTrackButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    stopTrackButton.setTooltip ("Stop playback and return to start of track");
    stopTrackButton.onClick = [this]()
    {
        if (audioProcessor.isRecording())
            audioProcessor.stopRecording();
        audioProcessor.getTrackDeck().stop();
    };
    addChildComponent (stopTrackButton);

    deckModeBox.addItem ("Mix Over Beat", 1);
    deckModeBox.addItem ("Replace Track", 2);
    deckModeBox.setSelectedId (audioProcessor.getTrackDeck().isReplaceMode() ? 2 : 1, juce::dontSendNotification);
    deckModeBox.setTooltip ("Mix Over Beat layers cloned punch-ins over your beat; Replace Track crossfades the track out during punch-ins");
    deckModeBox.onChange = [this]()
    {
        audioProcessor.getTrackDeck().setReplaceMode (deckModeBox.getSelectedId() == 2);
    };
    addChildComponent (deckModeBox);

    trackVolLabel.setText ("Track Vol", juce::dontSendNotification);
    trackVolLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    trackVolLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
    addChildComponent (trackVolLabel);

    trackVolSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    trackVolSlider.setRange (0.0, 1.25, 0.01);
    trackVolSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
    trackVolSlider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    trackVolSlider.setValue (audioProcessor.getTrackDeck().getTrackGain(), juce::dontSendNotification);
    trackVolSlider.updateText();
    trackVolSlider.onValueChange = [this]()
    {
        audioProcessor.getTrackDeck().setTrackGain (static_cast<float> (trackVolSlider.getValue()));
    };
    addChildComponent (trackVolSlider);

    quickTrainVoiceButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kInTuneGreen.darker (0.45f));
    quickTrainVoiceButton.setTooltip ("Select 1 or many dry vocal training tracks (10-15 min) and train a 101 Model voice");
    quickTrainVoiceButton.onClick = [this]() { launchUploadOrTrainDialog(); };
    addChildComponent (quickTrainVoiceButton);

    exportMixButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    exportMixButton.setTooltip ("Export the loaded track + all enabled cloned punch-ins as a 24-bit WAV mixdown");
    exportMixButton.onClick = [this]()
    {
        fileChooser = std::make_unique<juce::FileChooser> (
            "Export Studio Mixdown WAV",
            juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("dj101_studio_mixdown.wav"),
            "*.wav");
        fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f != juce::File {})
                                      {
                                          juce::String err;
                                          audioProcessor.exportMixdownToWav (f, err);
                                      }
                                  });
    };
    addChildComponent (exportMixButton);

    // Left column: Waveform & punch-in transport
    addAndMakeVisible (waveformView);

    recordButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kRecordRed.darker (0.2f));
    recordButton.onClick = [this]()
    {
        if (audioProcessor.isRecording() || audioProcessor.isArmedWaitingForDaw())
            audioProcessor.stopRecording();
        else
            audioProcessor.startRecordingOrArm (autoPunchToggle.getToggleState());
    };
    addAndMakeVisible (recordButton);

    stopRecButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    stopRecButton.onClick = [this]()
    {
        audioProcessor.stopRecording();
        audioProcessor.getClipEngine().stopAudition();
        audioProcessor.getTrackDeck().pause();
    };
    addAndMakeVisible (stopRecButton);

    autoPunchToggle.setToggleState (! audioProcessor.isStandaloneMode(), juce::dontSendNotification);
    addAndMakeVisible (autoPunchToggle);

    loadWavButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    loadWavButton.onClick = [this]()
    {
        fileChooser = std::make_unique<juce::FileChooser> ("Select Vocal Audio File", juce::File {}, "*.wav;*.mp3;*.flac;*.aif");
        fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f.existsAsFile())
                                      {
                                          juce::String err;
                                          audioProcessor.importAudioFile (f, err);
                                      }
                                  });
    };
    addAndMakeVisible (loadWavButton);

    exportWavButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    exportWavButton.onClick = [this]()
    {
        const int clipId = audioProcessor.getSelectedClipId();
        if (clipId <= 0)
            return;

        const auto src = static_cast<vocalcloner::AuditionSource> (std::max (0, auditionSourceBox.getSelectedItemIndex()));
        fileChooser = std::make_unique<juce::FileChooser> ("Export Vocal Clip as WAV", juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("dj101_cloned_vocal.wav"), "*.wav");
        fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, clipId, src] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f != juce::File {})
                                      {
                                          juce::String err;
                                          audioProcessor.exportClipToWav (clipId, src, f, err);
                                      }
                                  });
    };
    addAndMakeVisible (exportWavButton);

    convertButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kRoyalBlue);
    convertButton.onClick = [this]()
    {
        if (audioProcessor.isBusy())
        {
            audioProcessor.cancelActiveJob();
            return;
        }
        if (audioProcessor.getCurrentProvider() == vocalcloner::ProviderType::CustomHttp
            && ! audioProcessor.isAccountSignedIn()
            && audioProcessor.getActiveApiKey().isEmpty())
        {
            launchAccountAuthDialog();
            return;
        }
        audioProcessor.convertClipAsync (audioProcessor.getSelectedClipId());
    };
    addAndMakeVisible (convertButton);

    auditionButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    auditionButton.onClick = [this]()
    {
        if (audioProcessor.getClipEngine().isAuditionPlaying())
        {
            audioProcessor.getClipEngine().stopAudition();
        }
        else
        {
            const auto src = static_cast<vocalcloner::AuditionSource> (std::max (0, auditionSourceBox.getSelectedItemIndex()));
            audioProcessor.getClipEngine().startAudition (audioProcessor.getSelectedClipId(), src);
        }
    };
    addAndMakeVisible (auditionButton);

    auditionSourceBox.addItem ("Cloned Vocal", 1);
    auditionSourceBox.addItem ("Tuned Dry", 2);
    auditionSourceBox.addItem ("Original Dry", 3);
    auditionSourceBox.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (auditionSourceBox);

    punchFadeSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    punchFadeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 20);
    punchFadeSlider.setTextValueSuffix (" ms");
    punchFadeSlider.onValueChange = [this]()
    {
        const float ms = static_cast<float> (punchFadeSlider.getValue());
        const int id = audioProcessor.getSelectedClipId();
        if (id > 0)
            audioProcessor.getClipEngine().setClipFadeMs (id, ms, ms);
    };
    addAndMakeVisible (punchFadeSlider);

    punchFadeLabel.setText ("Punch Fade", juce::dontSendNotification);
    punchFadeLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    punchFadeLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
    addAndMakeVisible (punchFadeLabel);

    clearClipsButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    clearClipsButton.onClick = [this]()
    {
        audioProcessor.getClipEngine().clearAllClips();
        audioProcessor.setSelectedClipId (0);
        syncFromProcessor();
    };
    addAndMakeVisible (clearClipsButton);

    clipListModel = std::make_unique<ClipListModel> (audioProcessor, [this]() { syncFromProcessor(); });
    clipListBox.setModel (clipListModel.get());
    clipListBox.setRowHeight (30);
    clipListBox.setOutlineThickness (1);
    addAndMakeVisible (clipListBox);

    // Right Column Card 1: Optional Pitch Correction
    addAndMakeVisible (pitchEnabledToggle);
    addAndMakeVisible (pitchLiveToggle);

    keyLabel.setText ("Key", juce::dontSendNotification);
    keyLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    keyLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
    addAndMakeVisible (keyLabel);

    scaleLabel.setText ("Scale", juce::dontSendNotification);
    scaleLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    scaleLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
    addAndMakeVisible (scaleLabel);

    keyBox.addItemList (vocalcloner::PitchCorrector::getKeyNames(), 1);
    addAndMakeVisible (keyBox);

    scaleBox.addItemList (vocalcloner::PitchCorrector::getScaleNames(), 1);
    addAndMakeVisible (scaleBox);

    configureRotaryKnob (pitchStrengthSlider, pitchStrengthLabel, "STRENGTH", "");
    configureRotaryKnob (pitchRetuneSlider, pitchRetuneLabel, "RETUNE", " ms");

    previewPitchButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    previewPitchButton.onClick = [this]() { audioProcessor.previewPitchCorrectionAsync (audioProcessor.getSelectedClipId()); };
    addAndMakeVisible (previewPitchButton);

    pitchSummaryLabel.setText ("Tunes off-key notes with TD-PSOLA before upload.", juce::dontSendNotification);
    pitchSummaryLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::plain)));
    pitchSummaryLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
    addAndMakeVisible (pitchSummaryLabel);

    // Right Column Card 2: 101 Model Voice Engine
    auto setupFieldLabel = [this] (juce::Label& lbl, const juce::String& txt)
    {
        lbl.setText (txt, juce::dontSendNotification);
        lbl.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        lbl.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
        addAndMakeVisible (lbl);
    };

    setupFieldLabel (accountLabel, "Account");
    setupFieldLabel (voiceModelLabel, "Voice Model");
    setupFieldLabel (manualVoiceIdLabel, "Voice ID");

    accountStatusLabel.setText ("Not signed in (invite code required)", juce::dontSendNotification);
    accountStatusLabel.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    accountStatusLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kChromeWhite);
    addAndMakeVisible (accountStatusLabel);

    accountActionButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kRoyalBlue);
    accountActionButton.setTooltip ("Sign in or create a DJ 101 beta account with your invite code");
    accountActionButton.onClick = [this]()
    {
        if (audioProcessor.isAccountSignedIn())
            audioProcessor.logoutAccountAsync();
        else
            launchAccountAuthDialog();
    };
    addAndMakeVisible (accountActionButton);

    refreshVoicesButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kRoyalBlue.darker (0.2f));
    refreshVoicesButton.onClick = [this]()
    {
        if (! audioProcessor.isAccountSignedIn() && audioProcessor.getActiveApiKey().isEmpty())
        {
            launchAccountAuthDialog();
            return;
        }
        audioProcessor.refreshAccountAsync();
        audioProcessor.refreshVoicesAsync();
    };
    addAndMakeVisible (refreshVoicesButton);

    uploadVoiceButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kInTuneGreen.darker (0.45f));
    uploadVoiceButton.setTooltip ("Select 1 or many dry vocal stems (.wav/.mp3/.flac) to train a 101 Model voice");
    uploadVoiceButton.onClick = [this]() { launchUploadOrTrainDialog(); };
    addAndMakeVisible (uploadVoiceButton);

    voiceModelBox.setTextWhenNothingSelected ("Click Refresh Voices or train a 101 Model...");
    voiceModelBox.onChange = [this]()
    {
        if (updatingVoiceCombo)
            return;
        const int idx = voiceModelBox.getSelectedItemIndex();
        const auto& voices = audioProcessor.getAvailableVoices();
        if (idx >= 0 && idx < static_cast<int> (voices.size()))
        {
            const auto& v = voices[static_cast<size_t> (idx)];
            manualVoiceIdEditor.setText (v.id, juce::dontSendNotification);
            audioProcessor.setSelectedVoice (v.id, v.name);
        }
    };
    addAndMakeVisible (voiceModelBox);

    manualVoiceIdEditor.setTextToShowWhenEmpty ("e.g. voice_id or select above", DJ101LookAndFeel::kSilverMuted.withAlpha (0.5f));
    manualVoiceIdEditor.onFocusLost = [this]() { audioProcessor.setSelectedVoice (manualVoiceIdEditor.getText(), manualVoiceIdEditor.getText()); };
    manualVoiceIdEditor.onReturnKey = [this]() { audioProcessor.setSelectedVoice (manualVoiceIdEditor.getText(), manualVoiceIdEditor.getText()); };
    addAndMakeVisible (manualVoiceIdEditor);

    configureRotaryKnob (pitchShiftSlider, pitchShiftLabel, "PITCH SHIFT", " st");
    configureRotaryKnob (convStrengthSlider, convStrengthLabel, "STRENGTH", "");

    addAndMakeVisible (removeNoiseToggle);

    // Footer status
    statusLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    statusLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kChromeWhite);
    addAndMakeVisible (statusLabel);

    // Bind APVTS attachments
    using P = VocalClonerAudioProcessor::ParamIDs;
    dryWetAttach       = std::make_unique<SliderAttach> (audioProcessor.apvts, P::dryWet, dryWetSlider);
    outputGainAttach   = std::make_unique<SliderAttach> (audioProcessor.apvts, P::outputGain, outputGainSlider);
    punchFadeAttach    = std::make_unique<SliderAttach> (audioProcessor.apvts, P::punchFadeMs, punchFadeSlider);
    bypassAttach       = std::make_unique<ButtonAttach> (audioProcessor.apvts, P::bypassClips, bypassButton);

    pitchEnabledAttach  = std::make_unique<ButtonAttach> (audioProcessor.apvts, P::pitchEnabled, pitchEnabledToggle);
    pitchLiveAttach     = std::make_unique<ButtonAttach> (audioProcessor.apvts, P::pitchLive, pitchLiveToggle);
    keyAttach           = std::make_unique<ComboAttach>  (audioProcessor.apvts, P::pitchKey, keyBox);
    scaleAttach         = std::make_unique<ComboAttach>  (audioProcessor.apvts, P::pitchScale, scaleBox);
    pitchStrengthAttach = std::make_unique<SliderAttach> (audioProcessor.apvts, P::pitchStrength, pitchStrengthSlider);
    pitchRetuneAttach   = std::make_unique<SliderAttach> (audioProcessor.apvts, P::pitchRetuneMs, pitchRetuneSlider);

    pitchShiftAttach   = std::make_unique<SliderAttach> (audioProcessor.apvts, P::pitchShift, pitchShiftSlider);
    convStrengthAttach = std::make_unique<SliderAttach> (audioProcessor.apvts, P::conversionStrength, convStrengthSlider);
    removeNoiseAttach  = std::make_unique<ButtonAttach> (audioProcessor.apvts, P::removeNoise, removeNoiseToggle);

    audioProcessor.onStateChanged = [this]() { syncFromProcessor(); };

    syncFromProcessor();

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (860, 600, 1440, 1020);
    setSize (studioDeckVisible ? 1000 : 980, studioDeckVisible ? 810 : 680);
    updateStudioDeckVisibility();

    startTimerHz (30);
}

VocalClonerAudioProcessorEditor::~VocalClonerAudioProcessorEditor()
{
    stopTimer();
    audioProcessor.onStateChanged = nullptr;
    setLookAndFeel (nullptr);
}

void VocalClonerAudioProcessorEditor::launchAccountAuthDialog()
{
    auto* aw = new juce::AlertWindow (
        "DJ 101 Account",
        "Sign in with your DJ 101 account, or enter your beta Invite Code and click 'Create Account'.",
        juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("email", audioProcessor.getUserConfig().dj101AccountEmail, "Email:");
    aw->addTextEditor ("password", "", "Password (min 8 chars):", true);
    aw->addTextEditor ("invite", "", "Invite Code (new accounts only):");
    aw->addButton ("Sign In", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Create Account", 2);
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int r)
    {
        std::unique_ptr<juce::AlertWindow> owned (aw);
        if (r == 1)
        {
            const auto email = owned->getTextEditorContents ("email").trim();
            const auto pass = owned->getTextEditorContents ("password");
            audioProcessor.loginAccountAsync (email, pass);
        }
        else if (r == 2)
        {
            const auto email = owned->getTextEditorContents ("email").trim();
            const auto pass = owned->getTextEditorContents ("password");
            const auto invite = owned->getTextEditorContents ("invite").trim();
            audioProcessor.registerAccountAsync (email, pass, invite);
        }
    }));
}

void VocalClonerAudioProcessorEditor::launchUploadOrTrainDialog()
{
    if (! audioProcessor.isAccountSignedIn() && audioProcessor.getActiveApiKey().isEmpty())
    {
        launchAccountAuthDialog();
        return;
    }

    fileChooser = std::make_unique<juce::FileChooser> (
        "Select Vocal Stems (select multiple for 10-15 min) or 101 Model (.pth / .index / .zip)",
        juce::File {},
        "*.wav;*.mp3;*.flac;*.pth;*.index;*.zip");

    fileChooser->launchAsync (juce::FileBrowserComponent::openMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this] (const juce::FileChooser& fc)
                              {
                                  const auto results = fc.getResults();
                                  if (results.isEmpty())
                                      return;

                                  bool hasModelPth = false;
                                  const bool singleZip = (results.size() == 1 && results[0].getFileExtension().equalsIgnoreCase (".zip"));
                                  int64_t totalBytes = 0;
                                  for (const auto& f : results)
                                  {
                                      totalBytes += f.getSize();
                                      if (f.getFileExtension().equalsIgnoreCase (".pth"))
                                          hasModelPth = true;
                                  }

                                  const auto defaultName = results[0].getFileNameWithoutExtension();

                                  if (hasModelPth)
                                  {
                                      audioProcessor.uploadOrTrainCustomVoiceAsync (defaultName, results, 200, true);
                                      return;
                                  }

                                  const double totalMb = static_cast<double> (totalBytes) / (1024.0 * 1024.0);
                                  const juce::String desc = singleZip
                                      ? ("Upload \"" + results[0].getFileName() + "\" (" + juce::String (totalMb, 1)
                                         + " MB). Model ZIPs install instantly; vocal stem ZIPs train a new 101 Model voice.")
                                      : ("Selected " + juce::String (results.size()) + " vocal sample(s) ("
                                         + juce::String (totalMb, 1) + " MB total). Tip: aim for 10-15 min of dry vocals across takes.\n"
                                         "Use 'Add Stems Only' to upload more batches under the same Voice Name, then 'Start Training' on the final batch.");

                                  auto* aw = new juce::AlertWindow (
                                      "Upload / Train 101 Model Voice",
                                      desc,
                                      juce::MessageBoxIconType::NoIcon);
                                  aw->addTextEditor ("voiceName", defaultName, "Voice Name:");
                                  aw->addTextEditor ("epochs", "200", "Epochs (20-600):");
                                  aw->addButton ("Start Training", 1, juce::KeyPress (juce::KeyPress::returnKey));
                                  if (! singleZip)
                                      aw->addButton ("Add Stems Only", 2);
                                  aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

                                  aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw, results, defaultName] (int r)
                                  {
                                      std::unique_ptr<juce::AlertWindow> owned (aw);
                                      if (r == 1 || r == 2)
                                      {
                                          const auto name = owned->getTextEditorContents ("voiceName").trim();
                                          const int epochs = juce::jlimit (20, 600, owned->getTextEditorContents ("epochs").getIntValue());
                                          audioProcessor.uploadOrTrainCustomVoiceAsync (name.isNotEmpty() ? name : defaultName,
                                                                                        results,
                                                                                        epochs > 0 ? epochs : 200,
                                                                                        r == 1);
                                      }
                                  }));
                              });
}

void VocalClonerAudioProcessorEditor::updateStudioDeckVisibility()
{
    trackTimelineView.setVisible (studioDeckVisible);
    loadTrackButton.setVisible (studioDeckVisible);
    playTrackButton.setVisible (studioDeckVisible);
    stopTrackButton.setVisible (studioDeckVisible);
    deckModeBox.setVisible (studioDeckVisible);
    trackVolLabel.setVisible (studioDeckVisible);
    trackVolSlider.setVisible (studioDeckVisible);
    quickTrainVoiceButton.setVisible (studioDeckVisible);
    exportMixButton.setVisible (studioDeckVisible);
    resized();
    repaint();
}

bool VocalClonerAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
            return false;

        auto& deck = audioProcessor.getTrackDeck();
        if (deck.hasTrack())
        {
            if (deck.isPlaying())
                deck.pause();
            else
            {
                audioProcessor.getClipEngine().stopAudition();
                deck.play();
            }
            return true;
        }
    }
    return false;
}

void VocalClonerAudioProcessorEditor::configureRotaryKnob (juce::Slider& slider,
                                                           juce::Label& label,
                                                           const juce::String& text,
                                                           const juce::String& suffix)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 16);
    if (suffix.isNotEmpty())
        slider.setTextValueSuffix (suffix);
    addAndMakeVisible (slider);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
    label.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
    addAndMakeVisible (label);
}

void VocalClonerAudioProcessorEditor::syncFromProcessor()
{
    // Update DJ 101 Account status row
    if (audioProcessor.isAccountSignedIn())
    {
        const auto& sess = audioProcessor.getAccountSession();
        juce::String summary = sess.email;
        if (sess.maxTrains > 0 || sess.maxConversions > 0)
        {
            summary += "  |  " + juce::String (sess.trainsUsed) + "/" + juce::String (sess.maxTrains) + " trains"
                       + "  |  " + juce::String (sess.conversionsUsed) + "/" + juce::String (sess.maxConversions) + " clones";
        }
        accountStatusLabel.setText (summary, juce::dontSendNotification);
        accountStatusLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kInTuneGreen);
        accountActionButton.setButtonText ("Sign Out");
        accountActionButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kPanelRaised);
    }
    else
    {
        accountStatusLabel.setText ("Not signed in (invite code required)", juce::dontSendNotification);
        accountStatusLabel.setColour (juce::Label::textColourId, DJ101LookAndFeel::kSilverMuted);
        accountActionButton.setButtonText ("Sign In / Join");
        accountActionButton.setColour (juce::TextButton::buttonColourId, DJ101LookAndFeel::kRoyalBlue);
    }

    // Update clip list
    auto clips = audioProcessor.getClipEngine().getClipsSnapshot();
    clipListModel->setClips (clips);
    clipListBox.updateContent();

    const int selId = audioProcessor.getSelectedClipId();
    int selRow = -1;
    for (int i = 0; i < static_cast<int> (clips.size()); ++i)
        if (clips[static_cast<size_t> (i)].id == selId)
            selRow = i;
    if (selRow >= 0)
        clipListBox.selectRow (selRow, false, true);

    // Update voice list combo
    updatingVoiceCombo = true;
    voiceModelBox.clear (juce::dontSendNotification);
    const auto& voices = audioProcessor.getAvailableVoices();
    int selectedVoiceIdx = -1;
    for (int i = 0; i < static_cast<int> (voices.size()); ++i)
    {
        const auto& v = voices[static_cast<size_t> (i)];
        const juce::String label = v.isCustomClone ? ("[My Voice] " + v.name) : v.name;
        voiceModelBox.addItem (label, i + 1);
        if (v.id == audioProcessor.getSelectedVoiceId())
            selectedVoiceIdx = i;
    }
    if (selectedVoiceIdx >= 0)
        voiceModelBox.setSelectedItemIndex (selectedVoiceIdx, juce::dontSendNotification);
    updatingVoiceCombo = false;

    if (! manualVoiceIdEditor.hasKeyboardFocus (false))
        manualVoiceIdEditor.setText (audioProcessor.getSelectedVoiceId(), juce::dontSendNotification);

    // Update buttons & status
    const bool busy = audioProcessor.isBusy();
    convertButton.setButtonText (busy ? "CANCEL" : "CLONE VOCAL");
    convertButton.setColour (juce::TextButton::buttonColourId,
                             busy ? DJ101LookAndFeel::kWarnAmber.darker (0.3f) : DJ101LookAndFeel::kRoyalBlue);

    const bool rec = audioProcessor.isRecording();
    const bool armed = audioProcessor.isArmedWaitingForDaw();
    recordButton.setButtonText (rec ? "RECORDING..." : (armed ? "ARMED (WAIT DAW)" : "REC / PUNCH"));

    if (const auto* clip = audioProcessor.getClipEngine().findClip (selId))
    {
        if (clip->pitchSummary.isNotEmpty())
            pitchSummaryLabel.setText (clip->pitchSummary, juce::dontSendNotification);
    }

    statusLabel.setText (audioProcessor.getGlobalStatusText(), juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId,
                           audioProcessor.isGlobalStatusError() ? DJ101LookAndFeel::kRecordRed
                                                                : DJ101LookAndFeel::kChromeWhite);
    repaint();
}

void VocalClonerAudioProcessorEditor::timerCallback()
{
    const bool pitchOn = audioProcessor.apvts.getRawParameterValue (VocalClonerAudioProcessor::ParamIDs::pitchEnabled)->load() > 0.5f;
    tunerView.updateTelemetry (audioProcessor.getLiveTelemetry(), pitchOn);

    const bool rec = audioProcessor.isRecording();
    const bool aud = audioProcessor.getClipEngine().isAuditionPlaying();
    const bool busy = audioProcessor.isBusy();
    const bool trackPlaying = audioProcessor.getTrackDeck().isPlaying();

    // Spin the DJ 101 vinyl emblem smoothly while active
    if (rec || aud || busy || trackPlaying)
    {
        vinylAngleRadians += busy ? 0.09f : 0.045f;
        if (vinylAngleRadians > juce::MathConstants<float>::twoPi)
            vinylAngleRadians -= juce::MathConstants<float>::twoPi;
        repaint (10, 8, 96, 84);
    }

    auditionButton.setButtonText (aud ? "Stop Audition" : "Audition");

    if (studioDeckVisible)
    {
        playTrackButton.setButtonText (trackPlaying ? "Pause" : "Play");
        playTrackButton.setColour (juce::TextButton::buttonColourId,
                                   trackPlaying ? DJ101LookAndFeel::kElectricBlue : DJ101LookAndFeel::kPanelRaised);
        trackTimelineView.repaint();
    }

    const auto* clip = audioProcessor.getClipEngine().findClip (audioProcessor.getSelectedClipId());
    float playheadNorm = -1.0f;
    if (aud && clip != nullptr && clip->getLengthInSamples() > 0)
        playheadNorm = static_cast<float> (audioProcessor.getClipEngine().getAuditionPositionSamples())
                       / static_cast<float> (clip->getLengthInSamples());

    const double sr = audioProcessor.getHostSampleRate();
    const double recSecs = static_cast<double> (audioProcessor.getClipEngine().getRecordingLengthSamples()) / std::max (1.0, sr);

    waveformView.setDisplayData (clip != nullptr ? clip->rawAudio : nullptr,
                                 clip != nullptr ? clip->tunedAudio : nullptr,
                                 clip != nullptr ? clip->convertedAudio : nullptr,
                                 clip != nullptr ? clip->fadeInMs : 25.0f,
                                 clip != nullptr ? clip->fadeOutMs : 25.0f,
                                 sr,
                                 rec,
                                 recSecs,
                                 playheadNorm);
}

void VocalClonerAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    // Obsidian vinyl chassis gradient
    juce::ColourGradient bgGrad (juce::Colour (0xff0b0f1b), 0.0f, 0.0f,
                                 DJ101LookAndFeel::kBgObsidian, bounds.getWidth(), bounds.getHeight(), false);
    g.setGradientFill (bgGrad);
    g.fillRect (bounds);

    // Header band with subtle electric royal blue vinyl glow
    const auto headerArea = bounds.withHeight (96.0f);
    juce::ColourGradient headerGlow (DJ101LookAndFeel::kRoyalBlue.withAlpha (0.28f), 70.0f, 48.0f,
                                     juce::Colours::transparentBlack, 480.0f, 96.0f, true);
    g.setGradientFill (headerGlow);
    g.fillRect (headerArea);

    // Decorative vinyl groove arcs in header background
    g.setColour (DJ101LookAndFeel::kElectricBlue.withAlpha (0.12f));
    for (float r = 46.0f; r <= 118.0f; r += 12.0f)
        g.drawEllipse (54.0f - r, 48.0f - r, r * 2.0f, r * 2.0f, 1.0f);

    // Draw embedded DJ 101 circular vinyl logo at full 100% opacity (spins during capture/clone/audition)
    if (logoImage.isValid())
    {
        const juce::Rectangle<float> logoRect (12.0f, 8.0f, 82.0f, 82.0f);
        g.setColour (DJ101LookAndFeel::kElectricBlue.withAlpha (0.35f));
        g.drawEllipse (logoRect.expanded (1.5f), 1.5f);

        g.saveState();
        g.setOpacity (1.0f);
        g.addTransform (juce::AffineTransform::rotation (vinylAngleRadians, logoRect.getCentreX(), logoRect.getCentreY()));
        g.drawImage (logoImage, logoRect, juce::RectanglePlacement::centred);
        g.restoreState();
    }

    // DJ 101 brand typography
    g.setColour (DJ101LookAndFeel::kChromeWhite);
    g.setFont (juce::Font (juce::FontOptions (23.0f, juce::Font::bold)));
    g.drawText ("DJ 101  VOCAL CLONER", 106, 18, 300, 30, juce::Justification::centredLeft);

    g.setColour (DJ101LookAndFeel::kElectricBlue.brighter (0.28f));
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("SINGING VOICE CLONING  |  PUNCH-IN  |  AUTO-PITCH", 106, 48, 340, 18, juce::Justification::centredLeft);

    g.setColour (DJ101LookAndFeel::kSilverMuted);
    g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::plain)));
    g.drawText ("Powered by 101 Model  |  Standalone Studio & DAW Plugin", 106, 66, 340, 16, juce::Justification::centredLeft);

    // Header bottom chrome divider
    g.setColour (DJ101LookAndFeel::kRoyalBlue.withAlpha (0.65f));
    g.drawHorizontalLine (96, 12.0f, bounds.getWidth() - 12.0f);

    // Draw section cards
    const int margin = 14;
    const int deckTop = 106;
    const int deckH = 124;
    const int bodyTop = studioDeckVisible ? (deckTop + deckH + 10) : deckTop;
    const int footerH = 30;
    const int bodyH = getHeight() - bodyTop - footerH - margin;
    const int leftW = static_cast<int> ((getWidth() - margin * 3) * 0.54f);
    const int rightX = margin * 2 + leftW;
    const int rightW = getWidth() - rightX - margin;

    auto drawCard = [&] (juce::Rectangle<int> rect, const juce::String& title, juce::Colour accent)
    {
        g.setColour (DJ101LookAndFeel::kPanelDark);
        g.fillRoundedRectangle (rect.toFloat(), 9.0f);
        g.setColour (DJ101LookAndFeel::kBorderChrome);
        g.drawRoundedRectangle (rect.toFloat(), 9.0f, 1.1f);

        // Top accent bar
        g.setColour (accent);
        g.fillRoundedRectangle (static_cast<float> (rect.getX() + 12),
                                static_cast<float> (rect.getY() + 10),
                                3.5f, 14.0f, 2.0f);

        g.setColour (DJ101LookAndFeel::kChromeWhite);
        g.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        g.drawText (title, rect.getX() + 22, rect.getY() + 8, rect.getWidth() - 32, 18, juce::Justification::centredLeft);
    };

    if (studioDeckVisible)
    {
        drawCard ({ margin, deckTop, getWidth() - margin * 2, deckH },
                  "STUDIO TRACK DECK  (LOAD BEAT OR VOCAL TRACK  |  CLICK TO SCRUB  |  OVERDUB PUNCH-IN)",
                  DJ101LookAndFeel::kElectricBlue);
    }

    drawCard ({ margin, bodyTop, leftW, bodyH }, "CAPTURE & PUNCH-IN TIMELINE", DJ101LookAndFeel::kElectricBlue);

    const int pitchCardH = static_cast<int> (bodyH * 0.41f);
    drawCard ({ rightX, bodyTop, rightW, pitchCardH }, "OPTIONAL PITCH CORRECTION (PRE-UPLOAD & LIVE)", DJ101LookAndFeel::kInTuneGreen);
    drawCard ({ rightX, bodyTop + pitchCardH + 10, rightW, bodyH - pitchCardH - 10 }, "101 MODEL VOICE ENGINE", DJ101LookAndFeel::kRoyalBlue);

    // Footer bar background
    const juce::Rectangle<float> footerRect (static_cast<float> (margin),
                                             static_cast<float> (getHeight() - footerH - 4),
                                             static_cast<float> (getWidth() - margin * 2),
                                             static_cast<float> (footerH));
    g.setColour (DJ101LookAndFeel::kPanelDark);
    g.fillRoundedRectangle (footerRect, 6.0f);
    g.setColour (DJ101LookAndFeel::kBorderChrome);
    g.drawRoundedRectangle (footerRect, 6.0f, 1.0f);
}

void VocalClonerAudioProcessorEditor::resized()
{
    const int margin = 14;
    const int w = getWidth();
    const int h = getHeight();

    // Header right controls
    const int knobW = 72;
    bypassButton.setBounds (w - margin - 88, 20, 88, 26);
    studioDeckToggle.setBounds (w - margin - 88, 52, 88, 26);
    outputGainLabel.setBounds (w - margin - 94 - knobW, 8, knobW, 14);
    outputGainSlider.setBounds (w - margin - 94 - knobW, 20, knobW, 70);
    dryWetLabel.setBounds (w - margin - 94 - knobW * 2 - 6, 8, knobW, 14);
    dryWetSlider.setBounds (w - margin - 94 - knobW * 2 - 6, 20, knobW, 70);

    const int tunerRight = dryWetSlider.getX() - 14;
    const int tunerW = std::min (216, std::max (144, tunerRight - 435));
    tunerView.setBounds (tunerRight - tunerW, 16, tunerW, 64);

    // Standalone Studio Track Deck layout
    const int deckTop = 106;
    const int deckH = 124;
    if (studioDeckVisible)
    {
        auto deckInner = juce::Rectangle<int> (margin, deckTop, w - margin * 2, deckH).reduced (12, 8);
        deckInner.removeFromTop (22);

        auto deckRow = deckInner.removeFromTop (26);
        loadTrackButton.setBounds (deckRow.removeFromLeft (90));
        deckRow.removeFromLeft (6);
        playTrackButton.setBounds (deckRow.removeFromLeft (60));
        deckRow.removeFromLeft (6);
        stopTrackButton.setBounds (deckRow.removeFromLeft (54));
        deckRow.removeFromLeft (8);
        deckModeBox.setBounds (deckRow.removeFromLeft (132));
        deckRow.removeFromLeft (10);

        exportMixButton.setBounds (deckRow.removeFromRight (116));
        deckRow.removeFromRight (6);
        quickTrainVoiceButton.setBounds (deckRow.removeFromRight (122));
        deckRow.removeFromRight (10);

        trackVolLabel.setBounds (deckRow.removeFromLeft (60));
        const int volW = std::min (150, std::max (70, deckRow.getWidth()));
        trackVolSlider.setBounds (deckRow.removeFromLeft (volW));

        deckInner.removeFromTop (6);
        trackTimelineView.setBounds (deckInner);
    }

    // Body layout
    const int bodyTop = studioDeckVisible ? (deckTop + deckH + 10) : deckTop;
    const int footerH = 30;
    const int bodyH = h - bodyTop - footerH - margin;
    const int leftW = static_cast<int> ((w - margin * 3) * 0.54f);
    const int rightX = margin * 2 + leftW;
    const int rightW = w - rightX - margin;

    // --- Left Card: Capture & Punch-in Clips ---
    auto leftInner = juce::Rectangle<int> (margin, bodyTop, leftW, bodyH).reduced (12, 12);
    leftInner.removeFromTop (22);

    waveformView.setBounds (leftInner.removeFromTop (136));
    leftInner.removeFromTop (8);

    // Row 1: Rec / Stop / Auto-Punch / Clone CTA
    auto row1 = leftInner.removeFromTop (32);
    recordButton.setBounds (row1.removeFromLeft (114));
    row1.removeFromLeft (6);
    stopRecButton.setBounds (row1.removeFromLeft (56));
    row1.removeFromLeft (8);
    autoPunchToggle.setBounds (row1.removeFromLeft (144));
    row1.removeFromLeft (6);
    convertButton.setBounds (row1);
    leftInner.removeFromTop (8);

    // Row 2: Audition + Source + Load / Export
    auto row2 = leftInner.removeFromTop (28);
    auditionButton.setBounds (row2.removeFromLeft (92));
    row2.removeFromLeft (6);
    auditionSourceBox.setBounds (row2.removeFromLeft (118));
    row2.removeFromLeft (8);
    loadWavButton.setBounds (row2.removeFromLeft (84));
    row2.removeFromLeft (6);
    exportWavButton.setBounds (row2.removeFromLeft (90));
    clearClipsButton.setBounds (row2.removeFromRight (56));
    leftInner.removeFromTop (6);

    // Row 3: Punch Crossfade slider
    auto row3 = leftInner.removeFromTop (24);
    punchFadeLabel.setBounds (row3.removeFromLeft (74));
    punchFadeSlider.setBounds (row3);
    leftInner.removeFromTop (8);

    // Clips ListBox fills remaining space
    clipListBox.setBounds (leftInner);

    // --- Right Card 1: Optional Pitch Correction ---
    const int pitchCardH = static_cast<int> (bodyH * 0.41f);
    auto pitchInner = juce::Rectangle<int> (rightX, bodyTop, rightW, pitchCardH).reduced (12, 10);
    pitchInner.removeFromTop (22);

    auto pToggleRow = pitchInner.removeFromTop (24);
    pitchEnabledToggle.setBounds (pToggleRow.removeFromLeft (pToggleRow.getWidth() / 2));
    pitchLiveToggle.setBounds (pToggleRow);
    pitchInner.removeFromTop (6);

    auto pScaleRow = pitchInner.removeFromTop (26);
    keyLabel.setBounds (pScaleRow.removeFromLeft (30));
    keyBox.setBounds (pScaleRow.removeFromLeft (66));
    pScaleRow.removeFromLeft (10);
    scaleLabel.setBounds (pScaleRow.removeFromLeft (40));
    scaleBox.setBounds (pScaleRow);
    pitchInner.removeFromTop (8);

    auto pBottom = pitchInner;
    auto pKnobs = pBottom.removeFromLeft (160);
    const int pkW = 76;
    pitchStrengthLabel.setBounds (pKnobs.getX(), pKnobs.getY(), pkW, 14);
    pitchStrengthSlider.setBounds (pKnobs.getX(), pKnobs.getY() + 12, pkW, std::min (74, pKnobs.getHeight() - 12));
    pitchRetuneLabel.setBounds (pKnobs.getX() + pkW + 6, pKnobs.getY(), pkW, 14);
    pitchRetuneSlider.setBounds (pKnobs.getX() + pkW + 6, pKnobs.getY() + 12, pkW, std::min (74, pKnobs.getHeight() - 12));

    pBottom.removeFromLeft (8);
    previewPitchButton.setBounds (pBottom.removeFromTop (30));
    pBottom.removeFromTop (6);
    pitchSummaryLabel.setBounds (pBottom);

    // --- Right Card 2: 101 Model Voice Engine ---
    auto cloudInner = juce::Rectangle<int> (rightX, bodyTop + pitchCardH + 10, rightW, bodyH - pitchCardH - 10).reduced (12, 10);
    cloudInner.removeFromTop (24);

    // Row 1: Built-in DJ 101 Account (no server URL or API keys shown)
    auto acctRow = cloudInner.removeFromTop (28);
    accountLabel.setBounds (acctRow.removeFromLeft (78));
    accountActionButton.setBounds (acctRow.removeFromRight (106));
    acctRow.removeFromRight (6);
    accountStatusLabel.setBounds (acctRow);
    cloudInner.removeFromTop (8);

    // Row 2: Voice Model dropdown + Refresh
    auto voiceRow = cloudInner.removeFromTop (28);
    voiceModelLabel.setBounds (voiceRow.removeFromLeft (78));
    refreshVoicesButton.setBounds (voiceRow.removeFromRight (106));
    voiceRow.removeFromRight (6);
    voiceModelBox.setBounds (voiceRow);
    cloudInner.removeFromTop (8);

    // Row 3: Voice ID + Upload / Train
    auto manualRow = cloudInner.removeFromTop (28);
    manualVoiceIdLabel.setBounds (manualRow.removeFromLeft (78));
    uploadVoiceButton.setBounds (manualRow.removeFromRight (106));
    manualRow.removeFromRight (6);
    manualVoiceIdEditor.setBounds (manualRow);
    cloudInner.removeFromTop (10);

    // Row 4: Options
    auto optRow = cloudInner.removeFromTop (24);
    removeNoiseToggle.setBounds (optRow.removeFromLeft (160));
    cloudInner.removeFromTop (8);

    // 2 Centered rotary knobs at bottom of 101 Model card
    auto knobsArea = cloudInner;
    const int kSlotW = knobsArea.getWidth() / 2;
    const int kHeight = std::min (82, std::max (58, knobsArea.getHeight() - 14));

    auto placeKnob = [&] (int idx, juce::Slider& s, juce::Label& l)
    {
        const int kx = knobsArea.getX() + idx * kSlotW;
        l.setBounds (kx, knobsArea.getY(), kSlotW, 14);
        s.setBounds (kx + (kSlotW - 80) / 2, knobsArea.getY() + 12, 80, kHeight);
    };
    placeKnob (0, pitchShiftSlider, pitchShiftLabel);
    placeKnob (1, convStrengthSlider, convStrengthLabel);

    // Footer status
    statusLabel.setBounds (margin + 10, h - footerH - 4, w - margin * 2 - 20, footerH);
}
