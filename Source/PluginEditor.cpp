#include "PluginEditor.h"
#include "BinaryData.h"

namespace
{
    constexpr int timerHz = 30;

    // Below this height the status line lies over the picture instead of under it.
    constexpr int lowHeight = 340;
    // Below this width the buttons next to AutoRec show only their icons.
    constexpr int narrowWidth = 540;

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
        g.setFont(ui::font(r.getHeight() * 0.7f, ui::Weight::bold));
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
    auto bounds = getLocalBounds().toFloat();
    const auto over = isEnabled() && (highlighted || down);
    g.setColour(ui::raised.brighter(over ? (down ? 0.2f : 0.1f) : 0.0f).withMultipliedAlpha(isEnabled() ? 1.0f : 0.45f));
    g.fillRoundedRectangle(bounds.reduced(0.5f), ui::controlCorner);
    g.setColour(over ? ui::faint : ui::lineColour.brighter(0.15f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), ui::controlCorner, 1.0f);

    g.setColour((over ? ui::text : ui::dim).withMultipliedAlpha(isEnabled() ? 1.0f : 0.4f));
    const auto side = juce::jmin(16.0f, juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.58f);
    if (caption.isEmpty())
    {
        painter(g, bounds.withSizeKeepingCentre(side, side));
        return;
    }
    const auto f = ui::font(12.5f, ui::Weight::semiBold);
    const auto width = juce::GlyphArrangement::getStringWidth(f, caption);
    bounds = bounds.withSizeKeepingCentre(side + 7.0f + width + 1.0f, bounds.getHeight());
    painter(g, bounds.removeFromLeft(side).withSizeKeepingCentre(side, side));
    g.setColour(ui::text.withMultipliedAlpha(isEnabled() ? 1.0f : 0.4f));
    g.setFont(f);
    g.drawText(caption, bounds.withTrimmedLeft(7.0f), juce::Justification::centredLeft, false);
}

void RecButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    // Solid red: this button records. Outlined: AutoRec does, or nothing.
    const bool on = getToggleState();
    const bool solid = on && recording;
    const auto over = highlighted || down;
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(solid ? ui::red.brighter(over ? 0.12f : 0.0f)
                      : ui::raised.overlaidWith(ui::red.withAlpha((recording ? 0.24f : 0.1f) + (over ? 0.1f : 0.0f))));
    g.fillRoundedRectangle(bounds, ui::controlCorner);
    if (! solid)
    {
        g.setColour(ui::red.withAlpha(recording || over ? 1.0f : 0.6f));
        g.drawRoundedRectangle(bounds, ui::controlCorner, 1.0f);
    }

    const juce::String label = on ? "Stop" : "Rec";
    const auto f = ui::font(getHeight() > 36 ? 16.0f : 13.0f, ui::Weight::bold);
    const auto mark = getHeight() > 36 ? 13.0f : 10.0f;
    auto content = bounds.withSizeKeepingCentre(mark + 8.0f + juce::GlyphArrangement::getStringWidth(f, label) + 1.0f, bounds.getHeight());
    const auto dot = content.removeFromLeft(mark).withSizeKeepingCentre(mark, mark);
    g.setColour(solid ? ui::background : ui::red);
    if (on) g.fillRoundedRectangle(dot.reduced(1.0f), 2.0f);
    else    g.fillEllipse(dot);

    g.setColour(solid ? ui::background : ui::text);
    g.setFont(f);
    g.drawText(label, content.withTrimmedLeft(8.0f), juce::Justification::centredLeft, false);
}

//==============================================================================
AboutPanel::AboutPanel()
    : logo(juce::ImageCache::getFromMemory(BinaryData::about_logo_jpg, BinaryData::about_logo_jpgSize)),
      closeButton("Close", paintClose)
{
    link.setFont(ui::font(12.5f), false);
    addAndMakeVisible(link);

    closeButton.setTooltip("Close");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible(closeButton);
}

void AboutPanel::paint(juce::Graphics& g)
{
    // The colour behind the logo picture, so its edges do not show.
    g.fillAll(ui::background);

    if (logo.isValid())
        g.drawImage(logo, logoArea.toFloat(), juce::RectanglePlacement::centred);

    auto area = textArea;

    g.setColour(ui::text);
    g.setFont(ui::font(17.0f, ui::Weight::bold));
    g.drawText("DawCam", area.removeFromTop(24), juce::Justification::centred);

    g.setColour(ui::dim);
    g.setFont(ui::font(12.5f));
    g.drawText("by AlienMind", area.removeFromTop(18), juce::Justification::centred);

    area.removeFromTop(6);
    g.setColour(ui::lineColour);
    g.fillRect(area.removeFromTop(1).withSizeKeepingCentre(40, 1));

    area.removeFromTop(30);  // link
    g.setColour(ui::dim);
    g.setFont(ui::font(11.5f));
    g.drawText("v" DAWCAM_VERSION " - (c) 2026 AlienMind", area.removeFromTop(16), juce::Justification::centred);
    g.drawText("VST3, AAX (experimental)   MP4 (H.264 + AAC or ALAC), WAV", area.removeFromTop(16), juce::Justification::centred);
}

void AboutPanel::resized()
{
    closeButton.setBounds(getWidth() - 40, 12, 28, 28);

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
        box->onChange = [this] { apply(); };
        addAndMakeVisible(box);
    }

    for (auto* l : { &qualityLabel, &audioLabel })
    {
        l->setFont(ui::font(12.5f));
        l->setColour(juce::Label::textColourId, ui::dim);
        l->setBorderSize({ 0, 0, 0, 4 });
        addAndMakeVisible(l);
    }

    closeButton.setTooltip("Close");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible(closeButton);
}

void SettingsPanel::paint(juce::Graphics& g)
{
    ui::drawDialog(g, getLocalBounds(), card, "Settings");
    if (! takeTitle.isEmpty())
    {
        ui::drawTitle(g, "Each take", takeTitle.toFloat());
        ui::drawTitle(g, "Automatic", automaticTitle.toFloat());
    }
}

void SettingsPanel::resized()
{
    const bool low = getHeight() < lowHeight;
    const auto row = low ? 28 : 32, title = low ? 0 : 26;
    card = getLocalBounds().withSizeKeepingCentre(juce::jmin(440, getWidth() - 16), 44 + 2 * title + 6 * row + (low ? 6 : 24));
    closeButton.setBounds(card.getRight() - 38, card.getY() + 8, 28, 28);

    auto area = card.reduced(18, 0).withTrimmedTop(44);
    const auto next = [&](int inset) { return area.removeFromTop(row).withSizeKeepingCentre(area.getWidth(), row - inset); };
    takeTitle = area.removeFromTop(title);
    saveMp4.setBounds(next(4));
    keepLossless.setBounds(next(4));
    for (auto [label, box] : { std::pair<juce::Label*, juce::ComboBox*> { &qualityLabel, &quality }, { &audioLabel, &mp4Audio } })
    {
        auto r = next(4);
        label->setBounds(r.removeFromLeft(low ? 80 : 100));
        box->setBounds(r);
    }
    area.removeFromTop(low ? 0 : 10);
    automaticTitle = area.removeFromTop(title);
    recordInBackground.setBounds(next(4));
    openInEditor.setBounds(next(4));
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
    setLookAndFeel(&look);

    cameraLabel.setFont(ui::font(12.5f, ui::Weight::semiBold));
    cameraLabel.setJustificationType(juce::Justification::centredLeft);
    cameraLabel.setBorderSize({ 0, 10, 0, 26 });   // the arrow is drawn on the right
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
    addAndMakeVisible(autoRecToggle);

    followBox.addItem("Record", 1);
    followBox.addItem("Play", 2);
    followBox.setTooltip("What AutoRec follows: the host's Record state, or Play");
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
    setSize(600, 468);   // a 16:9 picture fits with no empty sides

    timerCallback();
    startTimerHz(timerHz);
}

DawCamAudioProcessorEditor::~DawCamAudioProcessorEditor()
{
    processor.editorClosed();
    processor.videoCapture.setPreviewWanted(false);
    setLookAndFeel(nullptr);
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

juce::String DawCamAudioProcessorEditor::hintText(const Recorder::Status& s) const
{
    if (s.recording)
        return s.automatic && ! recButton.getToggleState()
                   ? "Recording. The take ends " + juce::String(juce::roundToInt(Recorder::autoRecStopHoldSeconds)) + " s after the host stops."
                   : juce::String("Recording. Press Stop to end the take.");
    const auto t = statusText(s);
    return t == "Ready" ? juce::String("Ready - press Rec to record") : t;
}

void DawCamAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(ui::background);
    ui::drawLogo(g, logoArea.toFloat());

    // The picture, whole, in the logo's viewfinder. The marks turn red while a take is recorded.
    ui::drawCard(g, pictureArea.toFloat());
    const auto well = pictureArea.toFloat().reduced(1.0f);
    const auto picture = preview.isValid()
                             ? juce::RectanglePlacement(juce::RectanglePlacement::centred).appliedTo(preview.getBounds().toFloat(), well)
                             : well;
    if (preview.isValid())
    {
        const juce::Graphics::ScopedSaveState save(g);
        juce::Path clip;
        clip.addRoundedRectangle(well, ui::corner - 1.0f);
        g.reduceClipRegion(clip);
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(preview, picture);
        if (cameraError.isNotEmpty())
        {
            g.setColour(ui::background.withAlpha(0.8f));
            g.fillRect(well);
        }
    }
    if (! preview.isValid() || cameraError.isNotEmpty())
    {
        g.setColour(cameraError.isNotEmpty() ? ui::amber : ui::dim);
        g.setFont(ui::font(13.0f));
        const auto text = cameraError.isNotEmpty() ? cameraError
                        : cameraName.isEmpty()     ? juce::String("Opening camera...")
                                                   : juce::String("Waiting for frames...");
        g.drawFittedText(text, pictureArea.reduced(40, 36), juce::Justification::centred, 3);
    }

    const auto recording = status.recording;
    const auto frame = picture.reduced(juce::jlimit(6.0f, 14.0f, picture.getHeight() * 0.04f));
    if (! recording)
    {
        ui::drawViewfinder(g, frame, cameraError.isNotEmpty() ? ui::amber : preview.isValid() ? ui::cyan : ui::faint);
    }
    else
    {
        const auto phase = (float) (juce::Time::getMillisecondCounter() % 1200) / 1200.0f;
        ui::drawViewfinder(g, frame, ui::red, statusText(status), 0.55f + 0.45f * std::cos(phase * juce::MathConstants<float>::twoPi));
        g.setColour(ui::red);
        g.drawRoundedRectangle(pictureArea.toFloat().reduced(1.0f), ui::corner, 2.0f);
    }

    // One line that says what happens or what to do now.
    const auto cameraReady = preview.isValid() && cameraError.isEmpty();
    const auto colour = recording                    ? ui::red
                      : status.isError               ? ui::amber
                      : status.message != "Ready"    ? ui::text
                      : cameraReady                  ? ui::cyan
                                                     : ui::dim;
    const auto hint = hintText(status);
    const auto f = ui::font(12.5f);
    auto line = statusArea.toFloat();
    if (getHeight() < lowHeight)
    {
        const auto needed = juce::GlyphArrangement::getStringWidth(f, hint) + 38.0f;
        line = line.withSizeKeepingCentre(juce::jmin(line.getWidth(), needed), line.getHeight());
        g.setColour(ui::background.withAlpha(0.82f));
        g.fillRoundedRectangle(line, ui::controlCorner);
        line = line.reduced(10.0f, 0.0f);
    }
    g.setColour(colour);
    g.fillEllipse(line.removeFromLeft(8.0f).withSizeKeepingCentre(7.0f, 7.0f));
    g.setFont(f);
    g.drawFittedText(hint, line.withTrimmedLeft(8.0f).toNearestInt(), juce::Justification::centredLeft, 2, 1.0f);

    // The camera name is a Label. This makes it look like the menu it opens.
    const auto box = cameraLabel.getBounds().toFloat().reduced(0.5f);
    const auto alpha = cameraLabel.isEnabled() ? 1.0f : 0.45f;
    g.setColour(ui::raised.withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(box, ui::controlCorner);
    g.setColour(ui::lineColour.brighter(0.15f));
    g.drawRoundedRectangle(box, ui::controlCorner, 1.0f);
    juce::Path arrow;
    const auto cx = box.getRight() - 14.0f, cy = box.getCentreY();
    arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
    arrow.lineTo(cx, cy + 2.0f);
    arrow.lineTo(cx + 4.0f, cy - 2.0f);
    g.setColour(ui::dim.withMultipliedAlpha(alpha));
    g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    ui::drawCard(g, autoRecArea.toFloat());
}

void DawCamAudioProcessorEditor::resized()
{
    const bool low = getHeight() < lowHeight, narrow = getWidth() < narrowWidth;
    const auto margin = low ? 8 : 12;
    auto bounds = getLocalBounds().reduced(margin, 0);

    auto top = bounds.removeFromTop(low ? 40 : 52);
    const auto logoHeight = low ? 24 : 28;
    logoArea = top.removeFromLeft((int) std::ceil(ui::logoWidth((float) logoHeight))).withSizeKeepingCentre((int) std::ceil(ui::logoWidth((float) logoHeight)), logoHeight);
    top.removeFromLeft(narrow ? 10 : 20);
    top = top.withSizeKeepingCentre(top.getWidth(), 28);
    for (auto* b : { &aboutButton, &settingsButton, &switchButton })
    {
        b->setBounds(top.removeFromRight(28));
        top.removeFromRight(6);
    }
    cameraLabel.setBounds(top.removeFromRight(juce::jmin(260, top.getWidth())));

    bounds.removeFromBottom(margin);
    auto row = bounds.removeFromBottom(low ? 36 : 44);
    recButton.setBounds(row.removeFromLeft(narrow ? 88 : 132));
    row.removeFromLeft(8);
    autoRecArea = row.removeFromLeft(narrow ? 184 : 204);
    auto autoRec = autoRecArea.reduced(narrow ? 8 : 12, 0);
    followBox.setBounds(autoRec.removeFromRight(narrow ? 78 : 84).withSizeKeepingCentre(narrow ? 78 : 84, low ? 26 : 28));
    autoRecToggle.setBounds(autoRec.withSizeKeepingCentre(autoRec.getWidth(), 28));

    folderButton.setCaption(narrow ? juce::String() : "Folder");
    editButton.setCaption(narrow ? juce::String() : "Edit take");
    editButton.setBounds(row.removeFromRight(narrow ? 32 : 104).withSizeKeepingCentre(narrow ? 32 : 104, 32));
    row.removeFromRight(6);
    folderButton.setBounds(row.removeFromRight(narrow ? 32 : 86).withSizeKeepingCentre(narrow ? 32 : 86, 32));

    if (low)
    {
        bounds.removeFromBottom(8);
        pictureArea = bounds;
        statusArea = bounds.reduced(8).removeFromBottom(34);
    }
    else
    {
        statusArea = bounds.removeFromBottom(36).withTrimmedLeft(4);
        pictureArea = bounds;
    }

    about.setBounds(getLocalBounds());
    settings.setBounds(getLocalBounds());
}

void DawCamAudioProcessorEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.eventComponent == this && logoArea.contains(e.getPosition()))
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

    menu.setLookAndFeel(&look);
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

    menu.setLookAndFeel(&look);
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
