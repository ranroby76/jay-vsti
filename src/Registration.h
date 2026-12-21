// Jay - registration, shared with Sampler Arena (they ship in one pack).
//   The same machine ID, the same serial and the same license file
//   (%APPDATA%\Sampler Arena\samplerarena_license.key): registering either one unlocks both.
//   Unregistered (demo), a capture takes 8 keys at most, and notes in bars (tempo loops) are off.
#pragma once

#include <JuceHeader.h>
#include <atomic>

namespace jay
{
    class Registration
    {
    public:
        static Registration& get();

        bool isRegistered() const              { return registered.load(); }
        void check();                                   // reads the license file
        bool tryRegister (const juce::String& serial);  // saves the license file when the serial fits
        juce::String machineId();                       // what the user sends to get a serial

        static juce::File licenseFile();
        void setRegisteredForTesting (bool b)  { registered.store (b); }

    private:
        Registration() { check(); }
        std::atomic<bool> registered { false };
        int machineIdNumber();
        long long expectedSerial();
        bool matches (const juce::String& serial);
    };

    // The demo's limits
    constexpr int demoMaxKeys = 8;
    inline bool isDemo() { return ! Registration::get().isRegistered(); }

    // The registration window (from the header's REGISTER button)
    class RegistrationWindow final : public juce::DocumentWindow
    {
    public:
        explicit RegistrationWindow (std::function<void()> onClose);
        void closeButtonPressed() override;
        std::function<void()> onRegistered;

    private:
        std::function<void()> onClose;
    };
}
