#include "PluginEditor.h"
#include "BinaryData.h"

namespace
{
    constexpr int timerHz = 30;

    const juce::Colour recRed { 0xffe5484d };
    const juce::Colour overlayFill = juce::Colours::black.withAlpha(0.45f);

    juce::Font uiFont(float size, bool bold = false)
    {
        return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
    }

    void paintFolder(juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
        juce::Path p;
        p.startNewSubPath(x, y + h * 0.15f);
        p.lineTo(x + w * 0.38f, y + h * 0.15f);
        p.lineTo(x + w * 0.5f, y + h * 0.3f);
        p.lineTo(x + w, y + h * 0.3f);
        p.lineTo(x + w, y + h * 0.9f);
        p.lineTo(x, y + h * 0.9f);
        p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved));
    }

    /** A frame with a play mark: the take editor. */
    void paintEdit(juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto frame = r.reduced(r.getWidth() * 0.05f, r.getHeight() * 0.18f);
        g.drawRoundedRectangle(frame, 2.0f, 1.4f);
        juce::Path play;
        const auto c = frame.getCentre();
        const auto s = frame.getHeight() * 0.28f;
        play.addTriangle(c.x - s * 0.8f, c.y - s, c.x - s * 0.8f, c.y + s, c.x + s, c.y);
        g.fillPath(play);
    }

    /** DawCam Editor: inside the plugin bundle (Contents/Resources) or next to the Standalone. */
    juce::File editorApp()
    {
        const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        for (const auto& dir : { self.getParentDirectory(), self.getParentDirectory().getSiblingFile("Resources") })
        {
            const auto app = dir.getChildFile("DawCam Editor.exe");
            if (app.existsAsFile())
                return app;
        }
        return {};
    }

    void paintSwitch(juce::Graphics& g, juce::Rectangle<float> r)
    {
        using juce::MathConstants;
        const auto c = r.getCentre();
        const auto rad = r.getWidth() * 0.4f;
        juce::Path p;
        p.addCentredArc(c.x, c.y, rad, rad, 0.0f, 0.35f, MathConstants<float>::pi - 0.35f, true);
        p.addCentredArc(c.x, c.y, rad, rad, 0.0f, MathConstants<float>::pi + 0.35f, MathConstants<float>::twoPi - 0.35f, true);
        g.strokePath(p, juce::PathStrokeType(1.4f));

        // Arrow heads at the end of each arc.
        const auto head = rad * 0.45f;
        auto tip = [&](float angle)
        {
            return juce::Point<float>(c.x + rad * std::sin(angle), c.y - rad * std::cos(angle));
        };
        const auto a = tip(MathConstants<float>::pi - 0.35f);
        const auto b = tip(MathConstants<float>::twoPi - 0.35f);
        juce::Path heads;
        heads.addTriangle(a.x - head, a.y - head * 0.2f, a.x + head * 0.3f, a.y - head * 0.2f, a.x - head * 0.35f, a.y + head * 0.8f);
        heads.addTriangle(b.x + head, b.y + head * 0.2f, b.x - head * 0.3f, b.y + head * 0.2f, b.x + head * 0.35f, b.y - head * 0.8f);
        g.fillPath(heads);
    }

    void paintGear(juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto c = r.getCentre();
        const auto outer = r.getWidth() * 0.5f, inner = outer * 0.68f;
        juce::Path teeth;
        for (int i = 0; i < 8; ++i)
        {
            // Add a tooth at the top, then turn everything by 1/8.
            teeth.addRectangle(-outer * 0.16f, -outer, outer * 0.32f, outer - inner + 1.0f);
            teeth.applyTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::twoPi / 8.0f));
        }
        teeth.applyTransform(juce::AffineTransform::translation(c.x, c.y));
        g.fillPath(teeth);
        g.drawEllipse(juce::Rectangle<float>(inner * 2.0f, inner * 2.0f).withCentre(c), 1.4f);
        g.drawEllipse(juce::Rectangle<float>(inner * 0.8f, inner * 0.8f).withCentre(c), 1.4f);
    }

    void paintHelp(juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.drawEllipse(r.reduced(0.7f), 1.4f);
        g.setFont(uiFont(r.getHeight() * 0.75f, true));
        g.drawText("?", r, juce::Justification::centred);
    }

    void paintClose(juce::Graphics& g, juce::Rectangle<float> r)
    {
        r = r.reduced(r.getWidth() * 0.2f);
        g.drawLine({ r.getTopLeft(), r.getBottomRight() }, 1.4f);
        g.drawLine({ r.getTopRight(), r.getBottomLeft() }, 1.4f);
    }
}

//==============================================================================
void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(overlayFill);
    g.fillRoundedRectangle(bounds, 4.0f);

    auto alpha = isEnabled() ? (highlighted || down ? 0.95f : 0.7f) : 0.3f;
    g.setColour(juce::Colours::white.withAlpha(alpha));
    const auto side = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.58f;
    painter(g, bounds.withSizeKeepingCentre(side, side));
}

void RecButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour(recording ? recRed : overlayFill);
    g.fillRoundedRectangle(bounds, 4.0f);
    if (! recording)
    {
        g.setColour(juce::Colours::white.withAlpha(highlighted || down ? 0.4f : 0.2f));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    }

    const bool on = getToggleState();
    auto content = bounds.reduced(8.0f, 0.0f);
    const auto dot = content.removeFromLeft(10.0f).withSizeKeepingCentre(9.0f, 9.0f);

    g.setColour(recording ? juce::Colours::white : recRed);
    if (on) g.fillEllipse(dot);
    else    g.drawEllipse(dot, 1.4f);

    g.setColour(juce::Colours::white);
    g.setFont(uiFont(12.0f, true));
    g.drawText(on ? "Stop" : "Rec", content.withTrimmedLeft(5.0f), juce::Justification::centredLeft);
}

//==============================================================================
AboutPanel::AboutPanel()
    : logo(juce::ImageCache::getFromMemory(BinaryData::about_logo_jpg, BinaryData::about_logo_jpgSize)),
      closeButton("Close", paintClose)
{
    link.setFont(uiFont(12.0f), false);
    link.setColour(juce::HyperlinkButton::textColourId, juce::Colours::white.withAlpha(0.7f));
    addAndMakeVisible(link);

    closeButton.setTooltip("Close");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible(closeButton);
}

void AboutPanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black.withAlpha(0.94f));

    if (logo.isValid())
        g.drawImage(logo, logoArea.toFloat(), juce::RectanglePlacement::centred);

    auto area = textArea;

    g.setColour(juce::Colours::white);
    g.setFont(uiFont(18.0f, true));
    g.drawText("DawCam", area.removeFromTop(24), juce::Justification::centred);

    g.setColour(juce::Colours::white.withAlpha(0.7f));
    g.setFont(uiFont(12.0f));
    g.drawText("by AlienMind", area.removeFromTop(18), juce::Justification::centred);

    area.removeFromTop(6);
    g.setColour(juce::Colours::white.withAlpha(0.12f));
    g.fillRect(area.removeFromTop(1).withSizeKeepingCentre(40, 1));

    area.removeFromTop(30);  // link
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(uiFont(11.0f));
    g.drawText("v" DAWCAM_VERSION " - (c) 2026 AlienMind", area.removeFromTop(16), juce::Justification::centred);
    g.drawText("VST3, AAX (experimental)   MP4 (H.264 + AAC or ALAC), WAV", area.removeFromTop(16), juce::Justification::centred);
}

void AboutPanel::resized()
{
    closeButton.setBounds(getWidth() - 30, 8, 22, 22);

    // Text block: title 24, author 18, gap 6, rule 1, link 30, two lines of 16.
    constexpr int textHeight = 24 + 18 + 6 + 1 + 30 + 16 + 16;
    const auto logoHeight = juce::jlimit(0, 360, juce::jmin(getHeight() - textHeight - 40,
                                                            (getWidth() - 40) * 360 / 640));
    auto area = getLocalBounds().withSizeKeepingCentre(getWidth(), logoHeight + 10 + textHeight);
    logoArea = area.removeFromTop(logoHeight).withSizeKeepingCentre(logoHeight * 640 / 360, logoHeight);
    area.removeFromTop(10);
    textArea = area;

    const auto linkTop = textArea.getY() + 24 + 18 + 6 + 1 + 3;
    link.setBounds(textArea.withSizeKeepingCentre(240, 24).withY(linkTop));
}

//==============================================================================
SettingsPanel::SettingsPanel(DawCamAudioProcessor& p)
    : processor(p), closeButton("Close", paintClose)
{
    saveMp4.setTooltip("On: the camera records and each take ends as one MP4 with video and audio.\n"
                       "Off: audio only, saved as a WAV.");
    keepLossless.setTooltip("Also keep the WAV (the lossless 32-bit float original, for a final mix) and a "
                            ".log (formats, the measured A/V offset, errors) next to the MP4.\n"
                            "Off: both are deleted once the MP4 is built. They are kept anyway when the MP4 "
                            "is off or its audio could not be added.");
    recordInBackground.setTooltip("On: AutoRec also records while this window is closed. The camera opens when "
                                  "the take starts and closes a few seconds after it ends.\n"
                                  "Only when a take folder is set: one chosen by hand, or the folder of a saved "
                                  "Live set. Rec still needs the window open.");
    openInEditor.setTooltip("On: when a take is saved, DawCam Editor opens it (titles, fades, a better sound).\n"
                            "Only while this window is open. Off: open it with the editor button.");
    for (auto* t : { &saveMp4, &keepLossless, &recordInBackground, &openInEditor })
    {
        t->setColour(juce::ToggleButton::textColourId, juce::Colours::white.withAlpha(0.9f));
        t->setColour(juce::ToggleButton::tickColourId, juce::Colours::white);
        t->setColour(juce::ToggleButton::tickDisabledColourId, juce::Colours::white.withAlpha(0.5f));
        t->onClick = [this] { apply(); };
        addAndMakeVisible(t);
    }

    quality.addItem("Standard (about 6 Mbit/s at 1080p30)", 1);
    quality.addItem("High (about 15 Mbit/s)", 2);
    quality.addItem("Max (about 31 Mbit/s)", 3);
    quality.setTooltip("H.264 bitrate of the video. High is already above what a webcam image needs.");

    mp4Audio.addItem("AAC 192 kbit/s (plays everywhere)", 1);
    mp4Audio.addItem("Lossless (ALAC, 24-bit)", 2);
    mp4Audio.setTooltip("AAC is compressed and plays everywhere, but needs 44.1 or 48 kHz.\n"
                        "ALAC is lossless and takes any sample rate; fewer players and editors accept it.");

    for (auto* box : { &quality, &mp4Audio })
    {
        box->setColour(juce::ComboBox::backgroundColourId, overlayFill);
        box->setColour(juce::ComboBox::outlineColourId, juce::Colours::white.withAlpha(0.2f));
        box->setColour(juce::ComboBox::textColourId, juce::Colours::white);
        box->setColour(juce::ComboBox::arrowColourId, juce::Colours::white.withAlpha(0.7f));
        box->onChange = [this] { apply(); };
        addAndMakeVisible(box);
    }

    for (auto* l : { &qualityLabel, &audioLabel })
    {
        l->setFont(uiFont(12.0f));
        l->setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.8f));
        addAndMakeVisible(l);
    }

    closeButton.setTooltip("Close");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible(closeButton);
}

void SettingsPanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black.withAlpha(0.94f));
    g.setColour(juce::Colours::white);
    g.setFont(uiFont(15.0f, true));
    g.drawText("Settings", getLocalBounds().reduced(16, 0).withHeight(40), juce::Justification::centredLeft);

}

void SettingsPanel::resized()
{
    closeButton.setBounds(getWidth() - 30, 8, 22, 22);
    const auto w = juce::jmin(360, getWidth() - 32);
    saveMp4.setBounds(16, 42, w, 24);
    keepLossless.setBounds(16, 68, w, 24);

    qualityLabel.setBounds(16, 104, 100, 24);
    quality.setBounds(116, 104, w - 100, 24);
    audioLabel.setBounds(16, 134, 100, 24);
    mp4Audio.setBounds(116, 134, w - 100, 24);
    recordInBackground.setBounds(16, 168, w, 24);
    openInEditor.setBounds(16, 194, w, 24);
}

void SettingsPanel::refresh()
{
    const auto mp4 = processor.recorder.getSaveMp4();
    saveMp4.setToggleState(mp4, juce::dontSendNotification);
    keepLossless.setToggleState(processor.recorder.getKeepLosslessAudio() || ! mp4, juce::dontSendNotification);
    quality.setSelectedId((int) processor.getVideoQuality() + 1, juce::dontSendNotification);
    mp4Audio.setSelectedId(processor.recorder.getMp4AudioCodec() == Muxer::AudioCodec::alac ? 2 : 1, juce::dontSendNotification);
    recordInBackground.setToggleState(processor.recorder.getRecordInBackground(), juce::dontSendNotification);
    openInEditor.setToggleState(processor.recorder.getOpenTakesInEditor(), juce::dontSendNotification);

    // Without the MP4 the WAV is the only copy, and the MP4 options do not apply.
    keepLossless.setEnabled(mp4);
    quality.setEnabled(mp4);
    mp4Audio.setEnabled(mp4);
}

void SettingsPanel::apply()
{
    const auto mp4 = saveMp4.getToggleState();
    processor.recorder.setSaveMp4(mp4);
    if (mp4)
        processor.recorder.setKeepLosslessAudio(keepLossless.getToggleState());
    processor.setVideoQuality((VideoCapture::Quality) juce::jlimit(0, 2, quality.getSelectedId() - 1));
    processor.recorder.setMp4AudioCodec(mp4Audio.getSelectedId() == 2 ? Muxer::AudioCodec::alac : Muxer::AudioCodec::aac);
    processor.recorder.setRecordInBackground(recordInBackground.getToggleState());
    processor.recorder.setOpenTakesInEditor(openInEditor.getToggleState());
    refresh();
}

//==============================================================================
DawCamAudioProcessorEditor::DawCamAudioProcessorEditor(DawCamAudioProcessor& p)
    : AudioProcessorEditor(&p),
      processor(p),
      switchButton("Switch camera", paintSwitch),
      folderButton("Output folder", paintFolder),
      editButton("Edit the last take", paintEdit),
      settingsButton("Settings", paintGear),
      aboutButton("About", paintHelp),
      settings(p)
{
    cameraLabel.setFont(uiFont(11.0f));
    cameraLabel.setJustificationType(juce::Justification::centredRight);
    cameraLabel.setColour(juce::Label::textColourId, juce::Colours::white.withAlpha(0.75f));
    cameraLabel.setMinimumHorizontalScale(1.0f);
    cameraLabel.addMouseListener(this, false);
    addAndMakeVisible(cameraLabel);

    switchButton.setTooltip("Switch camera");
    switchButton.onClick = [this] { nextCamera(); };
    addAndMakeVisible(switchButton);

    folderButton.onClick = [this] { chooseFolder(); };
    addAndMakeVisible(folderButton);

    editButton.onClick = [this] { openEditor(processor.recorder.getLastFinishedMp4()); };
    addAndMakeVisible(editButton);
    lastOpenedInEditor = processor.recorder.getLastFinishedMp4();

    autoRecToggle.setTooltip("Record while the host records (or plays, see the menu next to it)");
    autoRecToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white.withAlpha(0.9f));
    autoRecToggle.setColour(juce::ToggleButton::tickColourId, juce::Colours::white);
    autoRecToggle.setColour(juce::ToggleButton::tickDisabledColourId, juce::Colours::white.withAlpha(0.5f));
    addAndMakeVisible(autoRecToggle);

    followBox.addItem("Record", 1);
    followBox.addItem("Play", 2);
    followBox.setTooltip("What AutoRec follows: the host's Record state, or Play");
    followBox.setColour(juce::ComboBox::backgroundColourId, overlayFill);
    followBox.setColour(juce::ComboBox::outlineColourId, juce::Colours::white.withAlpha(0.2f));
    followBox.setColour(juce::ComboBox::textColourId, juce::Colours::white);
    followBox.setColour(juce::ComboBox::arrowColourId, juce::Colours::white.withAlpha(0.7f));
    addAndMakeVisible(followBox);

    recButton.setTooltip("Manual record. AutoRec takes follow the transport by themselves.");
    addAndMakeVisible(recButton);

    recAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, DawCamAudioProcessor::recId, recButton);
    autoRecAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, DawCamAudioProcessor::autoRecId, autoRecToggle);
    followAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, DawCamAudioProcessor::followId, followBox);

    settingsButton.setTooltip("Settings");
    settingsButton.onClick = [this]
    {
        settings.refresh();
        settings.setVisible(true);
    };
    addAndMakeVisible(settingsButton);

    aboutButton.setTooltip("About DawCam");
    aboutButton.onClick = [this] { about.setVisible(true); };
    addAndMakeVisible(aboutButton);

    settings.onClose = [this] { settings.setVisible(false); };
    addChildComponent(settings);

    about.onClose = [this] { about.setVisible(false); };
    addChildComponent(about);

    processor.videoCapture.setPreviewWanted(true);
    processor.editorOpened();

    setResizable(true, true);
    setResizeLimits(400, 250, 1280, 800);
    setSize(480, 300);

    timerCallback();
    startTimerHz(timerHz);
}

DawCamAudioProcessorEditor::~DawCamAudioProcessorEditor()
{
    processor.editorClosed();
    processor.videoCapture.setPreviewWanted(false);
}

juce::String DawCamAudioProcessorEditor::statusText(const Recorder::Status& s) const
{
    if (s.recording)
        return s.automatic ? "REC (AutoRec)" : "REC";

    if (s.message != "Ready")
        return s.message;

    if (processor.parameters.getRawParameterValue(DawCamAudioProcessor::autoRecId)->load() < 0.5f)
        return "Ready";

    if (! s.hasPlayHead)
        return "Ready - no host transport, use Rec";

    const auto followPlay = juce::roundToInt(processor.parameters.getRawParameterValue(DawCamAudioProcessor::followId)->load()) == 1;
    return followPlay ? "Ready - AutoRec starts on Play" : "Ready - AutoRec starts on host Record";
}

void DawCamAudioProcessorEditor::timerCallback()
{
    bool needsRepaint = false;

    int serial = 0;
    auto image = processor.videoCapture.getPreview(serial);
    if (serial != previewSerial)
    {
        previewSerial = serial;
        preview = image;
        needsRepaint = true;
    }

    const auto name = processor.videoCapture.getOpenDeviceName();
    const auto error = processor.videoCapture.getError();
    if (name != cameraName || error != cameraError)
    {
        cameraName = name;
        cameraError = error;
        cameraLabel.setText(name.isNotEmpty() ? name : juce::String("No camera"), juce::dontSendNotification);
        needsRepaint = true;
    }
    cameraLabel.setTooltip(name.isNotEmpty() ? name + " - " + processor.videoCapture.getFormatDescription() + ". Click to pick a camera."
                                             : juce::String("Click to pick a camera"));

    const auto newStatus = processor.recorder.getStatus();
    if (newStatus.recording != status.recording || newStatus.message != status.message
        || newStatus.isError != status.isError || newStatus.hasPlayHead != status.hasPlayHead
        || newStatus.recording)
        needsRepaint = true;
    status = newStatus;

    recButton.setRecording(status.recording);
    const auto deviceCount = processor.videoCapture.getDeviceNames().size();
    switchButton.setEnabled(! status.recording && deviceCount > 1);
    cameraLabel.setEnabled(! status.recording);
    folderButton.setEnabled(! status.recording);
    folderButton.setTooltip(processor.recorder.getFollowLiveSet()
                                ? juce::String("Output: <Live set folder>/DawCam (falls back to ")
                                      + processor.recorder.getFolder().getFullPathName() + ")"
                                : "Output folder: " + processor.recorder.getFolder().getFullPathName());

    const auto finished = processor.recorder.getLastFinishedMp4();
    editButton.setTooltip(finished.existsAsFile() ? "Edit " + finished.getFileName() + " in DawCam Editor"
                                                  : juce::String("Open DawCam Editor"));
    if (processor.recorder.getOpenTakesInEditor() && finished.existsAsFile() && finished != lastOpenedInEditor
        && ! status.recording)
        openEditor(finished);

    if (needsRepaint)
        repaint();
}

void DawCamAudioProcessorEditor::openEditor(const juce::File& take)
{
    lastOpenedInEditor = take;
    const auto app = editorApp();
    if (! app.existsAsFile())
    {
        processor.recorder.reportError("DawCam Editor is not installed next to the plugin");
        return;
    }
    // A separate process: the editor decodes and encodes video, which must not run inside the DAW.
    if (! app.startAsProcess(take.existsAsFile() ? take.getFullPathName().quoted() : juce::String()))
        processor.recorder.reportError("Could not start DawCam Editor");
}

void DawCamAudioProcessorEditor::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll(juce::Colour(0xff0b0b0d));

    if (preview.isValid())
    {
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(preview, bounds.toFloat(), juce::RectanglePlacement::fillDestination);
    }
    else
    {
        g.setColour(cameraError.isNotEmpty() ? recRed.brighter(0.3f) : juce::Colours::white.withAlpha(0.5f));
        g.setFont(uiFont(12.0f));
        const auto text = cameraError.isNotEmpty() ? cameraError
                        : cameraName.isEmpty()     ? juce::String("Opening camera...")
                                                   : juce::String("Waiting for frames...");
        g.drawFittedText(text, bounds.reduced(24, 40), juce::Justification::centred, 3);
    }

    if (preview.isValid() && cameraError.isNotEmpty())
    {
        g.setColour(recRed.brighter(0.3f));
        g.setFont(uiFont(12.0f));
        g.drawFittedText(cameraError, bounds.reduced(24, 40), juce::Justification::centred, 3);
    }

    // Top and bottom shading so the overlay text reads over any picture.
    g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(0.6f), 0.0f, 0.0f,
                                           juce::Colours::transparentBlack, 0.0f, 36.0f, false));
    g.fillRect(bounds.withHeight(36));
    const auto bottomTop = (float) bounds.getBottom() - 64.0f;
    g.setGradientFill(juce::ColourGradient(juce::Colours::transparentBlack, 0.0f, bottomTop,
                                           juce::Colours::black.withAlpha(0.7f), 0.0f, (float) bounds.getBottom(), false));
    g.fillRect(bounds.withTop((int) bottomTop));

    g.setColour(juce::Colours::white);
    g.setFont(uiFont(13.0f, true));
    g.drawText("DawCam", titleArea, juce::Justification::centredLeft);

    // Status pill: a state dot and a short message.
    if (! statusArea.isEmpty())
    {
        const auto pill = statusArea.toFloat();
        g.setColour(overlayFill);
        g.fillRoundedRectangle(pill, pill.getHeight() * 0.5f);

        auto inner = pill.reduced(9.0f, 0.0f);
        const auto dot = inner.removeFromLeft(8.0f).withSizeKeepingCentre(8.0f, 8.0f);
        if (status.recording)
        {
            const auto phase = (float) (juce::Time::getMillisecondCounter() % 1200) / 1200.0f;
            const auto alpha = 0.55f + 0.45f * std::cos(phase * juce::MathConstants<float>::twoPi);
            g.setColour(recRed.withAlpha(alpha));
        }
        else
        {
            g.setColour(status.isError ? recRed : juce::Colours::white.withAlpha(0.4f));
        }
        g.fillEllipse(dot);

        g.setColour(status.isError && ! status.recording ? recRed.brighter(0.4f) : juce::Colours::white.withAlpha(0.9f));
        g.setFont(uiFont(11.0f));
        g.drawText(statusText(status), inner.withTrimmedLeft(6.0f), juce::Justification::centredLeft, true);
    }
}

void DawCamAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    if (status.recording && ! about.isVisible() && ! settings.isVisible())
    {
        g.setColour(recRed);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 6.0f, 2.0f);
    }
}

void DawCamAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds();

    auto top = bounds.removeFromTop(30).reduced(10, 0);
    titleArea = top.removeFromLeft(70);
    aboutButton.setBounds(top.removeFromRight(22).withSizeKeepingCentre(22, 22));
    top.removeFromRight(6);
    settingsButton.setBounds(top.removeFromRight(22).withSizeKeepingCentre(22, 22));
    top.removeFromRight(6);
    switchButton.setBounds(top.removeFromRight(22).withSizeKeepingCentre(22, 22));
    top.removeFromRight(6);
    cameraLabel.setBounds(top.removeFromRight(juce::jmin(260, top.getWidth())));

    auto row = bounds.removeFromBottom(40).reduced(8, 8);
    folderButton.setBounds(row.removeFromLeft(24));
    row.removeFromLeft(6);
    editButton.setBounds(row.removeFromLeft(24));
    row.removeFromLeft(6);
    recButton.setBounds(row.removeFromRight(64));
    row.removeFromRight(6);
    followBox.setBounds(row.removeFromRight(72));
    row.removeFromRight(2);
    autoRecToggle.setBounds(row.removeFromRight(78));
    row.removeFromRight(6);
    statusArea = row;

    about.setBounds(getLocalBounds());
    settings.setBounds(getLocalBounds());
}

void DawCamAudioProcessorEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.eventComponent == this && titleArea.contains(e.getPosition()))
        about.setVisible(true);
}

void DawCamAudioProcessorEditor::mouseUp(const juce::MouseEvent& e)
{
    if (e.eventComponent == &cameraLabel && cameraLabel.isEnabled() && ! e.mouseWasDraggedSinceMouseDown())
        showCameraMenu();
}

void DawCamAudioProcessorEditor::chooseFolder()
{
    juce::PopupMenu menu;
    const bool following = processor.recorder.getFollowLiveSet();
    const auto setFolder = processor.recorder.resolveFolder();
    menu.addItem(1, "Next to the Live set (" + (following ? setFolder.getFullPathName() : juce::String("<set>/DawCam")) + ")", true, following);
    menu.addItem(2, "Choose a folder...", true, ! following);
    menu.addSeparator();
    menu.addItem(3, "Show the folder");

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(folderButton),
                       [this, setFolder](int choice)
                       {
                           if (choice == 1)
                               processor.setFollowLiveSet(true);
                           else if (choice == 2)
                               launchFolderChooser();
                           else if (choice == 3)
                           {
                               const auto f = processor.recorder.getLastTakeFolder() != juce::File()
                                                ? processor.recorder.getLastTakeFolder() : setFolder;
                               if (f.isDirectory()) f.startAsProcess();
                           }
                       });
}

void DawCamAudioProcessorEditor::launchFolderChooser()
{
    chooser = std::make_unique<juce::FileChooser>("Choose the DawCam output folder", processor.recorder.getFolder());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [this](const juce::FileChooser& fc)
                         {
                             const auto result = fc.getResult();
                             if (result != juce::File())
                                 processor.setOutputFolder(result);
                         });
}

void DawCamAudioProcessorEditor::showCameraMenu()
{
    processor.videoCapture.refreshDevices();
    const auto names = processor.videoCapture.getDeviceNames();

    juce::PopupMenu menu;
    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, names[i], true, names[i] == cameraName);
    if (names.isEmpty())
        menu.addItem(-1, "No camera found", false, false);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&cameraLabel),
                       [safe = juce::Component::SafePointer<DawCamAudioProcessorEditor>(this), names](int result)
                       {
                           if (safe != nullptr && result > 0 && result <= names.size())
                               safe->processor.selectCamera(names[result - 1]);
                       });
}

void DawCamAudioProcessorEditor::nextCamera()
{
    const auto names = processor.videoCapture.getDeviceNames();
    if (names.size() < 2)
        return;

    const auto index = names.indexOf(cameraName);
    processor.selectCamera(names[(index + 1) % names.size()]);
}
