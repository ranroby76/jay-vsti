// Jay - the built-in manual: a floating window (close + minimise) whose text
// can be selected with the mouse and copied (Ctrl+C, or right-click > Copy).
#pragma once

#include <JuceHeader.h>

namespace jay
{
    class ManualWindow final : public juce::DocumentWindow
    {
    public:
        explicit ManualWindow (std::function<void()> onClose);
        void closeButtonPressed() override;

        static juce::String manualText();   // the manual (# heading, - bullet, plain paragraphs)
        static juce::StringArray chapterTitles();    // the topics ("@ TITLE" lines in the text)
        static juce::String chapterText (int);       // one topic's text

    private:
        std::function<void()> onClose;
    };
}
