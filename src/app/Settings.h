#pragma once
// Game settings, saved between runs (QSettings: ~/.config/JovianSkies/JovianSkies.conf on Linux).

#include <QString>

struct Settings {
    // Video
    bool fullscreen = false;     // borderless, at the desktop resolution
    int windowW = 1600, windowH = 900;
    int renderHeight = 0;        // 3D scene resolution as a height (width follows the window aspect); 0 = native
    int msaa = 4;                // scene anti-aliasing samples: 0, 2, 4, 8
    bool vsync = true;           // applied at startup
    double fovChase = 60, fovCockpit = 80;
    int shadows = 2048;          // sun shadow map size; 0 = off
    bool glare = true, lensFlare = true, eyeAdaptation = true;
    int terrainDetail = 2;     // 0 off, 1 low, 2 medium, 3 high
    QString gpu = "auto";        // auto (prefer a discrete NVIDIA GPU), integrated, discrete; applied at startup
    // Audio
    bool muted = false;
    double master = 0.8, effects = 1.0, voice = 1.0;   // 0..1
    QString plasmaSound = "s5", coilSound = "s2";      // weapon samples (assets/sfx/weapons), or "synth"
    QString conformance = "notify";
    QString shipApproval = "ask";                      // host: community ships: ask (approve each) | auto (within budgets)                    // host: notify | remove | ban, after repeated failed ship checks
    // Controls
    double mouseSens = 1.0;      // multiplier on the base aim rate
    bool invertY = false;
    // Interface
    double hudScale = 1.0;       // on top of the automatic scale (the HUD is laid out for 1080 lines and grows with the window)

    // Quality presets: 0 Low, 1 Medium, 2 High, 3 Ultra. preset() is -1 when the settings match none.
    static constexpr int kPresets = 4;
    static const char* presetName(int p);
    void applyPreset(int p, int nativeHeight);
    int preset(int nativeHeight) const;

    void load();
    void save() const;
    static QString path();       // the old .ini (its folder holds config.cfg)
    // A value from config.cfg ("set <name> <value>") before the game starts (GPU, vsync); def if absent.
    static QString peekConfig(const QString& name, const QString& def);
};
