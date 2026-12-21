// Jay - registration (the Sampler Arena system: same machine ID, serial and license file)
#include "Registration.h"
#include "JayLookAndFeel.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif
#if JUCE_LINUX
 #include <fstream>
 #include <string>
#endif
#if JUCE_MAC
 #include <cstdio>
#endif

namespace jay
{
    namespace
    {
        // Exactly as Sampler Arena reads it, so both give the same machine ID
        juce::String systemVolumeSerial()
        {
           #if JUCE_WINDOWS
            DWORD serialNum = 0;
            if (GetVolumeInformationW (L"C:\\", nullptr, 0, &serialNum, nullptr, nullptr, nullptr, 0))
                return juce::String::toHexString ((int) serialNum).toUpperCase();
            return "00000";
           #elif JUCE_LINUX
            std::ifstream file ("/etc/machine-id");
            if (file.is_open())
            {
                std::string line;
                if (std::getline (file, line)) return juce::String (line).substring (0, 8).toUpperCase();
            }
            return "LINUX01";
           #else
            juce::String uuid;
            if (FILE* pipe = popen ("ioreg -rd1 -c IOPlatformExpertDevice | awk '/IOPlatformUUID/{print $3}' | tr -d '\"'", "r"))
            {
                char buffer[256] = {};
                if (fgets (buffer, sizeof (buffer), pipe) != nullptr)
                    uuid = juce::String (buffer).trim().removeCharacters ("-");
                pclose (pipe);
            }
            if (uuid.isEmpty()) uuid = "MACOS001";
            return uuid.substring (0, 8).toUpperCase();
           #endif
        }
    }

    // =========================================================================
    Registration& Registration::get()
    {
        static Registration instance;
        return instance;
    }

    juce::File Registration::licenseFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Sampler Arena").getChildFile ("samplerarena_license.key");
    }

    void Registration::check()
    {
        const auto f = licenseFile();
        registered.store (f.existsAsFile() && matches (f.loadFileAsString().trim()));
    }

    bool Registration::matches (const juce::String& serial)
    {
        auto s = serial.trim().removeCharacters (" ");
        if (s.isEmpty() || ! s.containsOnly ("0123456789-")) return false;
        return s.getLargeIntValue() == expectedSerial();
    }

    bool Registration::tryRegister (const juce::String& serial)
    {
        if (! matches (serial)) return false;
        const auto f = licenseFile();
        f.getParentDirectory().createDirectory();
        f.replaceWithText (serial.trim().removeCharacters (" "));
        registered.store (true);
        return true;
    }

    juce::String Registration::machineId()
    {
        return juce::String (machineIdNumber());
    }

    int Registration::machineIdNumber()
    {
        auto hex = systemVolumeSerial();
        if (hex.length() < 5) hex = hex.paddedRight ('0', 5);
        hex = hex.substring (0, 5);

        juce::String digits;
        for (int i = 0; i < hex.length(); ++i)
        {
            char v = '0';
            switch (hex[i])
            {
                case 'A': v = '1'; break; case 'B': v = '2'; break; case 'C': v = '3'; break;
                case 'D': v = '4'; break; case 'E': v = '5'; break; case 'F': v = '6'; break;
                case 'G': v = '7'; break; case 'H': v = '8'; break; case 'I': v = '9'; break;
                case 'J': v = '0'; break; case 'K': v = '2'; break; case 'L': v = '3'; break;
                case 'M': v = '4'; break; case 'N': v = '5'; break; case 'O': v = '6'; break;
                case 'P': v = '7'; break; case '1': v = '8'; break; case '2': v = '9'; break;
                case '3': v = '2'; break; case '4': v = '1'; break; case '5': v = '3'; break;
                case '6': v = '4'; break; case '7': v = '5'; break; case '8': v = '6'; break;
                case '9': v = '7'; break; case '0': v = '8'; break;
                case 'Q': v = '8'; break; case 'R': v = '9'; break; case 'S': v = '2'; break;
                case 'T': v = '1'; break; case 'U': v = '2'; break; case 'V': v = '3'; break;
                case 'W': v = '4'; break; case 'X': v = '5'; break; case 'Y': v = '6'; break;
                case 'Z': v = '7'; break; default: v = '0'; break;
            }
            digits += v;
        }
        return digits.isEmpty() ? 12345 : digits.getIntValue();
    }

    long long Registration::expectedSerial()
    {
        const long long id = machineIdNumber();
        constexpr long long k = 0xC3D9;
        constexpr long long c[] = { 57622LL, 50139LL, 49207LL, 50139LL, 56472LL };
        long long r = id + (c[0] ^ k);
        r = r * (c[1] ^ k);
        r = r + (c[2] ^ k);
        r = r * (c[3] ^ k);
        r = r - (c[4] ^ k);
        return r;
    }


    // =========================================================================
    namespace
    {
        class RegistrationContent final : public juce::Component, private juce::Timer
        {
        public:
            explicit RegistrationContent (RegistrationWindow& w) : window (w)
            {
                auto& reg = Registration::get();
                reg.check();

                auto label = [this] (juce::Label& l, float size, bool bold, juce::Colour c, juce::Justification j)
                {
                    l.setFont (juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)));
                    l.setColour (juce::Label::textColourId, c);
                    l.setJustificationType (j);
                    addAndMakeVisible (l);
                };
                label (status, 18.0f, true, colours::gold, juce::Justification::centred);
                label (idCaption, 13.0f, false, colours::text, juce::Justification::centredRight);
                label (serialCaption, 13.0f, false, colours::text, juce::Justification::centredRight);
                label (demoInfo, 13.0f, false, juce::Colour (0xffffa040), juce::Justification::centred);
                label (packInfo, 12.0f, false, colours::textDim, juce::Justification::centred);
                idCaption.setText ("Machine ID:", juce::dontSendNotification);
                serialCaption.setText ("Serial number:", juce::dontSendNotification);
                packInfo.setText ("Jay and Sampler Arena share one registration: a serial for this machine unlocks both.\n"
                                  "To buy a license, visit our website with your Machine ID.",
                                  juce::dontSendNotification);

                idValue.setText (reg.machineId(), juce::dontSendNotification);
                idValue.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
                idValue.setJustificationType (juce::Justification::centred);
                idValue.setColour (juce::Label::textColourId, colours::cyan);
                idValue.setColour (juce::Label::backgroundColourId, juce::Colours::black);
                idValue.setColour (juce::Label::outlineColourId, colours::panelEdge);
                addAndMakeVisible (idValue);

                serial.setFont (juce::Font (juce::FontOptions (15.0f)));
                serial.setJustification (juce::Justification::centred);
                serial.setInputRestrictions (24, "0123456789- ");
                serial.setColour (juce::TextEditor::backgroundColourId, juce::Colours::black);
                serial.setColour (juce::TextEditor::textColourId, juce::Colours::white);
                serial.setColour (juce::TextEditor::outlineColourId, colours::panelEdge);
                serial.setTextToShowWhenEmpty ("the serial for this Machine ID", colours::textDim);
                serial.onReturnKey = [this] { attempt(); };
                addAndMakeVisible (serial);

                copyBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff333333));
                copyBtn.onClick = [this]
                {
                    juce::SystemClipboard::copyTextToClipboard (Registration::get().machineId());
                    copyBtn.setButtonText ("Copied!");
                    juce::Timer::callAfterDelay (1500, [sp = juce::Component::SafePointer<juce::TextButton> (&copyBtn)]
                    {
                        if (sp != nullptr) sp->setButtonText ("Copy ID");
                    });
                };
                addAndMakeVisible (copyBtn);

                registerBtn.setColour (juce::TextButton::buttonColourId, colours::green);
                registerBtn.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
                registerBtn.onClick = [this] { attempt(); };
                addAndMakeVisible (registerBtn);

                refresh();
                startTimer (1000);
                setSize (600, 340);
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (colours::background);
                g.setColour (colours::header);
                g.fillRect (0, 0, getWidth(), 50);
                g.setColour (colours::green);
                g.fillRect (0, 47, getWidth(), 3);
                g.setColour (colours::gold);
                g.setFont (juce::Font (juce::FontOptions (19.0f, juce::Font::bold)));
                g.drawText ("PRODUCT REGISTRATION", 0, 0, getWidth(), 47, juce::Justification::centred);

                auto box = getLocalBounds().withTrimmedTop (62).reduced (18, 0).withTrimmedBottom (14).toFloat();
                g.setColour (colours::panel);
                g.fillRoundedRectangle (box, 8.0f);
                g.setColour (colours::panelEdge);
                g.drawRoundedRectangle (box, 8.0f, 1.0f);
            }

            void resized() override
            {
                auto r = getLocalBounds().withTrimmedTop (62).reduced (34, 0).withTrimmedBottom (14);
                r.removeFromTop (12);
                status.setBounds (r.removeFromTop (30));
                r.removeFromTop (14);

                constexpr int capW = 120, boxW = 270, btnW = 100, gap = 10, h = 32;
                const int x0 = r.getX() + (r.getWidth() - (capW + boxW + btnW + 2 * gap)) / 2;
                auto row = [&] (juce::Component& cap, juce::Component& box, juce::Component& btn)
                {
                    const int y = r.getY();
                    cap.setBounds (x0, y, capW, h);
                    box.setBounds (x0 + capW + gap, y, boxW, h);
                    btn.setBounds (x0 + capW + gap + boxW + gap, y, btnW, h);
                    r.removeFromTop (h + 12);
                };
                row (idCaption, idValue, copyBtn);
                row (serialCaption, serial, registerBtn);
                demoInfo.setBounds (r.removeFromTop (44));
                packInfo.setBounds (r.removeFromTop (40));
            }

        private:
            RegistrationWindow& window;
            juce::Label status, idCaption, idValue, serialCaption, demoInfo, packInfo;
            juce::TextEditor serial;
            juce::TextButton copyBtn { "Copy ID" }, registerBtn { "Register" };

            void timerCallback() override { refresh(); }

            void refresh()
            {
                const bool reg = Registration::get().isRegistered();
                status.setText (reg ? "REGISTERED - thank you!" : "DEMO MODE - unregistered", juce::dontSendNotification);
                status.setColour (juce::Label::textColourId, reg ? colours::greenBright : juce::Colour (0xffffa040));
                serial.setEnabled (! reg);
                registerBtn.setEnabled (! reg);
                demoInfo.setText (reg ? juce::String()
                                      : "Demo: a capture takes up to 8 keys, and notes in bars (tempo loops) are off.\nRegister to remove the limits.",
                                  juce::dontSendNotification);
            }

            void attempt()
            {
                const auto text = serial.getText().trim();
                if (text.isEmpty())
                {
                    juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Registration",
                                                                 "Please enter a serial number.");
                    return;
                }
                if (Registration::get().tryRegister (text))
                {
                    refresh();
                    if (window.onRegistered) window.onRegistered();
                    juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Registration successful",
                        "Thank you for registering Jay!\n\nThe demo limits are gone, and Sampler Arena on this machine is registered too.");
                }
                else
                {
                    juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Registration failed",
                        "The serial number is not valid for this machine.\n\n"
                        "Check the number, and that it was made for this Machine ID.");
                    serial.clear();
                }
            }
        };
    }

    RegistrationWindow::RegistrationWindow (std::function<void()> closeFn)
        : juce::DocumentWindow ("Jay - Registration", colours::background, juce::DocumentWindow::closeButton),
          onClose (std::move (closeFn))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new RegistrationContent (*this), true);
        setResizable (false, false);
        centreWithSize (getWidth(), getHeight());
       #if ! JUCE_MAC
        setAlwaysOnTop (true);
       #endif
        setVisible (true);
    }

    void RegistrationWindow::closeButtonPressed()
    {
        if (onClose) onClose();
        else setVisible (false);
    }
}
