#pragma once
// Procedural planet textures (equirectangular, row 0 = north pole).

#include <QImage>

namespace tex {
QImage jupiter(int w = 2048, int h = 1024);
QImage io(int w = 2048, int h = 1024);
} // namespace tex
