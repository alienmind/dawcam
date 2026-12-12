#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "AudioCapture.h"
#include "Recorder.h"
#include "VideoCapture.h"

class LiveCamAudioProcessor : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener
{
public:
    LiveCamAudioProcessor();
    ~LiveCamAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    /** Message thread. Remembered in the plugin state. */
    void setOutputFolder(const juce::File& folder);
    void setFollowLiveSet(bool on);
    void selectCamera(const juce::String& name);
    juce::String getSelectedCamera() const;

    /** Settings panel. Remembered in the plugin state. */
    void setVideoQuality(VideoCapture::Quality q);
    VideoCapture::Quality getVideoQuality() const { return videoQuality; }

    /** Called by the editor's constructor and destructor. The camera is only open, and
        recording only possible, while the editor is on screen. */
    void editorOpened();
    void editorClosed();

    juce::AudioProcessorValueTreeState parameters;

    // Declaration order is destruction order in reverse: the recorder goes first, while the
    // audio writer and the camera thread can still finish its take.
    AudioCapture audioCapture;
    VideoCapture videoCapture;
    Recorder recorder { audioCapture, &videoCapture };

    static constexpr const char* recId = "rec";
    static constexpr const char* autoRecId = "autoRec";
    static constexpr const char* followId = "follow";

private:
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::String selectedCamera;  // message thread
    bool editorIsOpen = false;    // message thread
    VideoCapture::Quality videoQuality = VideoCapture::Quality::high;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LiveCamAudioProcessor)
};
