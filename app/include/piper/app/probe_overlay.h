#ifndef PIPER_APP_PROBE_OVERLAY_H
#define PIPER_APP_PROBE_OVERLAY_H

#include <optional>

#include "piper/app/document.h"
#include "piper/app/probes.h"

namespace piper::studio
{
    struct ProbeOverlayResult
    {
        std::optional<Probe> add;
        std::optional<Probe> remove;
        bool                 hovered{false};
    };

    // Channel clips on probed wires, over the canvas drawn just before in the
    // same window. When `probing`, the hovered wire gets the probe tip and its
    // live value; a click on it asks to probe it, a click on a clip to remove it.
    ProbeOverlayResult draw_probe_overlay(Document& doc, bool probing);
}

#endif
