#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SessionLog.h"

namespace
{
    const juce::Identifier folderProperty { "outputFolder" };
    const juce::Identifier cameraProperty { "camera" };
    const juce::Identifier followSetProperty { "followLiveSet" };
    const juce::Identifier saveMp4Property { "saveMp4" };
    const juce::Identifier keepLosslessProperty { "keepLosslessAudio" };
    const juce::Identifier mp4AudioProperty { "mp4Audio" };          // 0 AAC, 1 ALAC
    const juce::Identifier videoQualityProperty { "videoQuality" };  // 0 standard, 1 high, 2 max
    const juce::Identifier recordInBackgroundProperty { "recordInBackground" };
    const juce::Identifier openTakesInEditorProperty { "openTakesInEditor" };

    // Background AutoRec: how often the message thread looks at the transport, and how long
    // the camera stays open after a take, so a quick stop and play does not reopen it.
    constexpr int backgroundPollMs = 50;
    constexpr juce::uint32 backgroundLingerMs = 3000;
}

juce::AudioProcessorValueTreeState::ParameterLayout DawCamAudioProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { recId, 1 }, "Rec", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { autoRecId, 1 }, "AutoRec", true));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { followId, 1 }, "AutoRec follows",
                                                            juce::StringArray { "Record", "Play" }, 1));
    return layout;
}

DawCamAudioProcessor::DawCamAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "DawCam", createLayout())
{
    for (auto* id : { recId, autoRecId, followId })
    {
        parameters.addParameterListener(id, this);
        parameterChanged(id, parameters.getRawParameterValue(id)->load());
    }

    recorder.setHostIsLive(juce::PluginHostType().isAbletonLive());
    SessionLog::instanceCreated();

    // The camera is not touched here: it opens in editorOpened(), or in timerCallback() when
    // AutoRec fires with the window closed and the user allowed that in Settings.
    startTimer(backgroundPollMs);
}

DawCamAudioProcessor::~DawCamAudioProcessor()
{
    stopTimer();
    for (auto* id : { recId, autoRecId, followId })
        parameters.removeParameterListener(id, this);

    recorder.shutdown();
    if (backgroundOn)
        videoCapture.close();
    SessionLog::instanceDestroyed();
}

void DawCamAudioProcessor::parameterChanged(const juce::String& id, float value)
{
    // Can run on the audio thread: only atomics are set here.
    if (id == recId)
        recorder.setManual(value >= 0.5f);
    else if (id == autoRecId)
        recorder.setAutoRec(value >= 0.5f);
    else if (id == followId)
        recorder.setFollow(juce::roundToInt(value) == 1 ? Recorder::Follow::play : Recorder::Follow::record);
}

void DawCamAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    SessionLog::write("prepareToPlay " + juce::String(sampleRate, 0) + " Hz, " + juce::String(samplesPerBlock) + " samples, "
                      + juce::String(getMainBusNumInputChannels()) + " ch");
    audioCapture.prepare(sampleRate, getMainBusNumInputChannels());
}

void DawCamAudioProcessor::releaseResources() {}

bool DawCamAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    return in == layouts.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void DawCamAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // The buffer is never written: input and output are the same channels, so the signal
    // passes through untouched.
    bool hasPlayHead = false, playing = false, recording = false;
    juce::int64 hostSample = -1;

    if (auto* hostPlayHead = getPlayHead())
    {
        if (const auto position = hostPlayHead->getPosition())
        {
            hasPlayHead = true;
            playing = position->getIsPlaying();
            recording = position->getIsRecording();
            if (const auto samples = position->getTimeInSamples())
                hostSample = *samples;
        }
    }

    recorder.setTransport(hasPlayHead, playing, recording);

    const auto channels = juce::jmin(buffer.getNumChannels(), getTotalNumInputChannels());
    audioCapture.push(buffer.getArrayOfReadPointers(), channels, buffer.getNumSamples(), hostSample);
}

juce::AudioProcessorEditor* DawCamAudioProcessor::createEditor()
{
    return new DawCamAudioProcessorEditor(*this);
}

void DawCamAudioProcessor::setOutputFolder(const juce::File& folder)
{
    recorder.setFolder(folder);
    recorder.setFollowLiveSet(false);   // a folder chosen by hand wins over the set's folder
}

void DawCamAudioProcessor::setFollowLiveSet(bool on)
{
    recorder.setFollowLiveSet(on);
}

void DawCamAudioProcessor::selectCamera(const juce::String& name)
{
    selectedCamera = name;
    if (editorIsOpen)
        videoCapture.open(name);
}

void DawCamAudioProcessor::setVideoQuality(VideoCapture::Quality q)
{
    videoQuality = q;
    videoCapture.setQuality(q);
}

void DawCamAudioProcessor::editorOpened()
{
    JUCE_ASSERT_MESSAGE_THREAD
    editorIsOpen = true;
    SessionLog::write("editor opened, camera " + (selectedCamera.isNotEmpty() ? selectedCamera : juce::String("(first)")));

    // A background take keeps going: opening the camera again would end it.
    if (! (backgroundOn && videoCapture.isOpen()))
        videoCapture.open(selectedCamera);
    recorder.setEditorOpen(true);
    recorder.setBackgroundActive(false);
    backgroundOn = false;
    backgroundRefused = false;
    backgroundIdleSince = 0;
}

void DawCamAudioProcessor::editorClosed()
{
    JUCE_ASSERT_MESSAGE_THREAD
    editorIsOpen = false;
    SessionLog::write("editor closed");

    // A window closed mid-take must not resume recording when it is opened again.
    if (auto* rec = parameters.getParameter(recId))
        if (rec->getValue() >= 0.5f)
            rec->setValueNotifyingHost(0.0f);

    // An AutoRec take running when the window closes goes on in the background if allowed.
    const bool keep = recorder.getRecordInBackground() && recorder.autoRecWantsTake()
                   && recorder.hasChosenFolder();
    if (keep)
    {
        SessionLog::write("background AutoRec: keeps the running take");
        backgroundOn = true;
        backgroundIdleSince = 0;
        recorder.setBackgroundActive(true);
        recorder.setEditorOpen(false);
        return;
    }

    recorder.setEditorOpen(false);
    videoCapture.close();
}

void DawCamAudioProcessor::timerCallback()
{
    if (editorIsOpen)
        return;

    const bool wanted = recorder.getRecordInBackground() && recorder.autoRecWantsTake();

    if (wanted)
    {
        backgroundIdleSince = 0;
        if (backgroundOn || backgroundRefused)
            return;

        // Reads Live's log, so only once per transport run.
        if (! recorder.hasChosenFolder())
        {
            backgroundRefused = true;
            recorder.reportBackgroundRefused();
            return;
        }

        SessionLog::write("background AutoRec: opening the camera");
        // The camera first: a take that starts before it is open gets no video.
        if (recorder.getSaveMp4())
            videoCapture.open(selectedCamera);
        backgroundOn = true;
        recorder.setBackgroundActive(true);
        return;
    }

    backgroundRefused = false;
    if (! backgroundOn || recorder.getStatus().recording)
        return;

    const auto now = juce::Time::getMillisecondCounter();
    if (backgroundIdleSince == 0)
        backgroundIdleSince = now;
    else if (now - backgroundIdleSince >= backgroundLingerMs)
        stopBackground();
}

void DawCamAudioProcessor::stopBackground()
{
    SessionLog::write("background AutoRec: closing the camera");
    recorder.setBackgroundActive(false);
    backgroundOn = false;
    backgroundIdleSince = 0;
    // Finalizes a take the camera thread is still closing; the file is kept.
    if (videoCapture.isOpen())
        videoCapture.close();
}

juce::String DawCamAudioProcessor::getSelectedCamera() const
{
    return selectedCamera;
}

void DawCamAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    state.setProperty(folderProperty, recorder.getFolder().getFullPathName(), nullptr);
    state.setProperty(followSetProperty, recorder.getFollowLiveSet(), nullptr);
    state.setProperty(cameraProperty, selectedCamera, nullptr);
    state.setProperty(saveMp4Property, recorder.getSaveMp4(), nullptr);
    state.setProperty(keepLosslessProperty, recorder.getKeepLosslessAudio(), nullptr);
    state.setProperty(mp4AudioProperty, (int) recorder.getMp4AudioCodec(), nullptr);
    state.setProperty(videoQualityProperty, (int) videoQuality, nullptr);
    state.setProperty(recordInBackgroundProperty, recorder.getRecordInBackground(), nullptr);
    state.setProperty(openTakesInEditorProperty, recorder.getOpenTakesInEditor(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void DawCamAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName(parameters.state.getType()))
        return;

    const auto state = juce::ValueTree::fromXml(*xml);
    parameters.replaceState(state);

    const auto folder = state.getProperty(folderProperty).toString();
    if (juce::File::isAbsolutePath(folder))
        recorder.setFolder(juce::File(folder));
    recorder.setFollowLiveSet((bool) state.getProperty(followSetProperty, true));

    const auto camera = state.getProperty(cameraProperty).toString();
    // Only remembered: the camera opens when the editor does.
    if (camera.isNotEmpty())
        selectedCamera = camera;

    recorder.setSaveMp4((bool) state.getProperty(saveMp4Property, true));
    recorder.setKeepLosslessAudio((bool) state.getProperty(keepLosslessProperty, false));
    recorder.setMp4AudioCodec((int) state.getProperty(mp4AudioProperty, 0) == 1 ? Muxer::AudioCodec::alac
                                                                                 : Muxer::AudioCodec::aac);
    setVideoQuality((VideoCapture::Quality) juce::jlimit(0, 2, (int) state.getProperty(videoQualityProperty, 1)));
    recorder.setRecordInBackground((bool) state.getProperty(recordInBackgroundProperty, false));
    recorder.setOpenTakesInEditor((bool) state.getProperty(openTakesInEditorProperty, false));

    // A set saved while recording must not start recording the moment it loads.
    if (auto* rec = parameters.getParameter(recId))
        rec->setValueNotifyingHost(0.0f);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DawCamAudioProcessor();
}
