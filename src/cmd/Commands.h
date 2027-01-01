#pragma once
// Command system: typed variables, commands, held actions, aliases and key binds, driven by text.
//
//   video.msaa              print a variable (value, default, limits, description)
//   video.msaa 4            set it (same as: set video.msaa 4)
//   toggle ui.hud           flip a bool;   cycle view.ref   next option;   inc video.fov_chase -5
//   hangar.open; hangar.ship thebe        commands with arguments, separated by ';'
//   +fire / -fire           held actions (a bound key sends + on press and - on release)
//   bind W +thrust.forward  bind hangar:S hangar.skin.next  (context "hangar")
//   describe video.msaa     machine-readable JSON: type, value, options, limits (for UIs and apps)
//
// Qt Core only, so a headless tool or the local socket can share it.

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <map>
#include <set>
#include <vector>

namespace sj::cmd {

enum class Type { Bool, Int, Float, Choice, String };
enum Flag { Archive = 1, Restart = 2, ReadOnly = 4, Flight = 8 };   // Flight: flies the ship (apps may be limited)

struct Option { QString value, label; };

struct Var {
    QString name, description, unit;      // unit is shown after values: "%", "°", "×"
    Type type = Type::Float;
    double min = -1e300, max = 1e300, step = 0;
    double displayScale = 1;              // shown value = value x displayScale (0.8 -> 80 %)
    int flags = 0;
    std::function<QVector<Option>()> options;   // Choice: values and labels (may change at run time)
    std::function<bool(const QString&)> accept; // Choice: also accept values outside the list (e.g. any "WxH")
    std::function<QString()> get;               // canonical text (bool "1"/"0", numbers, choice value)
    std::function<void(const QString&)> set;    // receives canonical, validated text
    QString defaultValue;

    double number() const { return get().toDouble(); }
    bool on() const { return get() == "1"; }
    QString display() const;                    // value as a person reads it ("80 %", "On", "4x")
};

struct Command {
    QString name, usage, description;           // usage: "<ship> [skin]"
    int flags = 0;                              // Flight
    std::function<QString(const QStringList& args)> run;   // returns output; errors start with "error: "
    std::function<QStringList(int arg, const QString& partial)> complete;   // optional argument completion
};

class System {
public:
    System();

    // Registration
    Var& addVar(const Var& v);
    Var& addBool(const QString& name, const QString& desc, std::function<bool()> get, std::function<void(bool)> set, int flags = 0);
    Var& addNumber(const QString& name, const QString& desc, Type type, double min, double max, double step,
                   std::function<double()> get, std::function<void(double)> set, int flags = 0, const QString& unit = {},
                   double displayScale = 1);
    Var& addChoice(const QString& name, const QString& desc, std::function<QVector<Option>()> options,
                   std::function<QString()> get, std::function<void(const QString&)> set, int flags = 0);
    Var& addString(const QString& name, const QString& desc, std::function<QString()> get, std::function<void(const QString&)> set,
                   int flags = 0);
    Command& addCommand(const QString& name, const QString& usage, const QString& desc, std::function<QString(const QStringList&)> run);
    void addAction(const QString& name, const QString& desc, std::function<void(bool down)> changed = {});   // actions are Flight inputs

    // Running text: any number of ';'- or newline-separated commands. Returns the output.
    QString execute(const QString& text);
    QString setVar(const QString& name, const QString& value);   // validates; returns output or "error: ..."
    void releaseAllActions();                                    // e.g. on focus loss

    // Queries
    const Var* var(const QString& name) const;
    const Command* command(const QString& name) const;
    bool actionDown(const QString& name) const;
    QStringList names() const;                                   // every variable, command, action and alias
    QJsonObject describe(const QString& name) const;             // {} if unknown
    bool isFlight(const QString& name) const;                    // "+x"/"-x" actions, Flight commands and variables

    // A guard sees every command about to run (including inside aliases) and may refuse it with an
    // error message. Used while running commands from apps; local keys and the console run unguarded.
    using Guard = std::function<QString(const QString& name)>;
    void setGuard(Guard g) { guard_ = std::move(g); }
    // Called after any variable changes value through a command.
    void addChangeListener(std::function<void(const Var&)> f) { changeListeners_.push_back(std::move(f)); }
    QStringList complete(const QString& line) const;             // candidates for the last word
    static QString commonPrefix(const QStringList& words);

    // Binds. Keys are names like "W", "F1", "SPACE", "MOUSE1"; a context prefixes them ("hangar:S").
    void bind(const QString& key, const QString& command, const QString& context = {});
    void unbind(const QString& key, const QString& context = {});
    QString bindingFor(const QString& key, const QString& context = {}) const;
    QStringList keysFor(const QString& command, const QString& context = {}) const;
    // A key went down or up in a context, with the modifiers held (Mod bits). A combination's bind ("CTRL+T") wins over
    // the plain key's; unbound, the plain key's bind runs, so Shift held doesn't stop W thrusting. The release goes to
    // whichever bind the press ran, even if the modifiers were let go first. Returns false if nothing is bound there.
    bool keyEvent(const QString& key, bool down, const QString& context = {}, int mods = 0);
    // Interactive binding: "bind <command>" with no key asks the window to capture one (it shows a prompt, then calls
    // bind). Unset (headless, tests): "bind <command>" is an unknown key, as before.
    std::function<void(const QString& command)> onCaptureBind;
    bool isCommandText(const QString& text) const;   // its first word names a command, variable, alias or action

    // Saved state: archived variables and every bind, as commands (config.cfg).
    QString archiveText() const;
    void setDefaultBinds(const QString& script);
    // Old configs saved every bind after "unbindall": give them default binds added since, where the key is
    // free and the command isn't bound elsewhere. Returns how many were added.
    int addMissingDefaultBinds();   // run now and by "unbindall default"

    // Output: everything printed by commands also goes to these (console, log, socket).
    void addListener(std::function<void(const QString&)> f) { listeners_.push_back(std::move(f)); }
    void print(const QString& text);

    // Tokenizer (exposed for tests): splits on ';' and newlines outside quotes, drops // comments.
    static QVector<QStringList> parse(const QString& text);

private:
    QString runOne(const QStringList& tokens);
    QString validate(const Var& v, const QString& text, QString* canonical) const;
    QString describeText(const Var& v) const;
    void addBuiltins();
    static QString keyId(const QString& key, const QString& context);

    std::map<QString, Var> vars_;
    std::map<QString, Command> cmds_;
    std::map<QString, std::function<void(bool)>> actions_;
    std::map<QString, QString> actionDesc_;
    std::set<QString> down_;
    std::map<QString, QString> aliases_;
    std::map<QString, QString> binds_;              // "context:KEY" (context may be empty) -> command
    std::map<QString, QStringList> heldBy_;         // key id -> actions it pressed
    std::map<QString, QString> pressedAs_;          // plain key id -> the bind id its press ran (a combination's or its own)
    std::vector<std::function<void(const QString&)>> listeners_;
    std::vector<std::function<void(const Var&)>> changeListeners_;
    Guard guard_;
    QString defaultBinds_;
    std::map<QString, QString> defaultBindMap_;     // the binds the default script makes
    int depth_ = 0;
};

// Qt key codes <-> bind names ("A", "F1", "SPACE", "PGUP", "KP_ENTER" ...). Qt Core only.
QString keyName(int qtKey);
// The number pad's digits, KP_0..KP_9: Qt reports them as the main row's digits with a keypad modifier, so they get codes
// of their own here (kKeypad + digit). GameWindow sends them as KP_n, falling back to the plain digit when KP_n is unbound
inline constexpr int kKeypad = 0x7e000000;
inline constexpr int kKeypadPlus = kKeypad + 10, kKeypadMinus = kKeypad + 11, kKeypadPeriod = kKeypad + 12;   // KP_PLUS, KP_MINUS, KP_PERIOD
int keyCode(const QString& name);   // 0 if unknown
// Mouse buttons by number, in Qt's order: MOUSE1 left, 2 right, 3 middle, 4 back, 5 forward, then the extras (a many-button
// mouse's others). Empty for no button. The wheels are keys too, one press per notch: MWHEELUP, MWHEELDOWN, and a
// second (horizontal) wheel's MWHEELLEFT and MWHEELRIGHT
QString mouseButtonName(int qtButton);
// Combinations: modifiers then the key, "CTRL+ALT+SHIFT+META+<key>" in that order ("CTRL++" is Ctrl and the + key).
// A modifier on its own is a key too ("ALT"), but not the last part of a combination.
enum Mod { ModCtrl = 1, ModAlt = 2, ModShift = 4, ModMeta = 8 };
int modOfKey(const QString& base);                   // SHIFT -> ModShift ...; 0 for any other key
QString keyBase(const QString& name);                // "CTRL+MOUSE4" -> "MOUSE4"
int keyMods(const QString& name);                    // "CTRL+MOUSE4" -> ModCtrl
QString comboName(const QString& base, int mods);    // canonical: modifiers in order, upper case; a modifier key drops its own bit
bool validKey(const QString& name);   // a key, mouse button or wheel notch, or a combination of one (no context prefix)
QString prettyKey(const QString& name);   // for menus: "Left mouse", "Mouse 4 (back)", "Wheel up", "Pgup", "Ctrl+T"

} // namespace sj::cmd
