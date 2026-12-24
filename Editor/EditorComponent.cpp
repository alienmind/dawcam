#include "EditorComponent.h"

#include "Edit/AudioAlign.h"
#include "Edit/EditRender.h"
#include "Edit/MediaIO.h"
#include "Theme.h"

namespace
{
    constexpr int panelWidth = 348;

    juce::String clock(double seconds)
    {
        const auto s = juce::jmax(0, (int) seconds);
        return juce::String::formatted("%d:%02d", s / 60, s % 60);
    }

    /** Runs one job off the message thread. */
    class Job : public juce::Thread
    {
    public:
        explicit Job(std::function<void()> work) : juce::Thread("DawCam editor job"), fn(std::move(work)) {}
        void run() override { fn(); }

    private:
        std::function<void()> fn;
    };

    std::atomic<double> workProgress { 0.0 };
}

//==============================================================================
Preview::Preview(FramePlayer& p, Edit::Settings& s, juce::Image& o) : player(p), settings(s), overlay(o) {}

juce::Rectangle<float> Preview::pictureArea() const
{
    const auto info = player.getInfo();
    if (! info.open || info.width <= 0 || info.height <= 0)
        return getLocalBounds().toFloat();
    return juce::RectanglePlacement(juce::RectanglePlacement::centred)
        .appliedTo(juce::Rectangle<float>((float) info.width, (float) info.height), getLocalBounds().toFloat());
}

void Preview::paint(juce::Graphics& g)
{
    const auto info = player.getInfo();
    const auto frame = player.getFrame();
    const auto area = pictureArea();

    if (! info.open)
    {
        ui::drawCard(g, getLocalBounds().toFloat());
        ui::drawViewfinder(g, getLocalBounds().toFloat().reduced(18.0f), info.error.isNotEmpty() ? ui::amber : ui::cyan);
        g.setColour(info.error.isNotEmpty() ? ui::amber : ui::text);
        g.setFont(ui::font(16.0f, ui::Weight::semiBold));
        g.drawFittedText(info.error.isNotEmpty() ? info.error : "Open a take, or drop an MP4 here",
                         getLocalBounds().reduced(50, 40), juce::Justification::centred, 3);
        return;
    }

    g.fillAll(juce::Colours::black);

    if (frame.isValid())
        g.drawImage(frame, area, juce::RectanglePlacement::stretchToFit);

    const auto t = player.getFrameTime();
    const auto opacity = Edit::overlayOpacity(settings, t, info.duration);
    // Out of their time the overlays are still shown faintly, so they can be placed anywhere.
    const auto shownOpacity = opacity > 0.0f ? opacity : 0.35f;
    Edit::drawOverlays(g, area, settings, overlay, shownOpacity);

    if (opacity <= 0.0f || dragging != Dragging::none)
    {
        g.setColour(ui::cyan);
        if (settings.titleOn && settings.title.trim().isNotEmpty())
            g.drawRect(Edit::titleBounds(area, settings), 1.0f);
        if (overlay.isValid())
            g.drawRect(Edit::imageBounds(area, settings, overlay), 1.0f);
    }

    const auto level = Edit::fadeLevel(settings, t, info.duration);
    if (level < 1.0f)
    {
        g.setColour(juce::Colours::black.withAlpha(1.0f - level));
        g.fillRect(area);
    }
}

void Preview::mouseDown(const juce::MouseEvent& e)
{
    const auto area = pictureArea();
    const auto p = e.position;
    dragging = Dragging::none;
    if (settings.titleOn && settings.title.trim().isNotEmpty() && Edit::titleBounds(area, settings).contains(p))
    {
        dragging = Dragging::title;
        grabOffset = p - Edit::titleBounds(area, settings).getCentre();
    }
    else if (overlay.isValid() && Edit::imageBounds(area, settings, overlay).contains(p))
    {
        dragging = Dragging::image;
        grabOffset = p - Edit::imageBounds(area, settings, overlay).getCentre();
    }
    repaint();
}

void Preview::mouseDrag(const juce::MouseEvent& e)
{
    if (dragging == Dragging::none)
        return;
    const auto area = pictureArea();
    const auto c = e.position - grabOffset;
    const juce::Point<float> rel(juce::jlimit(0.0f, 1.0f, (c.x - area.getX()) / area.getWidth()),
                                 juce::jlimit(0.0f, 1.0f, (c.y - area.getY()) / area.getHeight()));
    (dragging == Dragging::title ? settings.titleCentre : settings.imageCentre) = rel;
    repaint();
    if (onMoved != nullptr)
        onMoved();
}

void Preview::mouseUp(const juce::MouseEvent&)
{
    dragging = Dragging::none;
    repaint();
}

//==============================================================================
EditorComponent::EditorComponent()
{
    player.onFrame = [this] { frameArrived(); };
    addAndMakeVisible(preview);

    addAndMakeVisible(playButton);
    playButton.onClick = [this]
    {
        if (! player.getInfo().open)
            return;
        if (! player.isPlaying() && player.getFrameTime() >= player.getInfo().duration - 0.1)
            player.seek(0.0);
        player.setPlaying(! player.isPlaying());
        updateControls();
    };
    addAndMakeVisible(position);
    position.setRange(0.0, 1.0);
    position.onValueChange = [this]
    {
        if (position.isMouseButtonDown())
        {
            player.setPlaying(false);
            player.seek(position.getValue());
        }
    };
    addAndMakeVisible(timeLabel);
    timeLabel.setFont(ui::font(13.0f, ui::Weight::semiBold));
    timeLabel.setJustificationType(juce::Justification::centredRight);

    addAndMakeVisible(openButton);
    openButton.onClick = [this] { chooseTake(); };
    addAndMakeVisible(fileLabel);
    fileLabel.setFont(ui::font(13.0f));
    fileLabel.setMinimumHorizontalScale(1.0f);

    for (auto* h : { &titleHeading, &pictureHeading, &whenHeading, &fadeHeading, &soundHeading })
    {
        h->setFont(ui::titleFont());
        h->setColour(juce::Label::textColourId, ui::dim);
        h->setBorderSize({});
        addAndMakeVisible(*h);
    }

    auto onChange = [this] { preview.repaint(); };

    addAndMakeVisible(titleOn);
    titleOn.onClick = [this, onChange] { settings.titleOn = titleOn.getToggleState(); onChange(); };
    addAndMakeVisible(titleText);
    titleText.setFont(ui::font(13.0f));
    titleText.setJustification(juce::Justification::centredLeft);
    titleText.setIndents(8, 0);
    titleText.onTextChange = [this, onChange] { settings.title = titleText.getText(); onChange(); };
    addAndMakeVisible(titleSize);
    titleSize.setRange(3.0, 25.0, 0.5);
    titleSize.setTextValueSuffix(" %");
    titleSize.onValueChange = [this, onChange] { settings.titleHeight = (float) titleSize.getValue() / 100.0f; onChange(); };

    addAndMakeVisible(pictureButton);
    pictureButton.onClick = [this] { choosePicture(); };
    addAndMakeVisible(pictureRemove);
    pictureRemove.onClick = [this, onChange]
    {
        settings.image = {};
        overlay = {};
        updateControls();
        onChange();
    };
    addAndMakeVisible(pictureSize);
    pictureSize.setRange(5.0, 100.0, 1.0);
    pictureSize.setTextValueSuffix(" %");
    pictureSize.onValueChange = [this, onChange] { settings.imageWidth = (float) pictureSize.getValue() / 100.0f; onChange(); };

    addAndMakeVisible(atIntro);
    atIntro.onClick = [this, onChange] { settings.atIntro = atIntro.getToggleState(); onChange(); };
    addAndMakeVisible(atOutro);
    atOutro.onClick = [this, onChange] { settings.atOutro = atOutro.getToggleState(); onChange(); };
    addAndMakeVisible(overlaySeconds);
    overlaySeconds.setRange(1.0, 15.0, 0.5);
    overlaySeconds.setTextValueSuffix(" s on screen");
    overlaySeconds.onValueChange = [this, onChange] { settings.overlaySeconds = overlaySeconds.getValue(); onChange(); };

    for (auto* f : { &fadeIn, &fadeOut })
    {
        addAndMakeVisible(*f);
        f->setRange(0.0, 5.0, 0.25);
    }
    fadeIn.setTextValueSuffix(" s in");
    fadeOut.setTextValueSuffix(" s out");
    fadeIn.onValueChange = [this, onChange] { settings.fadeInSeconds = fadeIn.getValue(); onChange(); };
    fadeOut.onValueChange = [this, onChange] { settings.fadeOutSeconds = fadeOut.getValue(); onChange(); };

    addAndMakeVisible(soundLabel);
    soundLabel.setFont(ui::font(12.5f));
    soundLabel.setBorderSize({});
    soundLabel.setMinimumHorizontalScale(0.6f);
    addAndMakeVisible(soundButton);
    soundButton.onClick = [this] { chooseAudio(); };
    addAndMakeVisible(soundReset);
    soundReset.onClick = [this]
    {
        settings.replacementAudio = {};
        updateControls();
    };
    addAndMakeVisible(offsetLabel);
    offsetLabel.setFont(ui::font(12.5f));
    offsetLabel.setColour(juce::Label::textColourId, ui::dim);
    offsetLabel.setBorderSize({});
    addAndMakeVisible(offset);
    offset.setRange(-3600.0, 3600.0, 0.001);
    offset.setNumDecimalPlacesToDisplay(3);
    offset.onValueChange = [this] { settings.replacementOffsetSeconds = offset.getValue(); };
    addAndMakeVisible(alignButton);
    alignButton.onClick = [this] { findAudioOffset(); };
    addAndMakeVisible(lossless);
    lossless.onClick = [this] { settings.losslessAudio = lossless.getToggleState(); };

    addAndMakeVisible(renderButton);
    ui::makeWriteButton(renderButton);
    renderButton.onClick = [this]
    {
        if (busy.load())
            abortWork = true;
        else
            render();
    };
    addAndMakeVisible(showButton);
    showButton.onClick = [this] { if (lastOutput.existsAsFile()) lastOutput.revealToUser(); };
    addAndMakeVisible(progress);
    progress.setPercentageDisplay(true);
    addAndMakeVisible(status);
    status.setFont(ui::font(12.5f));
    status.setBorderSize({});
    status.setJustificationType(juce::Justification::centredLeft);
    status.setMinimumHorizontalScale(1.0f);

    // The settings' defaults into the controls.
    titleOn.setToggleState(settings.titleOn, juce::dontSendNotification);
    titleSize.setValue(settings.titleHeight * 100.0, juce::dontSendNotification);
    pictureSize.setValue(settings.imageWidth * 100.0, juce::dontSendNotification);
    atIntro.setToggleState(settings.atIntro, juce::dontSendNotification);
    atOutro.setToggleState(settings.atOutro, juce::dontSendNotification);
    overlaySeconds.setValue(settings.overlaySeconds, juce::dontSendNotification);
    fadeIn.setValue(settings.fadeInSeconds, juce::dontSendNotification);
    fadeOut.setValue(settings.fadeOutSeconds, juce::dontSendNotification);

    setSize(1280, 760);
    updateControls();
    startTimerHz(20);
}

EditorComponent::~EditorComponent()
{
    abortWork = true;
    if (worker != nullptr)
        worker->stopThread(30000);
    player.onFrame = nullptr;
}

void EditorComponent::openTake(const juce::File& file)
{
    if (busy.load())
    {
        setStatus("Wait for the render to finish, or stop it", true);
        return;
    }
    take = file;
    settings.replacementAudio = {};
    settings.replacementOffsetSeconds = 0.0;
    const auto guessed = Edit::titleFromTakeName(file);
    settings.title = guessed.isNotEmpty() ? guessed : file.getFileNameWithoutExtension();
    titleText.setText(settings.title, juce::dontSendNotification);
    settings.losslessAudio = EditRender::findTakeAudio(file).lossless;
    lastOutput = {};
    progressValue = 0.0;
    player.open(file);
    setStatus({});
    updateControls();
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName("DawCam Editor - " + file.getFileName());
    if (onTakeOpened != nullptr)
        onTakeOpened(file);
}

void EditorComponent::frameArrived()
{
    const auto info = player.getInfo();
    if (info.open && position.getMaximum() != info.duration && info.duration > 0.0)
        position.setRange(0.0, info.duration);
    if (! info.open && info.error.isNotEmpty())
        setStatus(info.error, true);
    preview.repaint();
    updateControls();
}

void EditorComponent::timerCallback()
{
    const auto info = player.getInfo();
    const auto t = player.getFrameTime();
    if (! position.isMouseButtonDown())
        position.setValue(t, juce::dontSendNotification);
    timeLabel.setText(clock(t) + " / " + clock(info.duration), juce::dontSendNotification);
    if (busy.load())
        progressValue = workProgress.load();
    const auto label = player.isPlaying() ? "Pause" : "Play";
    if (playButton.getButtonText() != label)
        playButton.setButtonText(label);
}

void EditorComponent::updateControls()
{
    const bool open = player.getInfo().open;
    const bool idle = ! busy.load();
    for (auto* c : std::initializer_list<juce::Component*> { &playButton, &position, &titleOn, &titleText, &titleSize,
                                                             &pictureButton, &atIntro, &atOutro, &overlaySeconds, &fadeIn,
                                                             &fadeOut, &soundButton, &lossless })
        c->setEnabled(open && idle);
    openButton.setEnabled(idle);
    pictureRemove.setEnabled(open && idle && overlay.isValid());
    pictureSize.setEnabled(open && idle && overlay.isValid());

    const bool replaced = settings.replacementAudio != juce::File();
    soundReset.setEnabled(open && idle && replaced);
    offset.setEnabled(open && idle && replaced);
    offsetLabel.setEnabled(replaced);
    alignButton.setEnabled(open && idle && replaced);
    offset.setValue(settings.replacementOffsetSeconds, juce::dontSendNotification);
    lossless.setToggleState(settings.losslessAudio, juce::dontSendNotification);

    if (! open)
        soundLabel.setText({}, juce::dontSendNotification);
    else if (replaced)
        soundLabel.setText(settings.replacementAudio.getFileName(), juce::dontSendNotification);
    else
    {
        const auto a = EditRender::findTakeAudio(take);
        soundLabel.setText(a.lossless ? "The take's WAV (lossless)" : "The MP4's own sound", juce::dontSendNotification);
    }

    fileLabel.setText(take.getFileName(), juce::dontSendNotification);
    renderButton.setButtonText(busy.load() ? "Stop" : "Render");
    renderButton.setEnabled(open);
    showButton.setEnabled(idle && lastOutput.existsAsFile());
}

void EditorComponent::setStatus(const juce::String& text, bool isError)
{
    status.setText(text, juce::dontSendNotification);
    status.setColour(juce::Label::textColourId, isError ? ui::amber : ui::text);
}

void EditorComponent::chooseTake()
{
    chooser = std::make_unique<juce::FileChooser>("Open a take", take.exists() ? take.getParentDirectory() : juce::File(), "*.mp4");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc)
                         {
                             if (fc.getResult().existsAsFile())
                                 openTake(fc.getResult());
                         });
}

void EditorComponent::choosePicture()
{
    chooser = std::make_unique<juce::FileChooser>("Choose a picture (a PNG keeps its transparency)",
                                                  take.getParentDirectory(), "*.png;*.jpg;*.jpeg");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc)
                         {
                             const auto file = fc.getResult();
                             if (! file.existsAsFile())
                                 return;
                             auto image = juce::ImageFileFormat::loadFrom(file);
                             if (! image.isValid())
                             {
                                 setStatus("Cannot read " + file.getFileName(), true);
                                 return;
                             }
                             overlay = juce::SoftwareImageType().convert(image);
                             settings.image = file;
                             updateControls();
                             preview.repaint();
                         });
}

void EditorComponent::chooseAudio()
{
    chooser = std::make_unique<juce::FileChooser>("Use another recording of the same music",
                                                  take.getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.ogg");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc)
                         {
                             if (! fc.getResult().existsAsFile())
                                 return;
                             settings.replacementAudio = fc.getResult();
                             settings.replacementOffsetSeconds = 0.0;
                             settings.losslessAudio = ! fc.getResult().hasFileExtension("mp3;m4a;ogg");
                             updateControls();
                             findAudioOffset();
                         });
}

void EditorComponent::findAudioOffset()
{
    if (busy.load() || settings.replacementAudio == juce::File())
        return;
    busy = true;
    abortWork = false;
    workProgress = 0.0;
    setStatus("Finding where the take is in " + settings.replacementAudio.getFileName() + "...");
    updateControls();

    const auto takeAudio = EditRender::findTakeAudio(take);
    const auto other = settings.replacementAudio;
    juce::Component::SafePointer<EditorComponent> safe(this);

    if (worker != nullptr)
        worker->stopThread(1000);
    worker = std::make_unique<Job>([safe, takeAudio, other]
    {
        juce::AudioBuffer<float> a, b;
        double rateA = 0.0, rateB = 0.0;
        auto error = MediaIO::readAudio(takeAudio.file, a, rateA, takeAudio.startSeconds, 60.0);
        workProgress = 0.3;
        if (error.isEmpty())
            error = MediaIO::readAudio(other, b, rateB, 0.0, 30.0 * 60.0);
        workProgress = 0.6;
        AudioAlign::Match m;
        if (error.isEmpty())
        {
            m = AudioAlign::find(a, rateA, b, rateB);
            error = m.error;
        }
        workProgress = 1.0;

        juce::MessageManager::callAsync([safe, m, error]
        {
            if (safe == nullptr)
                return;
            auto& self = *safe;
            self.busy = false;
            if (error.isNotEmpty())
                self.setStatus("Could not match the sound: " + error, true);
            else if (m.correlation < 0.3)
                self.setStatus("No clear match (correlation " + juce::String(m.correlation, 2)
                               + "). Is it the same music? Set the start by hand.", true);
            else
            {
                self.settings.replacementOffsetSeconds = m.seconds;
                self.setStatus("Lined up: the video starts " + juce::String(m.seconds, 3) + " s into the file (match "
                               + juce::String(juce::roundToInt(m.correlation * 100.0)) + " %)");
            }
            self.updateControls();
        });
    });
    worker->startThread();
}

void EditorComponent::render()
{
    if (busy.load() || ! player.getInfo().open)
        return;
    player.setPlaying(false);
    busy = true;
    abortWork = false;
    workProgress = 0.0;
    const auto out = EditRender::defaultOutput(take);
    setStatus("Rendering " + out.getFileName() + "...");
    updateControls();

    const auto s = settings;
    const auto source = take;
    juce::Component::SafePointer<EditorComponent> safe(this);
    if (worker != nullptr)
        worker->stopThread(1000);
    worker = std::make_unique<Job>([safe, s, source, out, this]
    {
        const auto r = EditRender::render(s, source, out, [](double p) { workProgress = p; },
                                          [this] { return abortWork.load(); });
        juce::MessageManager::callAsync([safe, r, out]
        {
            if (safe == nullptr)
                return;
            auto& self = *safe;
            self.busy = false;
            if (r.ok)
            {
                self.lastOutput = out;
                self.progressValue = 1.0;
                self.setStatus("Saved " + out.getFileName() + "\n" + r.description);
            }
            else
            {
                self.progressValue = 0.0;
                self.setStatus("Not rendered: " + r.error, true);
            }
            self.updateControls();
        });
    });
    worker->startThread();
}

bool EditorComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    return files.size() == 1;
}

void EditorComponent::filesDropped(const juce::StringArray& files, int, int)
{
    const juce::File file(files[0]);
    if (file.hasFileExtension("mp4;mov;m4v"))
        openTake(file);
    else if (file.hasFileExtension("png;jpg;jpeg") && player.getInfo().open)
    {
        overlay = juce::SoftwareImageType().convert(juce::ImageFileFormat::loadFrom(file));
        settings.image = overlay.isValid() ? file : juce::File();
        updateControls();
        preview.repaint();
    }
    else if (player.getInfo().open)
    {
        settings.replacementAudio = file;
        settings.replacementOffsetSeconds = 0.0;
        updateControls();
        findAudioOffset();
    }
}

void EditorComponent::paint(juce::Graphics& g)
{
    g.fillAll(ui::background);
    for (const auto& card : cards)
        ui::drawCard(g, card.toFloat());
    g.setColour(ui::dim);
    g.setFont(ui::font(12.5f));
    for (const auto& caption : { titleSizeCaption, pictureSizeCaption })
        g.drawText("Size", caption, juce::Justification::centredLeft);
    if (status.getText().isEmpty())
        g.drawFittedText(take == juce::File() ? "Open a take to start" : "Drag the title or the picture to place it, then press Render",
                         status.getBounds(), juce::Justification::centredLeft, 2, 1.0f);
}

void EditorComponent::resized()
{
    cards.clear();
    auto area = getLocalBounds().reduced(12, 0).withTrimmedBottom(12);
    layoutPanel(area.removeFromRight(panelWidth));
    area.removeFromRight(12);

    auto top = area.removeFromTop(32);
    openButton.setBounds(top.removeFromLeft(130));
    fileLabel.setBounds(top.withTrimmedLeft(8));
    area.removeFromTop(8);

    // What the window is for: the render, its progress and its result.
    auto action = area.removeFromBottom(76);
    cards.push_back(action);
    action = action.reduced(14, 0);
    renderButton.setBounds(action.removeFromRight(132).withSizeKeepingCentre(132, 44));
    action.removeFromRight(10);
    showButton.setBounds(action.removeFromRight(118).withSizeKeepingCentre(118, 32));
    action.removeFromRight(14);
    action.reduce(0, 8);
    progress.setBounds(action.removeFromBottom(18));
    status.setBounds(action);

    area.removeFromBottom(8);
    auto transport = area.removeFromBottom(32);
    area.removeFromBottom(8);
    playButton.setBounds(transport.removeFromLeft(80));
    timeLabel.setBounds(transport.removeFromRight(100));
    position.setBounds(transport.reduced(8, 0));
    preview.setBounds(area);
}

void EditorComponent::layoutPanel(juce::Rectangle<int> area)
{
    // At the smallest window everything just fits. A taller one gives the rows more room.
    constexpr int tightHeight = 530, roomyHeight = 640;
    const auto roomy = juce::jlimit(0.0f, 1.0f, (float) (area.getHeight() - tightHeight) / (float) (roomyHeight - tightHeight));
    const auto pad = 7 + juce::roundToInt(roomy * 5.0f), gap = 5 + juce::roundToInt(roomy * 3.0f);
    const auto rowHeight = 26 + juce::roundToInt(roomy * 3.0f);

    juce::Rectangle<int> card;
    const auto begin = [&](int rows, int extra = 0)
    {
        const auto r = area.removeFromTop(2 * pad + 22 + rows * (gap + rowHeight) + extra);
        area.removeFromTop(8);
        cards.push_back(r);
        card = r.reduced(14, pad);
        return card.removeFromTop(22);
    };
    // A switch at the right end of a card's title.
    const auto switchAt = [](juce::Rectangle<int>& r, juce::ToggleButton& b)
    {
        b.setBounds(r.removeFromRight(37 + juce::GlyphArrangement::getStringWidthInt(ui::font(12.5f), b.getButtonText())));
        r.removeFromRight(14);
    };
    const auto row = [&] { card.removeFromTop(gap); return card.removeFromTop(rowHeight); };
    const auto captioned = [&](juce::Rectangle<int>& caption, juce::Slider& slider)
    {
        auto r = row();
        caption = r.removeFromLeft(40);
        slider.setBounds(r);
    };

    auto head = begin(2);
    switchAt(head, titleOn);
    titleHeading.setBounds(head);
    titleText.setBounds(row());
    captioned(titleSizeCaption, titleSize);

    pictureHeading.setBounds(begin(2));
    {
        auto r = row();
        pictureRemove.setBounds(r.removeFromRight(90));
        pictureButton.setBounds(r.withTrimmedRight(8));
    }
    captioned(pictureSizeCaption, pictureSize);

    head = begin(1);
    switchAt(head, atOutro);
    switchAt(head, atIntro);
    whenHeading.setBounds(head);
    overlaySeconds.setBounds(row());

    fadeHeading.setBounds(begin(1));
    {
        auto r = row();
        fadeIn.setBounds(r.removeFromLeft(r.getWidth() / 2 - 4));
        fadeOut.setBounds(r.withTrimmedLeft(8));
    }

    head = begin(2, 20);
    switchAt(head, lossless);
    soundHeading.setBounds(head);
    soundLabel.setBounds(card.removeFromTop(20));
    {
        auto r = row();
        soundReset.setBounds(r.removeFromRight(120));
        soundButton.setBounds(r.withTrimmedRight(8));
    }
    {
        auto r = row();
        offsetLabel.setBounds(r.removeFromLeft(84));
        alignButton.setBounds(r.removeFromRight(70));
        offset.setBounds(r.withTrimmedRight(8));
    }
}
