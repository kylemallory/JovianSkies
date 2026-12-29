#include "Lang.h"

#include <cmath>

namespace forge {
namespace {

struct Tok {
    enum T { Id, Num, Str, Anchor, Sym, End, Eof } t = Eof;
    QString s;
    double n = 0;
    int line = 0;
    bool spaceBefore = false;
};

std::vector<Tok> lex(const QString& src, const QString& file) {
    std::vector<Tok> out;
    int line = 1, paren = 0;
    bool space = true;
    const int N = int(src.size());
    auto idStart = [](QChar c) { return c.isLetter() || c == '_'; };
    auto idChar = [](QChar c) { return c.isLetterOrNumber() || c == '_'; };
    auto push = [&](Tok::T t, const QString& s, double n = 0) { out.push_back({t, s, n, line, space}); space = false; };
    for (int i = 0; i < N;) {
        const QChar c = src[i];
        if (c == '\n') { if (!paren) push(Tok::End, "newline"); ++line; ++i; space = true; continue; }
        if (c.isSpace()) { ++i; space = true; continue; }
        if (c == '#') { while (i < N && src[i] != '\n') ++i; continue; }   // comment (colours are quoted: "#a0a0a0")
        if (c == '"') {
            const int b = ++i;
            while (i < N && src[i] != '"' && src[i] != '\n') ++i;
            if (i >= N || src[i] != '"') throw Error({file, line}, "text isn't closed with \"");
            push(Tok::Str, src.mid(b, i - b)); ++i; continue;
        }
        if (c.isDigit() || (c == '.' && i + 1 < N && src[i + 1].isDigit())) {
            const int b = i;
            while (i < N && (src[i].isDigit() || src[i] == '.')) ++i;
            if (i < N && (src[i] == 'e' || src[i] == 'E') && i + 1 < N && (src[i + 1].isDigit() || src[i + 1] == '-' || src[i + 1] == '+')) {
                i += 2; while (i < N && src[i].isDigit()) ++i;
            }
            bool ok = false;
            double v = src.mid(b, i - b).toDouble(&ok);
            const int u = i;
            while (i < N && idChar(src[i])) ++i;
            const QString unit = src.mid(u, i - u);
            if (unit == "mm") v *= 1e-3;
            else if (unit == "cm") v *= 1e-2;
            else if (!unit.isEmpty() && unit != "m" && unit != "deg") ok = false;
            if (!ok) throw Error({file, line}, "bad number \"" + src.mid(b, i - b) + "\" (units: mm, cm, m, deg)");
            push(Tok::Num, src.mid(b, i - b), v); continue;
        }
        if (idStart(c)) {
            const int b = i;
            // '-' joins words outside parentheses (side-stick); inside them it is minus
            while (i < N && (idChar(src[i]) || (!paren && src[i] == '-' && i + 1 < N && idChar(src[i + 1])))) ++i;
            push(Tok::Id, src.mid(b, i - b)); continue;
        }
        if (c == '@') {
            const int b = ++i;
            while (i < N && (idChar(src[i]) || src[i] == '.')) ++i;
            push(Tok::Anchor, src.mid(b, i - b)); continue;
        }
        if (c == ';') { push(Tok::End, ";"); ++i; continue; }
        const QString two = src.mid(i, 2);
        if (two == "<=" || two == ">=" || two == "==" || two == "!=") { push(Tok::Sym, two); i += 2; continue; }
        if (!QStringLiteral("(){}=,+-*/<>.%").contains(c)) throw Error({file, line}, QString("unexpected character '%1'").arg(c));
        if (c == '(') ++paren;
        if (c == ')') paren = std::max(0, paren - 1);
        push(Tok::Sym, QString(c)); ++i;
    }
    push(Tok::End, "end");
    push(Tok::Eof, "end of file");
    return out;
}

class Parser {
public:
    Parser(const QString& text, const QString& file) : file_(file), t_(lex(text, file)) {}
    std::vector<Stmt> file() {
        auto v = block();
        if (cur().t != Tok::Eof) fail("unexpected '" + cur().s + "'");
        return v;
    }

private:
    const Tok& cur() const { return t_[i_]; }
    bool sym(const char* s) const { return cur().t == Tok::Sym && cur().s == QLatin1String(s); }
    Loc loc() const { return {file_, cur().line}; }
    [[noreturn]] void fail(const QString& w) const { throw Error(loc(), w); }
    void expect(const char* s) { if (!sym(s)) fail(QString("expected '%1' before '%2'").arg(s, cur().s)); ++i_; }

    std::vector<Stmt> block() {
        std::vector<Stmt> out;
        for (;;) {
            while (cur().t == Tok::End) ++i_;
            if (cur().t == Tok::Eof || sym("}")) return out;
            out.push_back(stmt());
        }
    }
    Stmt stmt() {
        if (cur().t != Tok::Id) fail("expected a statement, found '" + cur().s + "'");
        Stmt s;
        s.name = cur().s; s.loc = loc(); ++i_;
        while (cur().t != Tok::End && cur().t != Tok::Eof && !sym("}")) {
            if (sym("{")) {
                ++i_;
                s.block = true;
                s.kids = block();
                expect("}");
                break;
            }
            if (cur().t == Tok::Id && t_[i_ + 1].t == Tok::Sym && t_[i_ + 1].s == "=") {
                const QString key = cur().s;
                for (const auto& [k, e] : s.attrs) if (k == key) fail("\"" + key + "\" is given twice");
                i_ += 2;
                s.attrs.push_back({key, atom()});
            } else {
                s.args.push_back(atom());
            }
        }
        return s;
    }
    Expr make(Expr::Op op, const QString& name = {}) const { Expr e; e.op = op; e.name = name; e.loc = loc(); return e; }

    // A value as written in a statement: a literal, a name, or anything in parentheses
    Expr atom() {
        if (sym("-")) { Expr e = make(Expr::Neg); ++i_; e.kids.push_back(primary()); return e; }
        return primary();
    }
    Expr primary() {
        Expr e;
        const Tok t = cur();
        switch (t.t) {
        case Tok::Num: e = make(Expr::Const); e.value = Value(t.n); ++i_; break;
        case Tok::Str: e = make(Expr::Const); e.value = Value(t.s); ++i_; break;
        case Tok::Anchor: e = make(Expr::Anchor, t.s); ++i_; break;
        case Tok::Id:
            e = make(Expr::Name, t.s); ++i_;
            if (sym("(") && !cur().spaceBefore) { e.op = Expr::Call; ++i_; e.kids = list(); }
            break;
        default:
            if (!sym("(")) fail("expected a value, found '" + t.s + "'");
            e = make(Expr::Vector); ++i_;
            e.kids = list();
            if (e.kids.empty()) fail("empty parentheses");
            if (e.kids.size() == 1) { Expr k = e.kids[0]; e = k; }
        }
        while (sym(".") && !cur().spaceBefore && t_[i_ + 1].t == Tok::Id) {
            ++i_;
            Expr m = make(Expr::Member, cur().s); ++i_;
            m.kids.push_back(e);
            e = m;
        }
        return e;
    }
    std::vector<Expr> list() {
        std::vector<Expr> v;
        while (!sym(")")) {
            v.push_back(binary(0));
            if (sym(",")) ++i_; else if (!sym(")")) fail("expected ',' or ')' before '" + cur().s + "'");
        }
        ++i_;
        return v;
    }
    Expr binary(int level) {
        static const std::vector<QStringList> ops{{"<", ">", "<=", ">=", "==", "!="}, {"+", "-"}, {"*", "/", "%"}};
        if (level == int(ops.size())) return atomUnary();
        Expr a = binary(level + 1);
        while (cur().t == Tok::Sym && ops[size_t(level)].contains(cur().s)) {
            Expr e = make(Expr::Bin, cur().s); ++i_;
            e.kids.push_back(a);
            e.kids.push_back(binary(level + 1));
            a = e;
        }
        return a;
    }
    Expr atomUnary() {
        if (sym("-")) { Expr e = make(Expr::Neg); ++i_; e.kids.push_back(atomUnary()); return e; }
        return primary();
    }

    QString file_;
    std::vector<Tok> t_;
    size_t i_ = 0;
};

} // namespace

std::vector<Stmt> parse(const QString& text, const QString& file) { return Parser(text, file).file(); }

Value eval(const Expr& e, const Scope& sc, const AnchorFn& anchor) {
    auto numeric = [&](const Value& v) {
        if (v.t != Value::Num && v.t != Value::Vec)
            throw Error(e.loc, v.t == Value::Str ? "\"" + v.s + "\" is not a number or a known name" : "missing value");
    };
    switch (e.op) {
    case Expr::Const: return e.value;
    case Expr::Name: {
        if (const Value* v = sc.find(e.name)) return *v;
        if (e.name == "pi") return Value(sj::kPi);
        return Value(e.name);
    }
    case Expr::Anchor: return Value(anchor(e.name, e.loc));
    case Expr::Vector: {
        Value v; v.t = Value::Vec;
        for (const Expr& k : e.kids) {
            const Value c = eval(k, sc, anchor);
            numeric(c);
            if (c.t != Value::Num) throw Error(e.loc, "a vector's entries must be single numbers");
            v.n.push_back(c.n[0]);
        }
        return v;
    }
    case Expr::Neg: {
        Value v = eval(e.kids[0], sc, anchor);
        numeric(v);
        for (double& x : v.n) x = -x;
        return v;
    }
    case Expr::Member: {
        const Value v = eval(e.kids[0], sc, anchor);
        const int i = e.name == "x" ? 0 : e.name == "y" ? 1 : e.name == "z" ? 2 : -1;
        if (i < 0 || v.t != Value::Vec || i >= int(v.n.size())) throw Error(e.loc, "no \"." + e.name + "\" on this value");
        return Value(v.n[size_t(i)]);
    }
    case Expr::Bin: {
        Value a = eval(e.kids[0], sc, anchor), b = eval(e.kids[1], sc, anchor);
        if ((e.name == "==" || e.name == "!=") && a.t == Value::Str && b.t == Value::Str) return Value(double((a.s == b.s) == (e.name == "==")));
        numeric(a); numeric(b);
        const bool scalarB = b.t == Value::Num, scalarA = a.t == Value::Num;
        const QString& o = e.name;
        if (!scalarA && !scalarB && (a.n.size() != b.n.size() || (o != "+" && o != "-"))) throw Error(e.loc, "can't apply '" + o + "' to these vectors");
        if (scalarA != scalarB && o != "*" && !(o == "/" && scalarB)) throw Error(e.loc, "can't apply '" + o + "' to a number and a vector");
        Value r = scalarA ? b : a;
        for (size_t i = 0; i < r.n.size(); ++i) {
            const double x = a.n[scalarA ? 0 : i], y = b.n[scalarB ? 0 : i];
            if ((o == "/" || o == "%") && y == 0) throw Error(e.loc, "division by zero");
            r.n[i] = o == "+" ? x + y : o == "-" ? x - y : o == "*" ? x * y : o == "/" ? x / y : o == "%" ? std::fmod(x, y)
                   : o == "<" ? x < y : o == ">" ? x > y : o == "<=" ? x <= y : o == ">=" ? x >= y : o == "==" ? x == y : x != y;
        }
        return r;
    }
    case Expr::Call: {
        std::vector<double> a;
        for (const Expr& k : e.kids) {
            const Value v = eval(k, sc, anchor);
            numeric(v);
            if (v.t != Value::Num) throw Error(e.loc, e.name + "() takes single numbers");
            a.push_back(v.n[0]);
        }
        auto need = [&](size_t n) { if (a.size() != n) throw Error(e.loc, QString("%1() takes %2 value(s)").arg(e.name).arg(n)); };
        const QString& f = e.name;
        if (f == "sin") { need(1); return Value(std::sin(a[0] * sj::kDeg)); }   // angles are in degrees everywhere
        if (f == "cos") { need(1); return Value(std::cos(a[0] * sj::kDeg)); }
        if (f == "tan") { need(1); return Value(std::tan(a[0] * sj::kDeg)); }
        if (f == "atan2") { need(2); return Value(std::atan2(a[0], a[1]) / sj::kDeg); }
        if (f == "sqrt") { need(1); return Value(std::sqrt(std::max(0.0, a[0]))); }
        if (f == "abs") { need(1); return Value(std::fabs(a[0])); }
        if (f == "floor") { need(1); return Value(std::floor(a[0])); }
        if (f == "min") { need(2); return Value(std::min(a[0], a[1])); }
        if (f == "max") { need(2); return Value(std::max(a[0], a[1])); }
        if (f == "lerp") { need(3); return Value(a[0] + (a[1] - a[0]) * a[2]); }
        if (f == "if") { need(3); return Value(a[0] != 0 ? a[1] : a[2]); }
        throw Error(e.loc, "unknown function " + f + "()");
    }
    }
    return {};
}

} // namespace forge
