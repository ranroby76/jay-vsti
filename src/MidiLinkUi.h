// Jay - MIDI LINK's windows (MidiLink.h has how it works), ported from Zodiak's ZodiakLinkUi:
//     LinkCanvas      the MIDI LINK window at the top of the Play tab: the last source moved, to drag
//                     onto a control (or tap to arm it, then click a control). Right-click: the links,
//                     save / load a map, clear them all.
//     linkTarget      makes a control one a source can be dropped on: an invisible cover over it, there
//                     only while a source is dragged or armed, so the control works as before at any
//                     other time. A linked control shows its source in a small badge; a right
//                     double-click opens its link's window.
//     showLinkPopup   a link's small window: KNOB / TOGGLE / PUSH, CLEAR, CANCEL (CANCEL after a drop
//                     puts back what was there before it).
// Message thread only.
#pragma once

#include <JuceHeader.h>
#include <functional>
#include "MidiLink.h"

class JayProcessor;

namespace jay::ui
{
    class LinkCanvas final : public juce::Component,
                             public juce::DragAndDropContainer,
                             public juce::SettableTooltipClient,
                             private juce::Timer
    {
    public:
        explicit LinkCanvas (JayProcessor&);
        ~LinkCanvas() override;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&) override;

    private:
        void timerCallback() override;
        void showMenu();

        JayProcessor& proc;
        link::Source held;
        int lastWord = 0, shownGen = -1;
        bool dragStarted = false, armed = false;
        std::unique_ptr<juce::FileChooser> chooser;
    };

    /** A control a source can be dropped on: this target (badge: the cover shows its source). */
    void linkTarget (juce::Component& control, JayProcessor&, const link::Target&, bool badge = true);
    /** ... a control holding many (a row of tabs): the target under the drop. */
    void linkTarget (juce::Component& control, JayProcessor&, std::function<link::Target (juce::Point<int>)> targetAt);

    void showLinkPopup (JayProcessor&, juce::Component& near, const link::Target&);
    void linkDropped (JayProcessor&, juce::Component& near, const link::Target&, const link::Source&);
    void refreshLinkTargets();
    bool isLinkAssigning();
}
