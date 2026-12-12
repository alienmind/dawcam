#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const juce::Identifier folderProperty { "outputFolder" };
    const juce::Identifier cameraProperty { "camera" };
    const juce::Identifier followSetProperty { "followLiveSet" };
    const juce::Identifier saveMp4Property { "saveMp4" };
    const juce::Identifier keepLosslessProperty { "keepLosslessAudio" };
    const juce::Identifier mp4AudioProperty { "mp4Audio" };          // 0 AAC, 1 ALAC
    const juce::Identifier videoQualityProperty { "videoQuality" };  // 0 standard, 1 high, 2 max
}

juce::AudioProcessorValueTreeState::ParameterLayout LiveCamAudioProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { recId, 1 }, "Rec", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { autoRecId, 1 }, "AutoRec", true));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { followId, 1 }, "AutoRec follows",
                                                            juce::StringArray { "Record", "Play" }, 1));
    return layout;
}

LiveCamAudioProcessor::LiveCamAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "LiveCam", createLayout())
{
    for (auto* id : { recId, autoRecId, followId })
    {
        parameters.addParameterListener(id, this);
        parameterChanged(id, parameters.getRawParameterValue(id)->load());
    }

    recorder.setHostIsLive(juce::PluginHostType().isAbletonLive());

    // The camera is not touched here: it opens in editorOpened().
}

LiveCamAudioProcessor::~LiveCamAudioProcessor()
{
    for (auto* id : { recId, autoRecId, followId })
        parameters.removeParameterListener(id, this);

    recorder.shutdown();
}

void LiveCamAudioProcessor::parameterChanged(const juce::String& id, float value)
{
    // Can run on the audio thread: only atomics are set here.
    if (id == recId)
        recorder.setManual(value >= 0.5f);
    else if (id == autoRecId)
        recorder.setAutoRec(value >= 0.5f);
    else if (id == followId)
        recorder.setFollow(juce::roundToInt(value) == 1 ? Recorder::Follow::play : Recorder::Follow::record);
}

void LiveCamAudioProcessor::prepareToPlay(double sampleRate, int)
{
    audioCapture.prepare(sampleRate, getMainBusNumInputChannels());
}

void LiveCamAudioProcessor::releaseResources() {}

bool LiveCamAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    return in == layouts.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void LiveCamAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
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

juce::AudioProcessorEditor* LiveCamAudioProcessor::createEditor()
{
    return new LiveCamAudioProcessorEditor(*this);
}

void LiveCamAudioProcessor::setOutputFolder(const juce::File& folder)
{
    recorder.setFolder(folder);
    recorder.setFollowLiveSet(false);   // a folder chosen by hand wins over the set's folder
}

void LiveCamAudioProcessor::setFollowLiveSet(bool on)
{
    recorder.setFollowLiveSet(on);
}

void LiveCamAudioProcessor::selectCamera(const juce::String& name)
{
    selectedCamera = name;
    if (editorIsOpen)
        videoCapture.open(name);
}

void LiveCamAudioProcessor::setVideoQuality(VideoCapture::Quality q)
{
    videoQuality = q;
    videoCapture.setQuality(q);
}

void LiveCamAudioProcessor::editorOpened()
{
    JUCE_ASSERT_MESSAGE_THREAD
    editorIsOpen = true;
    videoCapture.open(selectedCamera);
    recorder.setEditorOpen(true);
}

void LiveCamAudioProcessor::editorClosed()
{
    JUCE_ASSERT_MESSAGE_THREAD
    editorIsOpen = false;
    recorder.setEditorOpen(false);
    videoCapture.close();

    // A window closed mid-take must not resume recording when it is opened again.
    if (auto* rec = parameters.getParameter(recId))
        if (rec->getValue() >= 0.5f)
            rec->setValueNotifyingHost(0.0f);
}

juce::String LiveCamAudioProcessor::getSelectedCamera() const
{
    return selectedCamera;
}

void LiveCamAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    state.setProperty(folderProperty, recorder.getFolder().getFullPathName(), nullptr);
    state.setProperty(followSetProperty, recorder.getFollowLiveSet(), nullptr);
    state.setProperty(cameraProperty, selectedCamera, nullptr);
    state.setProperty(saveMp4Property, recorder.getSaveMp4(), nullptr);
    state.setProperty(keepLosslessProperty, recorder.getKeepLosslessAudio(), nullptr);
    state.setProperty(mp4AudioProperty, (int) recorder.getMp4AudioCodec(), nullptr);
    state.setProperty(videoQualityProperty, (int) videoQuality, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void LiveCamAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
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

    // A set saved while recording must not start recording the moment it loads.
    if (auto* rec = parameters.getParameter(recId))
        rec->setValueNotifyingHost(0.0f);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LiveCamAudioProcessor();
}
