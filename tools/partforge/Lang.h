#pragma once
// The .forge language: a small declarative notation for parts (docs/partforge/).
//
// Everything is one statement shape:   name  positional...  key=value...  { children }
// A statement ends at the end of its line (or ';'). Arithmetic is written inside parentheses. This file only knows that
// grammar and how to evaluate values; what the statements mean is in Build.cpp.

#include "core/Math.h"

#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace forge {

using sj::Vec3;

struct Loc { QString file; int line = 0; };

struct Error : std::runtime_error {
    Error(const Loc& l, const QString& what)
        : std::runtime_error(QStringLiteral("%1:%2: %3").arg(l.file).arg(l.line).arg(what).toStdString()) {}
    explicit Error(const QString& what) : std::runtime_error(what.toStdString()) {}
};

struct Value {
    enum Type { None, Num, Vec, Str, Bool } t = None;   // Bool: only a spec's true or false
    std::vector<double> n;   // Num: 1 entry; Vec: 2 or more; Bool: 0 or 1
    QString s;
    Value() = default;
    Value(double v) : t(Num), n{v} {}
    explicit Value(const QString& v) : t(Str), s(v) {}
    explicit Value(const Vec3& v) : t(Vec), n{v.x, v.y, v.z} {}
};

struct Expr {
    enum Op { Const, Name, Anchor, Vector, Neg, Bin, Call, Member } op = Const;
    Value value;               // Const
    QString name;              // Name, Anchor, Call; Bin: the operator; Member: x, y or z
    std::vector<Expr> kids;
    Loc loc;
};

struct Stmt {
    QString name;
    std::vector<Expr> args;
    std::vector<std::pair<QString, Expr>> attrs;
    std::vector<Stmt> kids;
    bool block = false;
    Loc loc;
};

std::vector<Stmt> parse(const QString& text, const QString& file);

// Names visible to an expression. Scopes nest; a name that isn't a variable evaluates to itself as text, so materials
// and options need no quotes.
struct Scope {
    const Scope* up = nullptr;
    std::map<QString, Value> vars;
    const Value* find(const QString& n) const {
        for (const Scope* s = this; s; s = s->up) { auto it = s->vars.find(n); if (it != s->vars.end()) return &it->second; }
        return nullptr;
    }
};
using AnchorFn = std::function<Vec3(const QString&, const Loc&)>;   // resolves @name, in the frame of the statement using it
Value eval(const Expr& e, const Scope& scope, const AnchorFn& anchor);

} // namespace forge
