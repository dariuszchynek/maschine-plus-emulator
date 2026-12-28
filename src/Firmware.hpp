#pragma once
#include "Panel.hpp"

// Replace the default diagnostic views by supplying frames via setFrame().
// Keep RT audio outside the UI callbacks. These run on AppKit's main thread.
inline void installFirmware(mp::Panel& panel) {
    (void)panel;
}

// Called for each stereo sample at 48 kHz when audio is enabled.
// Real-time thread: no locks, allocation, UI or disk access.
inline void firmwareAudio(float& left,float& right) {
    (void)left; (void)right;
}
