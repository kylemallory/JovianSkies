#include "cmd/Commands.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace sj::cmd {

namespace {
QString fmtNumber(double v) {
    QString s = QString::number(v, 'f', 6);
    if (s.contains('.')) { while (s.endsWith('0')) s.chop(1); if (s.endsWith('.')) s.chop(1); }
    if (s == "-0") s = "0";
    return s;
}
QString err(const QString& m) { return "error: " + m; }
QString quoted(const QString& s) {
    if (!s.isEmpty() && !s.contains(QRegularExpression("[\\s;\"]"))) return s;
    QString e = s; e.replace("\\", "\\\\").replace("\"", "\\\"");
    return "\"" + e + "\"";
}
const char* typeName(Type t) {
    switch (t) { case Type::Bool: return "bool"; case Type::Int: return "int"; case Type::Float: return "float";
                 case Type::Choice: return "choice"; case Type::String: return "string"; }
    return "?";
}
} // namespace

QString Var::display() const {
    const QString v = get();
    switch (type) {
    case Type::Bool: return v == "1" ? "On" : "Off";
    case Type::Choice:
        if (options) for (const Option& o : options()) if (o.value == v) return o.label.isEmpty() ? o.value : o.label;
        return v;
    case Type::Int: case Type::Float: {
        const double x = v.toDouble() * displayScale;
        const QString n = type == Type::Int || std::fabs(x - std::round(x)) < 1e-9 ? QString::number(std::llround(x))
                                                                                 : QString::number(x, 'f', step * displayScale < 0.1 ? 2 : 1);
        return unit.isEmpty() ? n : (unit == "%" || unit == "°" || unit == "×" ? n + unit : n + " " + unit);
    }
    case Type::String: return v;
    }
    return v;
}

System::System() { addBuiltins(); }

Var& System::addVar(const Var& v) {
    Var& r = vars_[v.name] = v;
    if (r.defaultValue.isEmpty() && r.get) r.defaultValue = r.get();
    return r;
}

Var& System::addBool(const QString& name, const QString& desc, std::function<bool()> get, std::function<void(bool)> set, int flags) {
    Var v; v.name = name; v.description = desc; v.type = Type::Bool; v.flags = flags;
    v.get = [get] { return get() ? QStringLiteral("1") : QStringLiteral("0"); };
    v.set = [set](const QString& s) { set(s == "1"); };
    return addVar(v);
}

Var& System::addNumber(const QString& name, const QString& desc, Type type, double min, double max, double step,
                       std::function<double()> get, std::function<void(double)> set, int flags, const QString& unit, double displayScale) {
    Var v; v.name = name; v.description = desc; v.type = type; v.min = min; v.max = max; v.step = step;
    v.flags = flags; v.unit = unit; v.displayScale = displayScale;
    v.get = [get, type] { return type == Type::Int ? QString::number(std::llround(get())) : fmtNumber(get()); };
    v.set = [set](const QString& s) { set(s.toDouble()); };
    return addVar(v);
}

Var& System::addChoice(const QString& name, const QString& desc, std::function<QVector<Option>()> options,
                       std::function<QString()> get, std::function<void(const QString&)> set, int flags) {
    Var v; v.name = name; v.description = desc; v.type = Type::Choice; v.options = std::move(options);
    v.get = std::move(get); v.set = std::move(set); v.flags = flags;
    return addVar(v);
}

Var& System::addString(const QString& name, const QString& desc, std::function<QString()> get, std::function<void(const QString&)> set,
                       int flags) {
    Var v; v.name = name; v.description = desc; v.type = Type::String; v.get = std::move(get); v.set = std::move(set); v.flags = flags;
    return addVar(v);
}

Command& System::addCommand(const QString& name, const QString& usage, const QString& desc, std::function<QString(const QStringList&)> run) {
    Command& c = cmds_[name];
    c.name = name; c.usage = usage; c.description = desc; c.run = std::move(run);
    return c;
}

void System::addAction(const QString& name, const QString& desc, std::function<void(bool)> changed) {
    actions_[name] = std::move(changed);
    actionDesc_[name] = desc;
}

void System::print(const QString& text) {
    if (text.isEmpty()) return;
    for (auto& f : listeners_) f(text);
}

QVector<QStringList> System::parse(const QString& text) {
    QVector<QStringList> out;
    QStringList cur;
    QString tok;
    bool inTok = false, inQuote = false;
    auto endTok = [&] { if (inTok) { cur << tok; tok.clear(); inTok = false; } };
    auto endCmd = [&] { endTok(); if (!cur.isEmpty()) out << cur; cur.clear(); };
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (inQuote) {
            if (c == '\\' && i + 1 < text.size() && (text[i + 1] == '"' || text[i + 1] == '\\')) { tok += text[++i]; continue; }
            if (c == '"') { inQuote = false; continue; }
            tok += c;
            continue;
        }
        if (c == '"') { inQuote = true; inTok = true; continue; }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {   // comment to end of line
            while (i < text.size() && text[i] != '\n') ++i;
            endCmd();
            continue;
        }
        if (c == ';' || c == '\n') { endCmd(); continue; }
        if (c.isSpace()) { endTok(); continue; }
        tok += c; inTok = true;
    }
    endCmd();
    return out;
}

QString System::execute(const QString& text) {
    if (depth_ > 16) return err("too deeply nested (alias or exec loop?)");
    ++depth_;
    QStringList outs;
    for (const QStringList& t : parse(text)) {
        const QString o = runOne(t);
        if (!o.isEmpty()) outs << o;
    }
    --depth_;
    return outs.join('\n');
}

QString System::validate(const Var& v, const QString& text, QString* canonical) const {
    const QString t = text.trimmed();
    switch (v.type) {
    case Type::Bool: {
        const QString l = t.toLower();
        if (l == "1" || l == "on" || l == "true" || l == "yes") { *canonical = "1"; return {}; }
        if (l == "0" || l == "off" || l == "false" || l == "no") { *canonical = "0"; return {}; }
        return err(v.name + " is on/off (1/0)");
    }
    case Type::Int: case Type::Float: {
        bool ok = false;
        double x = t.toDouble(&ok);
        if (!ok) return err(v.name + " needs a number");
        if (!std::isfinite(x)) return err(v.name + " needs a finite number");
        x = std::clamp(x, v.min, v.max);
        *canonical = v.type == Type::Int ? QString::number(std::llround(x)) : fmtNumber(x);
        return {};
    }
    case Type::Choice: {
        const QVector<Option> opts = v.options ? v.options() : QVector<Option>{};
        for (const Option& o : opts) if (o.value.compare(t, Qt::CaseInsensitive) == 0) { *canonical = o.value; return {}; }
        for (const Option& o : opts) if (o.label.compare(t, Qt::CaseInsensitive) == 0) { *canonical = o.value; return {}; }
        if (v.accept && v.accept(t)) { *canonical = t; return {}; }
        QStringList vals;
        for (const Option& o : opts) vals << o.value;
        return err(v.name + " is one of: " + vals.join(", "));
    }
    case Type::String: *canonical = text; return {};
    }
    return err("unknown type");
}

QString System::setVar(const QString& name, const QString& value) {
    auto it = vars_.find(name);
    if (it == vars_.end()) return err("no variable " + name);
    Var& v = it->second;
    if (v.flags & ReadOnly) return err(name + " is read-only");
    QString canon;
    const QString e = validate(v, value, &canon);
    if (!e.isEmpty()) return e;
    const QString before = v.get();
    v.set(canon);
    if (v.get() != before) for (auto& f : changeListeners_) f(v);
    return (v.flags & Restart) ? name + " takes effect the next time the game starts" : QString();
}

QString System::describeText(const Var& v) const {
    QString s = v.name + " = " + v.get() + "  (" + v.display() + ")";
    QStringList info;
    info << QString("default %1").arg(v.defaultValue);
    if (v.type == Type::Int || v.type == Type::Float) info << QString("%1..%2").arg(fmtNumber(v.min), fmtNumber(v.max));
    if (v.type == Type::Choice && v.options) {
        QStringList o;
        for (const Option& op : v.options()) o << op.value;
        info << "options " + o.join("|");
    }
    if (v.flags & Restart) info << "restart";
    if (v.flags & ReadOnly) info << "read-only";
    s += "  [" + info.join(", ") + "]";
    if (!v.description.isEmpty()) s += "\n  " + v.description;
    return s;
}

bool System::isFlight(const QString& name) const {
    if ((name.startsWith('+') || name.startsWith('-')) && actions_.count(name.mid(1))) return true;
    if (const Command* c = command(name)) return c->flags & Flight;
    if (const Var* v = var(name)) return v->flags & Flight;
    return false;
}

QString System::runOne(const QStringList& t) {
    if (t.isEmpty()) return {};
    const QString name = t[0];
    const QStringList args = t.mid(1);
    if (guard_) {   // apps: the target of set/toggle/cycle/inc/reset counts, not the verb
        const bool verb = name == "set" || name == "toggle" || name == "cycle" || name == "inc" || name == "reset";
        const QString e = guard_(verb && !args.isEmpty() ? args[0] : name);
        if (!e.isEmpty()) return e;
    }
    // Actions: +name / -name
    if ((name.startsWith('+') || name.startsWith('-')) && name.size() > 1) {
        const QString a = name.mid(1);
        auto it = actions_.find(a);
        if (it == actions_.end()) return err("no action " + a);
        const bool down = name[0] == '+';
        const bool was = down_.count(a) > 0;
        if (down) down_.insert(a); else down_.erase(a);
        if (was != down && it->second) it->second(down);
        return {};
    }
    if (auto a = aliases_.find(name); a != aliases_.end()) return execute(a->second);
    if (auto c = cmds_.find(name); c != cmds_.end()) return c->second.run(args);
    if (auto v = vars_.find(name); v != vars_.end()) {
        if (args.isEmpty()) return describeText(v->second);
        return setVar(name, args.join(' '));
    }
    return err("unknown command " + name + " (try: help)");
}

void System::releaseAllActions() {
    const std::set<QString> held = down_;
    for (const QString& a : held) runOne({"-" + a});
    heldBy_.clear();
}

const Var* System::var(const QString& name) const { auto it = vars_.find(name); return it == vars_.end() ? nullptr : &it->second; }
const Command* System::command(const QString& name) const { auto it = cmds_.find(name); return it == cmds_.end() ? nullptr : &it->second; }
bool System::actionDown(const QString& name) const { return down_.count(name) > 0; }

QStringList System::names() const {
    QStringList n;
    for (const auto& [k, v] : vars_) n << k;
    for (const auto& [k, v] : cmds_) n << k;
    for (const auto& [k, v] : actions_) n << "+" + k;
    for (const auto& [k, v] : aliases_) n << k;
    n.sort();
    return n;
}

QJsonObject System::describe(const QString& name) const {
    QJsonObject o;
    if (const Var* v = var(name)) {
        o["name"] = v->name; o["kind"] = "variable"; o["type"] = typeName(v->type);
        o["value"] = v->get(); o["display"] = v->display(); o["default"] = v->defaultValue;
        o["description"] = v->description;
        if (!v->unit.isEmpty()) o["unit"] = v->unit;
        if (v->type == Type::Int || v->type == Type::Float) {
            o["min"] = v->min; o["max"] = v->max;
            if (v->step > 0) o["step"] = v->step;
            if (v->displayScale != 1) o["displayScale"] = v->displayScale;
        }
        if (v->type == Type::Choice && v->options) {
            QJsonArray a;
            for (const Option& op : v->options()) a.append(QJsonObject{{"value", op.value}, {"label", op.label.isEmpty() ? op.value : op.label}});
            o["options"] = a;
        }
        QJsonArray f;
        if (v->flags & Archive) f.append("saved");
        if (v->flags & Restart) f.append("restart");
        if (v->flags & ReadOnly) f.append("read-only");
        o["flags"] = f;
    } else if (const Command* c = command(name)) {
        o["name"] = c->name; o["kind"] = "command"; o["usage"] = c->usage; o["description"] = c->description;
    } else if (name.startsWith('+') && actions_.count(name.mid(1))) {
        o["name"] = name; o["kind"] = "action"; o["description"] = actionDesc_.at(name.mid(1)); o["down"] = actionDown(name.mid(1));
    } else if (auto a = aliases_.find(name); a != aliases_.end()) {
        o["name"] = name; o["kind"] = "alias"; o["value"] = a->second;
    }
    return o;
}

QStringList System::complete(const QString& line) const {
    // Complete the last word of the last command on the line.
    const int semi = line.lastIndexOf(';');
    const QString cmd = line.mid(semi + 1);
    QStringList words = cmd.split(' ', Qt::SkipEmptyParts);
    const bool fresh = cmd.endsWith(' ');
    if (fresh || words.isEmpty()) words << QString();
    const QString partial = words.last();
    QStringList out;
    auto add = [&](const QString& c) { if (c.startsWith(partial, Qt::CaseInsensitive)) out << c; };
    if (words.size() == 1) {
        for (const QString& n : names()) add(n);
        return out;
    }
    QString target = words[0];
    int argIndex = words.size() - 2;
    if ((target == "set" || target == "toggle" || target == "cycle" || target == "inc" || target == "reset" || target == "help" ||
         target == "describe") ) {
        if (argIndex == 0) { for (const QString& n : names()) if (target != "set" || var(n)) add(n); return out; }
        target = words[1];
        argIndex -= 1;
    }
    if (target == "bind" && argIndex == 1) { for (const QString& n : names()) add(n); return out; }
    if (const Var* v = var(target); v && argIndex == 0) {
        if (v->type == Type::Bool) { add("1"); add("0"); }
        if (v->type == Type::Choice && v->options) for (const Option& o : v->options()) add(o.value);
    } else if (const Command* c = command(target); c && c->complete) {
        for (const QString& s : c->complete(argIndex, partial)) add(s);
    }
    return out;
}

QString System::commonPrefix(const QStringList& words) {
    if (words.isEmpty()) return {};
    QString p = words[0];
    for (const QString& w : words) {
        int n = 0;
        while (n < p.size() && n < w.size() && p[n].toLower() == w[n].toLower()) ++n;
        p.truncate(n);
    }
    return p;
}

bool System::isCommandText(const QString& text) const {
    const QVector<QStringList> cmds = parse(text);
    if (cmds.isEmpty() || cmds[0].isEmpty()) return false;
    QString w = cmds[0][0];
    if (w.startsWith('+') || w.startsWith('-')) return actions_.count(w.mid(1)) > 0;
    return cmds_.count(w) || vars_.count(w) || aliases_.count(w);
}

QString System::keyId(const QString& key, const QString& context) {
    QString k = key.toUpper(), ctx = context.toLower();
    const int colon = k.indexOf(':');
    if (colon > 0) { ctx = k.left(colon).toLower(); k = k.mid(colon + 1); }
    return ctx + ":" + comboName(keyBase(k), keyMods(k));
}

void System::bind(const QString& key, const QString& command, const QString& context) { binds_[keyId(key, context)] = command; }
void System::unbind(const QString& key, const QString& context) { binds_.erase(keyId(key, context)); }

QString System::bindingFor(const QString& key, const QString& context) const {
    auto it = binds_.find(keyId(key, context));
    return it == binds_.end() ? QString() : it->second;
}

QStringList System::keysFor(const QString& command, const QString& context) const {
    QStringList out;
    const QString pre = context.toLower() + ":";
    for (const auto& [k, c] : binds_)
        if (k.startsWith(pre) && c == command) out << k.mid(pre.size());
    return out;
}

bool System::keyEvent(const QString& key, bool down, const QString& context, int mods) {
    const QString plain = keyId(key, context);
    if (!down) {   // release whatever this key's press ran, even if its bind (or the modifiers) changed meanwhile
        QString id = plain;
        if (auto pa = pressedAs_.find(plain); pa != pressedAs_.end()) { id = pa->second; pressedAs_.erase(pa); }
        auto h = heldBy_.find(id);
        if (h == heldBy_.end()) return binds_.count(id) > 0;
        for (const QString& a : h->second) runOne({"-" + a});
        heldBy_.erase(h);
        return true;
    }
    QString id = plain;
    const QString ctxPart = plain.left(plain.indexOf(':') + 1), base = plain.mid(ctxPart.size());
    if (const QString combo = ctxPart + comboName(base, mods); combo != plain && binds_.count(combo)) id = combo;
    auto it = binds_.find(id);
    if (it == binds_.end()) return false;
    pressedAs_[plain] = id;
    QStringList held;
    for (const QStringList& t : parse(it->second))
        if (!t.isEmpty() && t[0].startsWith('+') && actions_.count(t[0].mid(1))) held << t[0].mid(1);
    if (!held.isEmpty()) heldBy_[id] = held;
    print(execute(it->second));
    return true;
}

QString System::archiveText() const {
    QStringList l{"// Jovian Skies settings, written by the game. Put your own commands in autoexec.cfg."};
    for (const auto& [n, v] : vars_)
        if (v.flags & Archive) l << QString("set %1 %2").arg(n, quoted(v.get()));
    // Binds: back to the defaults, then only the differences, so defaults added in later versions still arrive.
    l << "unbindall default";
    for (const auto& [k, c] : defaultBindMap_)
        if (!binds_.count(k)) l << QString("unbind %1").arg(k.startsWith(':') ? k.mid(1) : k);
    for (const auto& [k, c] : binds_) {
        const auto d = defaultBindMap_.find(k);
        if (d != defaultBindMap_.end() && d->second == c) continue;
        const QString key = k.startsWith(':') ? k.mid(1) : k;
        l << QString("bind %1 %2").arg(key, quoted(c));
    }
    return l.join('\n') + '\n';
}

void System::setDefaultBinds(const QString& script) {
    defaultBinds_ = script;
    const auto before = binds_;
    binds_.clear();
    execute(script);
    defaultBindMap_ = binds_;
    for (const auto& [k, c] : before) binds_.emplace(k, c);   // anything bound earlier stays
}

int System::addMissingDefaultBinds() {
    std::set<QString> bound;
    for (const auto& [k, c] : binds_) bound.insert(c);
    int n = 0;
    for (const auto& [k, c] : defaultBindMap_)
        if (!binds_.count(k) && !bound.count(c)) { binds_[k] = c; ++n; }
    return n;
}

void System::addBuiltins() {
    addCommand("help", "[name]", "Describe a command or variable; with no name, explain the console.", [this](const QStringList& a) -> QString {
        if (a.isEmpty())
            return "Type a command or variable. Variables: 'name' shows it, 'name value' sets it. 'list [prefix]' lists names; "
                   "Tab completes. Examples: video.msaa 4 / toggle ui.hud / hangar.open / bind F6 \"cycle video.preset\"";
        if (const Var* v = var(a[0])) return describeText(*v);
        if (const Command* c = command(a[0])) return c->name + " " + c->usage + "\n  " + c->description;
        const QString an = a[0].startsWith('+') ? a[0].mid(1) : a[0];
        if (actions_.count(an)) return "+" + an + " (held action)\n  " + actionDesc_.at(an);
        if (auto al = aliases_.find(a[0]); al != aliases_.end()) return a[0] + " is an alias for: " + al->second;
        return err("nothing called " + a[0]);
    });
    addCommand("list", "[prefix]", "List commands, variables and actions (optionally those starting with prefix).", [this](const QStringList& a) {
        QStringList out;
        for (const QString& n : names()) {
            if (!a.isEmpty() && !n.startsWith(a[0], Qt::CaseInsensitive) && !(n.startsWith('+') && n.mid(1).startsWith(a[0]))) continue;
            if (const Var* v = var(n)) out << QString("%1 = %2").arg(n, v->display());
            else out << n;
        }
        return out.join('\n');
    });
    addCommand("set", "<variable> <value>", "Set a variable.", [this](const QStringList& a) {
        if (a.size() < 2) return err("usage: set <variable> <value>");
        return setVar(a[0], a.mid(1).join(' '));
    });
    addCommand("reset", "<variable>", "Set a variable back to its default.", [this](const QStringList& a) {
        const Var* v = a.isEmpty() ? nullptr : var(a[0]);
        return v ? setVar(a[0], v->defaultValue) : err("usage: reset <variable>");
    });
    addCommand("toggle", "<variable> [a b]", "Flip a bool, or switch between two values.", [this](const QStringList& a) {
        const Var* v = a.isEmpty() ? nullptr : var(a[0]);
        if (!v) return err("usage: toggle <variable> [a b]");
        if (a.size() >= 3) return setVar(a[0], v->get() == a[1] ? a[2] : a[1]);
        if (v->type != Type::Bool) return err(a[0] + " is not on/off; use cycle or give two values");
        return setVar(a[0], v->on() ? "0" : "1");
    });
    addCommand("cycle", "<variable> [-1]", "Step a choice to its next option (or back with -1).", [this](const QStringList& a) {
        const Var* v = a.isEmpty() ? nullptr : var(a[0]);
        if (!v || v->type != Type::Choice || !v->options) return err("usage: cycle <choice variable> [-1]");
        const QVector<Option> o = v->options();
        if (o.isEmpty()) return QString();
        int i = 0;
        for (int k = 0; k < o.size(); ++k) if (o[k].value == v->get()) i = k;
        const int dir = a.size() > 1 && a[1].toInt() < 0 ? -1 : 1;
        return setVar(a[0], o[(i + dir + o.size()) % o.size()].value);
    });
    addCommand("inc", "<variable> [amount]", "Add to a number (default: its step).", [this](const QStringList& a) {
        const Var* v = a.isEmpty() ? nullptr : var(a[0]);
        if (!v || (v->type != Type::Int && v->type != Type::Float)) return err("usage: inc <number variable> [amount]");
        const double d = a.size() > 1 ? a[1].toDouble() : (v->step > 0 ? v->step : 1);
        return setVar(a[0], fmtNumber(v->number() + d));
    });
    addCommand("echo", "<text>", "Print text.", [](const QStringList& a) { return a.join(' '); });
    addCommand("describe", "<name>", "Print a variable, command or action as JSON (type, value, options, limits).", [this](const QStringList& a) {
        if (a.isEmpty()) return err("usage: describe <name>");
        const QJsonObject o = describe(a[0]);
        return o.isEmpty() ? err("nothing called " + a[0]) : QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    });
    addCommand("alias", "<name> [commands]", "Name a command sequence; with no commands, show it.", [this](const QStringList& a) {
        if (a.isEmpty()) {
            QStringList out;
            for (const auto& [k, v] : aliases_) out << k + " = " + v;
            return out.join('\n');
        }
        if (vars_.count(a[0]) || cmds_.count(a[0])) return err(a[0] + " is already a command or variable");
        if (a.size() == 1) { auto it = aliases_.find(a[0]); return it == aliases_.end() ? err("no alias " + a[0]) : a[0] + " = " + it->second; }
        aliases_[a[0]] = a.mid(1).join(' ');
        return QString();
    });
    addCommand("unalias", "<name>", "Remove an alias.", [this](const QStringList& a) {
        if (a.isEmpty() || !aliases_.erase(a[0])) return err("no such alias");
        return QString();
    });
    addCommand("exec", "<file>", "Run the commands in a file.", [this](const QStringList& a) {
        if (a.isEmpty()) return err("usage: exec <file>");
        QFile f(a[0]);
        if (!f.open(QIODevice::ReadOnly)) return err("cannot read " + a[0]);
        return execute(QString::fromUtf8(f.readAll()));
    });
    addCommand("bind", "<key> [command] | <command>", "Bind a key (e.g. W, F6, CTRL+T, MOUSE4, MWHEELUP, hangar:S) to commands; with no command, show it. "
               "With only a command, press the key (or button, wheel, combination) to bind it to.",
               [this](const QStringList& a) {
        if (a.isEmpty()) return err("usage: bind <key> [command]  or  bind <command> (then press the key)");
        if (!validKey(a[0].section(':', -1))) {
            const QString command = a.join(' ');
            if (onCaptureBind && isCommandText(command)) { onCaptureBind(command); return QString("press the key to bind to: %1").arg(command); }
            return err("unknown key " + a[0]);
        }
        const QString k = a[0].section(':', -1).toUpper();
        if (k == "ESCAPE" || k == "`") return err(k + " is reserved for the menu and console");
        if (a.size() == 1) { const QString b = bindingFor(a[0]); return b.isEmpty() ? a[0] + " is not bound" : a[0] + " = " + b; }
        bind(a[0], a.mid(1).join(' '));
        return QString();
    });
    addCommand("unbind", "<key>", "Remove a key's bind.", [this](const QStringList& a) {
        if (a.isEmpty()) return err("usage: unbind <key>");
        unbind(a[0]);
        return QString();
    });
    addCommand("unbindall", "[default]", "Remove every bind (or restore the default binds).", [this](const QStringList& a) {
        binds_.clear();
        if (!a.isEmpty() && a[0] == "default") execute(defaultBinds_);
        return QString();
    });
    addCommand("binds", "[context]", "List the binds (all, or one context such as hangar).", [this](const QStringList& a) {
        QStringList out;
        const QString pre = a.isEmpty() ? QString() : a[0].toLower() + ":";
        for (const auto& [k, c] : binds_) {
            if (!pre.isEmpty() && !k.startsWith(pre)) continue;
            out << QString("%1 = %2").arg(k.startsWith(':') ? k.mid(1) : k, c);
        }
        return out.join('\n');
    });
}

// ---------------- Key names ----------------

namespace {
struct KeyName { int code; const char* name; };
const KeyName kKeys[] = {
    {Qt::Key_Space, "SPACE"}, {Qt::Key_Tab, "TAB"}, {Qt::Key_Backtab, "TAB"}, {Qt::Key_Return, "ENTER"}, {Qt::Key_Enter, "KP_ENTER"},
    {Qt::Key_Escape, "ESCAPE"}, {Qt::Key_Backspace, "BACKSPACE"}, {Qt::Key_Insert, "INS"}, {Qt::Key_Delete, "DEL"},
    {Qt::Key_Home, "HOME"}, {Qt::Key_End, "END"}, {Qt::Key_PageUp, "PGUP"}, {Qt::Key_PageDown, "PGDN"},
    {Qt::Key_Up, "UP"}, {Qt::Key_Down, "DOWN"}, {Qt::Key_Left, "LEFT"}, {Qt::Key_Right, "RIGHT"},
    {Qt::Key_Shift, "SHIFT"}, {Qt::Key_Control, "CTRL"}, {Qt::Key_Alt, "ALT"}, {Qt::Key_Meta, "META"}, {Qt::Key_AltGr, "ALTGR"},
    {Qt::Key_CapsLock, "CAPSLOCK"}, {Qt::Key_Pause, "PAUSE"},
    {Qt::Key_QuoteLeft, "`"}, {Qt::Key_Minus, "-"}, {Qt::Key_Equal, "="}, {Qt::Key_Plus, "+"}, {Qt::Key_BracketLeft, "["},
    {Qt::Key_BracketRight, "]"}, {Qt::Key_Backslash, "\\"}, {Qt::Key_Semicolon, "SEMICOLON"}, {Qt::Key_Apostrophe, "'"},
    {Qt::Key_Comma, ","}, {Qt::Key_Period, "."}, {Qt::Key_Slash, "/"},
};
}

QString keyName(int k) {
    if (k >= Qt::Key_A && k <= Qt::Key_Z) return QString(QChar('A' + (k - Qt::Key_A)));
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return QString(QChar('0' + (k - Qt::Key_0)));
    if (k >= Qt::Key_F1 && k <= Qt::Key_F35) return QString("F%1").arg(k - Qt::Key_F1 + 1);
    if (k >= kKeypad && k <= kKeypad + 9) return QString("KP_%1").arg(k - kKeypad);
    if (k == kKeypadPlus) return "KP_PLUS";
    if (k == kKeypadMinus) return "KP_MINUS";
    if (k == kKeypadPeriod) return "KP_PERIOD";
    for (const KeyName& n : kKeys) if (n.code == k) return n.name;
    return {};
}

int keyCode(const QString& name) {
    const QString n = name.toUpper();
    if (n.size() == 1 && n[0] >= 'A' && n[0] <= 'Z') return Qt::Key_A + (n[0].unicode() - 'A');
    if (n.size() == 1 && n[0] >= '0' && n[0] <= '9') return Qt::Key_0 + (n[0].unicode() - '0');
    if (n.size() >= 2 && n[0] == 'F') { bool ok = false; const int f = n.mid(1).toInt(&ok); if (ok && f >= 1 && f <= 35) return Qt::Key_F1 + f - 1; }
    if (n.size() == 4 && n.startsWith("KP_") && n[3] >= '0' && n[3] <= '9') return kKeypad + (n[3].unicode() - '0');
    if (n == "KP_PLUS") return kKeypadPlus;
    if (n == "KP_MINUS") return kKeypadMinus;
    if (n == "KP_PERIOD") return kKeypadPeriod;
    for (const KeyName& k : kKeys) if (n == k.name) return k.code;
    return 0;
}

int modOfKey(const QString& base) {
    const QString b = base.toUpper();
    return b == "CTRL" ? ModCtrl : b == "ALT" ? ModAlt : b == "SHIFT" ? ModShift : b == "META" ? ModMeta : 0;
}

namespace {
// "CTRL+SHIFT+T" -> {"CTRL","SHIFT"}, "T"; "CTRL++" -> {"CTRL"}, "+"; "+" -> {}, "+"
void splitCombo(const QString& name, QStringList& mods, QString& base) {
    const QString n = name.toUpper();
    mods.clear();
    if (n == "+" || !n.contains('+')) { base = n; return; }
    QString pre;
    if (n.endsWith("++")) { base = "+"; pre = n.left(n.size() - 2); }
    else { const int i = n.lastIndexOf('+'); base = n.mid(i + 1); pre = n.left(i); }
    mods = pre.split('+');
}
}

QString keyBase(const QString& name) { QStringList m; QString b; splitCombo(name, m, b); return b; }

int keyMods(const QString& name) {
    QStringList m; QString b;
    splitCombo(name, m, b);
    int bits = 0;
    for (const QString& x : m) bits |= modOfKey(x);
    return bits;
}

QString comboName(const QString& base, int mods) {
    const QString b = base.toUpper();
    mods &= ~modOfKey(b);
    QString out;
    if (mods & ModCtrl) out += "CTRL+";
    if (mods & ModAlt) out += "ALT+";
    if (mods & ModShift) out += "SHIFT+";
    if (mods & ModMeta) out += "META+";
    return out + b;
}

QString mouseButtonName(int b) {
    if (b <= 0 || (b & (b - 1))) return {};   // one button
    int i = 0;
    while ((1 << i) != b) ++i;
    return QString("MOUSE%1").arg(i + 1);
}

bool validKey(const QString& name) {
    QStringList mods; QString n;
    splitCombo(name, mods, n);
    for (const QString& m : mods) if (!modOfKey(m)) return false;
    if (!mods.isEmpty() && modOfKey(n)) return false;   // "CTRL+SHIFT": hold one, bind the other on its own
    if (keyCode(n)) return true;
    if (n == "MWHEELUP" || n == "MWHEELDOWN" || n == "MWHEELLEFT" || n == "MWHEELRIGHT") return true;
    if (n.startsWith("MOUSE")) { bool ok = false; const int i = n.mid(5).toInt(&ok); return ok && i >= 1 && i <= 27; }
    return false;
}

QString prettyKey(const QString& name) {
    QStringList mods; QString k;
    splitCombo(name, mods, k);
    if (!mods.isEmpty()) {
        QString out;
        for (const QString& m : {"CTRL", "ALT", "SHIFT", "META"}) if (keyMods(name) & modOfKey(m)) out += prettyKey(m) + "+";
        return out + prettyKey(k);
    }
    if (k == "MOUSE1") return "Left mouse";
    if (k == "MOUSE2") return "Right mouse";
    if (k == "MOUSE3") return "Middle mouse";
    if (k == "MOUSE4") return "Mouse 4 (back)";
    if (k == "MOUSE5") return "Mouse 5 (forward)";
    if (k.startsWith("MOUSE")) return "Mouse " + k.mid(5);
    if (k == "MWHEELUP") return "Wheel up";
    if (k == "MWHEELDOWN") return "Wheel down";
    if (k == "MWHEELLEFT") return "Wheel left";
    if (k == "MWHEELRIGHT") return "Wheel right";
    if (k.startsWith("KP_")) return "Keypad " + k.mid(3);
    return k.size() <= 1 ? k : k.at(0) + k.mid(1).toLower();
}

} // namespace sj::cmd
