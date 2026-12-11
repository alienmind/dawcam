#include "PluginEditor.h"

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
    : closeButton("Close", paintClose)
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

    auto area = getLocalBounds().withSizeKeepingCentre(getWidth(), 150);

    g.setColour(juce::Colours::white);
    g.setFont(uiFont(18.0f, true));
    g.drawText("LiveCam", area.removeFromTop(24), juce::Justification::centred);

    g.setColour(juce::Colours::white.withAlpha(0.4f));
    g.setFont(uiFont(10.0f, true));
    g.drawText("VST3", area.removeFromTop(16), juce::Justification::centred);

    area.removeFromTop(8);
    g.setColour(juce::Colours::white.withAlpha(0.12f));
    g.fillRect(area.removeFromTop(1).withSizeKeepingCentre(40, 1));

    area.removeFromTop(36);  // link
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.setFont(uiFont(11.0f));
    g.drawText("v" LIVECAM_VERSION " - (c) AlienMind", area.removeFromTop(16), juce::Justification::centred);
    g.drawText("Video: MP4 (H.264)   Audio: WAV (32-bit float)", area.removeFromTop(16), juce::Justification::centred);
}

void AboutPanel::resized()
{
    closeButton.setBounds(getWidth() - 30, 8, 22, 22);
    const auto top = getHeight() / 2 - 75 + 24 + 16 + 8 + 1 + 6;
    link.setBounds(getLocalBounds().withSizeKeepingCentre(200, 24).withY(top));
}

//==============================================================================
LiveCamAudioProcessorEditor::LiveCamAudioProcessorEditor(LiveCamAudioProcessor& p)
    : AudioProcessorEditor(&p),
      processor(p),
      switchButton("Switch camera", paintSwitch),
      folderButton("Output folder", paintFolder)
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
        processor.parameters, LiveCamAudioProcessor::recId, recButton);
    autoRecAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, LiveCamAudioProcessor::autoRecId, autoRecToggle);
    followAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.parameters, LiveCamAudioProcessor::followId, followBox);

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

LiveCamAudioProcessorEditor::~LiveCamAudioProcessorEditor()
{
    processor.editorClosed();
    processor.videoCapture.setPreviewWanted(false);
}

juce::String LiveCamAudioProcessorEditor::statusText(const Recorder::Status& s) const
{
    if (s.recording)
        return s.automatic ? "REC (AutoRec)" : "REC";

    if (s.message != "Ready")
        return s.message;

    if (processor.parameters.getRawParameterValue(LiveCamAudioProcessor::autoRecId)->load() < 0.5f)
        return "Ready";

    if (! s.hasPlayHead)
        return "Ready - no host transport, use Rec";

    const auto followPlay = juce::roundToInt(processor.parameters.getRawParameterValue(LiveCamAudioProcessor::followId)->load()) == 1;
    return followPlay ? "Ready - AutoRec starts on Play" : "Ready - AutoRec starts on host Record";
}

void LiveCamAudioProcessorEditor::timerCallback()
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
                                ? juce::String("Output: <Live set folder>/LiveCam (falls back to ")
                                      + processor.recorder.getFolder().getFullPathName() + ")"
                                : "Output folder: " + processor.recorder.getFolder().getFullPathName());

    if (needsRepaint)
        repaint();
}

void LiveCamAudioProcessorEditor::paint(juce::Graphics& g)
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
    g.drawText("LiveCam", titleArea, juce::Justification::centredLeft);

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

void LiveCamAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    if (status.recording && ! about.isVisible())
    {
        g.setColour(recRed);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 6.0f, 2.0f);
    }
}

void LiveCamAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds();

    auto top = bounds.removeFromTop(30).reduced(10, 0);
    titleArea = top.removeFromLeft(70);
    switchButton.setBounds(top.removeFromRight(22).withSizeKeepingCentre(22, 22));
    top.removeFromRight(6);
    cameraLabel.setBounds(top.removeFromRight(juce::jmin(260, top.getWidth())));

    auto row = bounds.removeFromBottom(40).reduced(8, 8);
    folderButton.setBounds(row.removeFromLeft(24));
    row.removeFromLeft(6);
    recButton.setBounds(row.removeFromRight(64));
    row.removeFromRight(6);
    followBox.setBounds(row.removeFromRight(72));
    row.removeFromRight(2);
    autoRecToggle.setBounds(row.removeFromRight(78));
    row.removeFromRight(6);
    statusArea = row;

    about.setBounds(getLocalBounds());
}

void LiveCamAudioProcessorEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.eventComponent == this && titleArea.contains(e.getPosition()))
        about.setVisible(true);
}

void LiveCamAudioProcessorEditor::mouseUp(const juce::MouseEvent& e)
{
    if (e.eventComponent == &cameraLabel && cameraLabel.isEnabled() && ! e.mouseWasDraggedSinceMouseDown())
        showCameraMenu();
}

void LiveCamAudioProcessorEditor::chooseFolder()
{
    juce::PopupMenu menu;
    const bool following = processor.recorder.getFollowLiveSet();
    const auto setFolder = processor.recorder.resolveFolder();
    menu.addItem(1, "Next to the Live set (" + (following ? setFolder.getFullPathName() : juce::String("<set>/LiveCam")) + ")", true, following);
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

void LiveCamAudioProcessorEditor::launchFolderChooser()
{
    chooser = std::make_unique<juce::FileChooser>("Choose the LiveCam output folder", processor.recorder.getFolder());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [this](const juce::FileChooser& fc)
                         {
                             const auto result = fc.getResult();
                             if (result != juce::File())
                                 processor.setOutputFolder(result);
                         });
}

void LiveCamAudioProcessorEditor::showCameraMenu()
{
    processor.videoCapture.refreshDevices();
    const auto names = processor.videoCapture.getDeviceNames();

    juce::PopupMenu menu;
    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, names[i], true, names[i] == cameraName);
    if (names.isEmpty())
        menu.addItem(-1, "No camera found", false, false);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&cameraLabel),
                       [safe = juce::Component::SafePointer<LiveCamAudioProcessorEditor>(this), names](int result)
                       {
                           if (safe != nullptr && result > 0 && result <= names.size())
                               safe->processor.selectCamera(names[result - 1]);
                       });
}

void LiveCamAudioProcessorEditor::nextCamera()
{
    const auto names = processor.videoCapture.getDeviceNames();
    if (names.size() < 2)
        return;

    const auto index = names.indexOf(cameraName);
    processor.selectCamera(names[(index + 1) % names.size()]);
}
