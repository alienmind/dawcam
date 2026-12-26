// DawCamSnapshot: draws the plugin window and DawCam Editor to PNG files, with a made-up picture.
// It opens no camera, no audio device and no window on the screen, and writes neither the session
// log nor the settings of DawCam Editor.
//
// Usage: DawCamSnapshot <output folder> [name]     name draws only the states that contain it

#include <juce_gui_basics/juce_gui_basics.h>

// The app's window class lives in Main.cpp. Take it without the program's entry point.
#undef START_JUCE_APPLICATION
#define START_JUCE_APPLICATION(x)
#include "../Editor/Main.cpp"

#include "Edit/MediaIO.h"
#include "PluginEditor.h"
#include "SnapshotFakes.h"
#include "Theme.h"

#include <iostream>

namespace
{
    juce::File outputFolder, workFolder;
    juce::String only;
    int failures = 0;

    void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
    bool wanted(const juce::String& name) { return only.isEmpty() || name.contains(only); }

    void save(juce::Component& c, const juce::String& name)
    {
        const auto image = c.createComponentSnapshot(c.getLocalBounds(), true, 2.0f);
        const auto file = outputFolder.getChildFile(name + ".png");
        file.deleteFile();
        juce::FileOutputStream out(file);
        const auto ok = out.openedOk() && juce::PNGImageFormat().writeImageToStream(image, out);
        std::cout << (ok ? "wrote " : "FAILED ") << file.getFullPathName() << std::endl;
        failures += ok ? 0 : 1;
    }

    void set(DawCamAudioProcessor& p, const char* id, float value)
    {
        p.parameters.getParameter(id)->setValueNotifyingHost(value);
    }

    template <typename Panel>
    Panel& panel(juce::Component& editor)
    {
        for (auto* c : editor.getChildren())
            if (auto* found = dynamic_cast<Panel*>(c))
                return *found;
        jassertfalse;
        std::abort();
    }

    void plugin(const juce::String& name, int w, int h,
                const std::function<void(DawCamAudioProcessor&, juce::Component&)>& prepare = nullptr)
    {
        if (! wanted(name))
            return;
        {
            DawCamAudioProcessor p;
            p.setOutputFolder(workFolder.getChildFile("takes"));
            p.prepareToPlay(48000.0, 480);
            std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
            if (w > 0)
                editor->setSize(w, h);
            if (prepare != nullptr)
                prepare(p, *editor);
            pump(200);
            save(*editor, name);
            set(p, DawCamAudioProcessor::recId, 0.0f);
            editor.reset();
        }
        SnapshotFakes::camera = {};
    }

    void pluginStates()
    {
        const auto rec = [](DawCamAudioProcessor& p, juce::Component&) { set(p, DawCamAudioProcessor::recId, 1.0f); };
        const auto longError = [](DawCamAudioProcessor& p, juce::Component&) { p.recorder.reportBackgroundRefused(); };
        const auto autoTake = [](DawCamAudioProcessor& p, juce::Component&) { p.recorder.setTransport(true, true, false); };
        const auto settings = [](DawCamAudioProcessor&, juce::Component& e)
        {
            panel<SettingsPanel>(e).refresh();
            panel<SettingsPanel>(e).setVisible(true);
        };
        const auto settingsAudioOnly = [settings](DawCamAudioProcessor& p, juce::Component& e)
        {
            p.recorder.setSaveMp4(false);
            settings(p, e);
        };
        const auto about = [](DawCamAudioProcessor&, juce::Component& e) { panel<AboutPanel>(e).setVisible(true); };

        plugin("plugin-idle", 0, 0, [](DawCamAudioProcessor& p, juce::Component&) { p.recorder.setTransport(true, false, false); });
        plugin("plugin-no-transport", 0, 0);
        plugin("plugin-autorec-off", 0, 0, [](DawCamAudioProcessor& p, juce::Component&) { set(p, DawCamAudioProcessor::autoRecId, 0.0f); });
        plugin("plugin-recording", 0, 0, rec);
        plugin("plugin-recording-auto", 0, 0, autoTake);
        plugin("plugin-error", 0, 0, longError);
        plugin("plugin-settings", 0, 0, settings);
        plugin("plugin-settings-audio-only", 0, 0, settingsAudioOnly);
        plugin("plugin-about", 0, 0, about);
        plugin("plugin-small", 400, 250);
        plugin("plugin-small-recording", 400, 250, autoTake);
        plugin("plugin-small-error", 400, 250, longError);
        plugin("plugin-small-settings", 400, 250, settings);
        plugin("plugin-small-about", 400, 250, about);
        plugin("plugin-large", 1280, 800, rec);
        plugin("plugin-tall", 400, 800);
        plugin("plugin-wide", 1280, 250);

        SnapshotFakes::camera.name = juce::String::fromUTF8("Logitech BRIO Ultra HD Pro Business Webcam (046d:085e) \xe3\x82\xab\xe3\x83\xa1\xe3\x83\xa9 Espa\xc3\xb1""a");
        plugin("plugin-long-names", 0, 0, [](DawCamAudioProcessor& p, juce::Component&)
        {
            p.recorder.reportError("Cannot create C:\\Users\\someone\\Music\\Ableton\\A very long project name Project\\Another folder with a long name\\DawCam: access is denied");
        });
        SnapshotFakes::camera.hasPicture = false;
        plugin("plugin-waiting", 0, 0);
        SnapshotFakes::camera.hasPicture = false;
        SnapshotFakes::camera.name = {};
        plugin("plugin-opening", 0, 0);
        SnapshotFakes::camera.hasPicture = false;
        SnapshotFakes::camera.name = {};
        SnapshotFakes::camera.error = "The camera is used by another program. Close it, then pick the camera again.";
        plugin("plugin-no-camera", 0, 0);
        SnapshotFakes::camera.error = "The camera stopped sending pictures.";
        plugin("plugin-camera-lost", 0, 0);
    }

    //==============================================================================
    juce::File makeTake(const juce::File& folder, const juce::String& name)
    {
        const auto file = folder.getChildFile(name);
        MediaIO::VideoWriter writer;
        auto error = writer.open(file, 1280, 720, 10.0);
        const auto frame = SnapshotFakes::scene(1280, 720);
        for (int i = 0; i < 80 && error.isEmpty(); ++i)
            error = writer.write(frame, i / 10.0, 0.1);
        if (error.isEmpty())
            error = writer.finish();
        if (error.isNotEmpty())
        {
            std::cout << "FAILED take: " << error << std::endl;
            ++failures;
        }
        return file;
    }

    juce::Button* button(juce::Component& parent, const juce::String& text)
    {
        for (auto* c : parent.getChildren())
        {
            if (auto* b = dynamic_cast<juce::Button*>(c))
                if (b->getButtonText() == text)
                    return b;
            if (auto* found = button(*c, text))
                return found;
        }
        return nullptr;
    }

    /** Menus and tooltips open as windows of their own, so they are drawn here piece by piece. */
    void controls()
    {
        if (! wanted("controls"))
            return;
        struct Sheet : juce::Component
        {
            void paint(juce::Graphics& g) override
            {
                g.fillAll(ui::background);
                ui::Look look;
                {
                    const juce::Graphics::ScopedSaveState save(g);
                    g.setOrigin(20, 20);
                    g.reduceClipRegion(0, 0, 420, 112);
                    look.drawPopupMenuBackground(g, 420, 112);
                    const auto item = [&](int y, bool over, bool ticked, bool active, const char* name)
                    {
                        look.drawPopupMenuItem(g, { 1, y, 418, 26 }, false, active, over, ticked, false, name, {}, nullptr, nullptr);
                    };
                    item(4, false, true, true, "Next to the Live set (C:\\Music\\Song Project\\DawCam)");
                    item(30, true, false, true, "Choose a folder...");
                    look.drawPopupMenuItem(g, { 1, 56, 418, 12 }, true, true, false, false, false, {}, {}, nullptr, nullptr);
                    item(68, false, false, false, "No camera found");
                }
                const juce::String tip("On: the camera records and each take ends as one MP4 with video and audio.\nOff: audio only, saved as a WAV.");
                const auto r = look.getTooltipBounds(tip, { 0, 145 }, { 0, 0, 460, 600 });
                g.setOrigin(r.getPosition());
                g.reduceClipRegion(0, 0, r.getWidth(), r.getHeight());
                look.drawTooltip(g, tip, r.getWidth(), r.getHeight());
            }
        } sheet;
        sheet.setSize(460, 260);
        save(sheet, "controls");
    }

    void editorStates()
    {
        if (! wanted("editor") && only.isNotEmpty() && ! only.startsWith("editor"))
            return;
        const auto folder = workFolder.getChildFile("library");
        folder.createDirectory();
        const auto take = makeTake(folder, "Friday night jam_20261212_214500.mp4");
        for (const auto* copy : { "Friday night jam_20261212_214500_edit.mp4", "Slow blues in A_20261214_190210.mp4",
                                  "A very long set name that a person could really give to a song they are still writing in the kitchen_20261219_081512.mp4" })
            take.copyFileTo(folder.getChildFile(copy));
        folder.getChildFile("Slow blues in A_20261214_190210.wav").replaceWithText("x");

        const auto shoot = [&](const juce::String& name, int w, int h, const std::function<void(MainComponent&)>& prepare)
        {
            if (! wanted(name))
                return;
            MainComponent main(workFolder.getChildFile("snapshot.settings"));   // never the user's own file
            if (w > 0)
                main.setSize(w, h);
            prepare(main);
            pump(700);
            save(main, name);
        };
        shoot("editor-empty", 1280, 790, [](MainComponent&) {});
        shoot("editor-edit", 1280, 790, [&](MainComponent& m) { m.openTake(take); });
        shoot("editor-edit-middle", 1280, 790, [&](MainComponent& m)
        {
            m.openTake(folder.getChildFile("A very long set name that a person could really give to a song they are still writing in the kitchen_20261219_081512.mp4"));
            pump(700);
            button(m, "Play")->onClick();
            pump(5000);
            button(m, "Pause")->onClick();
        });
        shoot("editor-rendering", 1280, 790, [&](MainComponent& m)
        {
            m.openTake(take);
            pump(700);
            button(m, "Render")->onClick();
        });
        shoot("editor-small", 900, 640, [&](MainComponent& m) { m.openTake(take); });
        shoot("editor-takes", 1280, 790, [&](MainComponent& m) { m.openTake(take); m.setCurrentTabIndex(1); });
        shoot("editor-takes-small", 900, 640, [&](MainComponent& m) { m.openTake(take); m.setCurrentTabIndex(1); });
        shoot("editor-takes-empty", 900, 640, [&](MainComponent& m)
        {
            workFolder.getChildFile("none").createDirectory();
            m.takes.showTake(workFolder.getChildFile("none").getChildFile("x.mp4"));
            m.setCurrentTabIndex(1);
        });
        if (wanted("editor-dialog"))
        {
            juce::AlertWindow box("Rename the take", "The WAV and .log of the take are renamed with it.", juce::MessageBoxIconType::NoIcon);
            box.addTextEditor("name", "Friday night jam_20261212_214500", "New name");
            box.getTextEditor("name")->setIndents(8, 2);
            box.addButton("Rename", 1);
            box.addButton("Cancel", 0);
            save(box, "editor-dialog-rename");
            juce::AlertWindow trash("Move to the Recycle Bin?", "Friday night jam.mp4\nFriday night jam.wav", juce::MessageBoxIconType::QuestionIcon);
            trash.addButton("Move to Recycle Bin", 1);
            trash.addButton("Cancel", 0);
            save(trash, "editor-dialog-trash");
        }
    }
}

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        std::cout << "Usage: DawCamSnapshot <output folder> [name]" << std::endl;
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI juce;
    outputFolder = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
    outputFolder.createDirectory();
    only = argc > 2 ? argv[2] : "";
    workFolder = juce::File::createTempFile("DawCamSnapshot");
    workFolder.createDirectory();

    pluginStates();
    controls();
    {
        ui::Look lookAndFeel;
        juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);
        editorStates();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
    workFolder.deleteRecursively();
    return failures == 0 ? 0 : 1;
}
