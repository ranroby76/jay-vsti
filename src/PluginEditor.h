// Jay - main editor: header (logo, tabs, status, manual), the two tabs, a keyboard.
// Laid out at a fixed design size and scaled to the window.
// The open tab decides what is heard: CAPTURE = the synths, PLAY = the sampler.
#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "JayLookAndFeel.h"
#include "CaptureTab.h"
#include "Keyboard3D.h"
#include "PlayTab.h"
#include "Manual.h"
#include "Registration.h"

class JayEditor final : public juce::AudioProcessorEditor,
                        private juce::ChangeListener
{
public:
    static constexpr int designW = 1360, designH = 740;

    explicit JayEditor (JayProcessor&);
    ~JayEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void showTab (int tab);
    void showManual();
    void showRegistration();
    jay::CaptureTab& getCaptureTab()   { return captureTab; }
    jay::PlayTab& getPlayTab()         { return playTab; }

private:
    class Content final : public juce::Component
    {
    public:
        explicit Content (JayEditor& e) : editor (e) {}
        void paint (juce::Graphics&) override;
        void resized() override;
        JayEditor& editor;
    };

    JayProcessor& proc;
    jay::JayLookAndFeel lnf;
    Content content { *this };

    juce::Image logo, jayLogo;   // Fanan, and Jay's own logo (cropped, outlined)
    // REGISTER, with a lamp: red in demo mode, green once registered
    struct RegisterButton final : juce::TextButton
    {
        RegisterButton() : juce::TextButton ("REGISTER") {}
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };

    juce::TextButton captureTabBtn { "CAPTURE" }, playTabBtn { "PLAY" }, manualBtn { "MANUAL" };
    RegisterButton registerBtn;
    juce::Label statusLabel;

    jay::CaptureTab captureTab;
    jay::PlayTab playTab;
    jay::Keyboard3D keyboard;                     // flipped colours, drawn in 3D
    std::unique_ptr<jay::ManualWindow> manual;
    std::unique_ptr<jay::RegistrationWindow> registration;

    int currentTab = 0;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JayEditor)
};
