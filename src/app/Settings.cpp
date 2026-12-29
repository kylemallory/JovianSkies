#include "app/Settings.h"

#include <QFile>
#include <QFileInfo>
#include <QSettings>

#include <algorithm>

namespace {
struct Preset { int renderHeight, msaa, shadows; bool glare, flare, adaptation; };
// renderHeight: the scene's height, or 0 for native (never above the window's own height).
const Preset kPreset[Settings::kPresets] = {
    {720, 0, 0, false, false, true},     // Low
    {1080, 2, 1024, true, false, true},  // Medium
    {0, 4, 2048, true, true, true},      // High
    {0, 8, 4096, true, true, true},      // Ultra
};
int effectiveHeight(int h, int nativeHeight) { return h <= 0 || h >= nativeHeight ? 0 : h; }
}

const char* Settings::presetName(int p) {
    static const char* names[kPresets] = {"Low", "Medium", "High", "Ultra"};
    return p >= 0 && p < kPresets ? names[p] : "Custom";
}

void Settings::applyPreset(int p, int nativeHeight) {
    if (p < 0 || p >= kPresets) return;
    const Preset& q = kPreset[p];
    renderHeight = effectiveHeight(q.renderHeight, nativeHeight);
    msaa = q.msaa; shadows = q.shadows; glare = q.glare; lensFlare = q.flare; eyeAdaptation = q.adaptation;
}

int Settings::preset(int nativeHeight) const {
    for (int p = 0; p < kPresets; ++p) {
        const Preset& q = kPreset[p];
        if (effectiveHeight(renderHeight, nativeHeight) == effectiveHeight(q.renderHeight, nativeHeight) && msaa == q.msaa &&
            shadows == q.shadows && glare == q.glare && lensFlare == q.flare && eyeAdaptation == q.adaptation)
            return p;
    }
    return -1;
}

void Settings::load() {
    QSettings s(QSettings::IniFormat, QSettings::UserScope, "JovianSkies", "JovianSkies");
    fullscreen = s.value("video/fullscreen", fullscreen).toBool();
    windowW = std::clamp(s.value("video/windowWidth", windowW).toInt(), 640, 7680);
    windowH = std::clamp(s.value("video/windowHeight", windowH).toInt(), 360, 4320);
    renderHeight = std::clamp(s.value("video/renderHeight", renderHeight).toInt(), 0, 4320);
    msaa = std::clamp(s.value("video/msaa", msaa).toInt(), 0, 8);
    vsync = s.value("video/vsync", vsync).toBool();
    fovChase = std::clamp(s.value("video/fovChase", fovChase).toDouble(), 20.0, 120.0);
    fovCockpit = std::clamp(s.value("video/fovCockpit", fovCockpit).toDouble(), 20.0, 120.0);
    shadows = std::clamp(s.value("video/shadows", shadows).toInt(), 0, 8192);
    glare = s.value("video/glare", glare).toBool();
    lensFlare = s.value("video/lensFlare", lensFlare).toBool();
    terrainDetail = std::clamp(s.value("video/terrainDetail", terrainDetail).toInt(), 0, 3);
    eyeAdaptation = s.value("video/eyeAdaptation", eyeAdaptation).toBool();
    muted = s.value("audio/muted", muted).toBool();
    master = std::clamp(s.value("audio/master", master).toDouble(), 0.0, 1.0);
    effects = std::clamp(s.value("audio/effects", effects).toDouble(), 0.0, 1.0);
    voice = std::clamp(s.value("audio/voice", voice).toDouble(), 0.0, 1.0);
    plasmaSound = s.value("audio/plasma_sound", plasmaSound).toString();
    coilSound = s.value("audio/coilgun_sound", coilSound).toString();
    conformance = s.value("net/conformance", conformance).toString();
    shipApproval = s.value("net/ship_approval", shipApproval).toString();
    mouseSens = std::clamp(s.value("controls/mouseSensitivity", mouseSens).toDouble(), 0.1, 5.0);
    hudScale = std::clamp(s.value("ui/hudScale", hudScale).toDouble(), 0.5, 2.0);
    invertY = s.value("controls/invertY", invertY).toBool();
}

void Settings::save() const {
    QSettings s(QSettings::IniFormat, QSettings::UserScope, "JovianSkies", "JovianSkies");
    s.setValue("video/fullscreen", fullscreen);
    s.setValue("video/windowWidth", windowW);
    s.setValue("video/windowHeight", windowH);
    s.setValue("video/renderHeight", renderHeight);
    s.setValue("video/msaa", msaa);
    s.setValue("video/vsync", vsync);
    s.setValue("video/fovChase", fovChase);
    s.setValue("video/fovCockpit", fovCockpit);
    s.setValue("video/shadows", shadows);
    s.setValue("video/glare", glare);
    s.setValue("video/lensFlare", lensFlare);
    s.setValue("video/terrainDetail", terrainDetail);
    s.setValue("video/eyeAdaptation", eyeAdaptation);
    s.setValue("audio/muted", muted);
    s.setValue("audio/master", master);
    s.setValue("audio/effects", effects);
    s.setValue("audio/voice", voice);
    s.setValue("audio/plasma_sound", plasmaSound);
    s.setValue("audio/coilgun_sound", coilSound);
    s.setValue("net/conformance", conformance);
    s.setValue("net/ship_approval", shipApproval);
    s.setValue("controls/mouseSensitivity", mouseSens);
    s.setValue("ui/hudScale", hudScale);
    s.setValue("controls/invertY", invertY);
}

QString Settings::peekConfig(const QString& name, const QString& def) {
    QFile f(QFileInfo(path()).absolutePath() + "/config.cfg");
    if (!f.open(QIODevice::ReadOnly)) return def;
    QString value = def;
    for (const QByteArray& raw : f.readAll().split('\n')) {
        const QStringList t = QString::fromUtf8(raw).trimmed().split(' ', Qt::SkipEmptyParts);
        if (t.size() >= 3 && t[0] == "set" && t[1] == name) value = t[2];
    }
    if (value.startsWith('"') && value.endsWith('"') && value.size() >= 2) value = value.mid(1, value.size() - 2);
    return value;
}

QString Settings::path() {
    return QSettings(QSettings::IniFormat, QSettings::UserScope, "JovianSkies", "JovianSkies").fileName();
}
