#pragma once
// A contact sheet of every ship at one exact scale (--profile-sheet): side and top views, orthographic, drawn in software
// from the asset library (no GL context, no size limit), on a 1 m grid with a 1.8 m figure for scale.
#include <QString>

namespace sj::asset { class Library; }

// pxPerM: pixels per metre (100 = 1 px per cm). Returns false with the reason.
bool writeProfileSheet(const sj::asset::Library& lib, const QString& file, double pxPerM, QString& why);
