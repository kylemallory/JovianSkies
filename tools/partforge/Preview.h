#pragma once
#include "Build.h"

#include <QImage>

namespace forge {

struct SheetOptions {
    QStringList views{"front", "left", "back", "three-quarter"};   // four of: front back left right top bottom three-quarter
    int panel = 640;          // pixels per panel side
    bool wire = false;        // draw the triangles' edges
    double yaw = 35, pitch = 22;   // the three-quarter view's direction, degrees
    double zoom = 1;
    QImage draftOver;         // set to a finished sheet: redraw only its three-quarter panel, quickly and plainly (for turning it by hand)
};
// The 2 x 2 contact sheet. The flat views share one scale, and have a scale bar.
QImage contactSheet(const Built& b, const Materials& palette, const Materials& own, const SheetOptions& o);

} // namespace forge
