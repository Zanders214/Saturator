#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Zanders/ZandersLookAndFeel.h"

/**
    Saturator draws with the shared Zanders rack look as it is: its keys, the
    DRIVE dial (see Zanders::LookAndFeel::setDial), faders, menus and text
    fields all come from Zanders::LookAndFeel.
*/
using SaturatorLookAndFeel = Zanders::LookAndFeel;
