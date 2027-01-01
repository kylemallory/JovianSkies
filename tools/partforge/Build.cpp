#include "Build.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace forge {

static QVector3D linear(const QString& hex, float scale = 1) {
    const QColor c(hex);
    auto l = [&](double v) { return float(std::pow(v, 2.2)) * scale; };   // as the game's palette loader
    return {l(c.redF()), l(c.greenF()), l(c.blueF())};
}

Materials loadPalette(const QString& file) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) throw Error("cannot read the palette " + file);
    Materials out;
    for (const QJsonValue& v : QJsonDocument::fromJson(f.readAll()).object().value("materials").toArray()) {
        const QJsonObject o = v.toObject();
        Material m;
        m.name = o["name"].toString();
        m.color = linear(o["color"].toString());
        m.metal = float(o["metal"].toDouble(0.2)); m.rough = float(o["rough"].toDouble(0.6));
        if (o.contains("emissive")) m.emissive = linear(o["emissive"].toString(), float(o["emissiveScale"].toDouble(1)));
        out[m.name] = m;
    }
    if (out.empty()) throw Error("no materials in the palette " + file);
    return out;
}

static sj::Quat axisTurn(const Vec3& axis, double deg) { return sj::Quat::fromAxisAngle(axis, deg * sj::kDeg); }
static sj::Quat euler(const Vec3& r) { return axisTurn({0, 0, 1}, r.z) * axisTurn({0, 1, 0}, r.y) * axisTurn({1, 0, 0}, r.x); }   // X, then Y, then Z: as the game's files
static sj::Quat aimZ(const Vec3& dir) {   // the shortest turn taking +Z to dir
    const Vec3 d = normalized(dir), z{0, 0, 1};
    const double c = dot(z, d);
    if (c > 1 - 1e-12) return {};
    if (c < -1 + 1e-12) return axisTurn({1, 0, 0}, 180);
    return sj::Quat::fromAxisAngle(cross(z, d), std::acos(c));
}

// The values given to one statement. Whatever isn't asked for by the time done() runs is a mistake in the file.
class Args {
public:
    Args(const Stmt& s, const Scope& sc, AnchorFn a) : s_(s), sc_(sc), anchor_(std::move(a)) {}
    bool has(const QString& k) const { return raw(k); }
    const Expr* raw(const QString& k) const { for (const auto& [n, e] : s_.attrs) if (n == k) return &e; return nullptr; }
    double num(const QString& k, double def) { const Expr* e = use(k); return e ? number(*e, k) : def; }
    double need(const QString& k) { if (!has(k)) throw Error(s_.loc, s_.name + " needs " + k + "="); return num(k, 0); }
    double positive(const QString& k) { const double v = need(k); if (v <= 0) throw Error(s_.loc, k + "= must be more than 0"); return v; }
    double least0(const QString& k, double def) { const double v = num(k, def); if (v < 0) throw Error(s_.loc, k + "= can't be negative"); return v; }
    Vec3 vec(const QString& k, const Vec3& def) { const Expr* e = use(k); return e ? vector(*e, k) : def; }
    Vec3 needVec(const QString& k) { if (!has(k)) throw Error(s_.loc, s_.name + " needs " + k + "="); return vec(k, {}); }
    std::vector<double> list(const QString& k) { const Expr* e = use(k); if (!e) return {}; const Value v = eval(*e, sc_, anchor_); if (v.t == Value::Str) throw Error(e->loc, k + "= must be numbers"); return v.n; }
    QString str(const QString& k, const QString& def) { const Expr* e = use(k); return e ? text(*e, k) : def; }
    QString option(const QString& k, const QString& def, const QStringList& allowed) {
        const QString v = str(k, def);
        if (!allowed.contains(v)) throw Error(s_.loc, k + "= must be one of: " + allowed.join(", "));
        return v;
    }
    int count() const { return int(s_.args.size()); }
    QString word(int i, const QString& what) { if (i >= count()) throw Error(s_.loc, s_.name + " needs " + what); usedArgs_ = std::max(usedArgs_, i + 1); return text(s_.args[size_t(i)], what); }
    double value(int i, const QString& what) { if (i >= count()) throw Error(s_.loc, s_.name + " needs " + what); usedArgs_ = std::max(usedArgs_, i + 1); return number(s_.args[size_t(i)], what); }
    Value any(const Expr& e) { return eval(e, sc_, anchor_); }
    // A spec's figure: a number, a vector, true or false, or text in quotes (any other bare word is more likely a mistyped name)
    Value figure(const QString& k, const Expr& e) {
        used_.insert(k);
        const Value v = any(e);
        if (v.t == Value::Str && e.op != Expr::Const && (v.s == "true" || v.s == "false")) { Value b(v.s == "true" ? 1. : 0.); b.t = Value::Bool; return b; }
        if (v.t != Value::Vec && !(v.t == Value::Str && e.op == Expr::Const)) return Value(number(e, k));
        return v;
    }
    void allow(const QString& k) { used_.insert(k); }
    void done(bool block) const {
        for (const auto& [k, e] : s_.attrs) if (!used_.contains(k)) throw Error(e.loc, s_.name + " has no \"" + k + "=\"");
        if (count() > usedArgs_) throw Error(s_.loc, QString("%1 takes %2 plain value(s), not %3").arg(s_.name).arg(usedArgs_).arg(count()));
        if (s_.block && !block) throw Error(s_.loc, s_.name + " takes no { }");
        if (!s_.block && block) throw Error(s_.loc, s_.name + " needs { }");
    }
    // at=, rot= or dir=, scale=, mirror=: the placement every shape and group understands
    Xf place() {
        Xf x = Xf::move(vec("at", {}));
        if (has("rot") && has("dir")) throw Error(s_.loc, "use either rot= or dir=, not both");
        if (has("rot")) x = x * Xf::turn(euler(vec("rot", {})));
        if (has("dir")) x = x * Xf::turn(aimZ(vec("dir", {0, 0, 1})));
        if (has("scale")) { const double k = positive("scale"); x = x * Xf::size(k, k, k); }
        if (has("mirror")) { const QString m = option("mirror", "", {"x", "y", "z"}); x = x * flip(m); }
        return x;
    }
    static Xf flip(const QString& m) { return Xf::size(m == "x" ? -1 : 1, m == "y" ? -1 : 1, m == "z" ? -1 : 1); }

private:
    const Expr* use(const QString& k) { used_.insert(k); return raw(k); }
    double number(const Expr& e, const QString& k) { const Value v = eval(e, sc_, anchor_); if (v.t != Value::Num) throw Error(e.loc, k + (v.t == Value::Str ? ": \"" + v.s + "\" is not a number or a known name" : QString(" must be a single number"))); return v.n[0]; }
    Vec3 vector(const Expr& e, const QString& k) { const Value v = eval(e, sc_, anchor_); if (v.t != Value::Vec || v.n.size() != 3) throw Error(e.loc, k + " must be three numbers: (x, y, z)"); return {v.n[0], v.n[1], v.n[2]}; }
    QString text(const Expr& e, const QString& k) { const Value v = eval(e, sc_, anchor_); if (v.t != Value::Str) throw Error(e.loc, k + " must be a name or text" + (e.op == Expr::Name ? " (\"" + e.name + "\" is a variable here: quote it to mean the word)" : QString())); return v.s; }
    const Stmt& s_; const Scope& sc_; AnchorFn anchor_;
    QSet<QString> used_; int usedArgs_ = 0;
};

// ---------------- One run over a part ----------------

class Runner {
public:
    struct JointRec { QString name, type; Vec3 axis; Xf frame; int parent; Vec3 value, lo, hi; bool ball; };
    struct AnchorRec { Vec3 pos; int joint; };
    struct IkRec { QString tip, target; Vec3 targetPos; int chain; Loc loc; };

    Runner(const Program& p, const std::map<QString, AnchorRec>& known, const std::map<QString, Vec3>& pose, bool strict)
        : prog_(&p), known_(&known), pose_(&pose), strict_(strict) {}

    PartModel out;
    std::map<QString, AnchorRec> anchors;
    std::vector<JointRec> joints;
    std::vector<IkRec> iks;

    double coarse = 1;            // see Program::build
    void run(const QString& id) {
        const Program::Component& c = prog_->comps_.at(id);
        out.id = id;
        Scope scope; scope.up = c.scope;
        for (const auto& [k, v] : prog_->in_.set) overrides_[k] = v;
        params(c.body, scope, nullptr, nullptr, {});
        for (const auto& [k, v] : prog_->in_.set) if (!scope.vars.count(k)) throw Error("part " + id + " has no param \"" + k + "\"");
        for (const Stmt& s : c.body.kids) if (s.name == "density" || s.name == "facet")
            (s.name == "density" ? out.density : out.facet) = Args(s, scope, [](const QString&, const Loc& l) -> Vec3 { throw Error(l, "this can't use anchors"); }).value(0, "a number");
        if (prog_->in_.facet >= 0) out.facet = prog_->in_.facet;
        if (out.facet < 0 || out.facet > 1) throw Error(c.body.loc, "facet must be between 0 and 1");
        if (prog_->in_.density > 0) out.density = prog_->in_.density;
        if (out.density < 0.05 || out.density > 20) throw Error(c.body.loc, "density must be between 0.05 and 20");
        Ctx x; x.scope = &scope; x.top = x.meta = true;
        block(c.body.kids, x);
        out.budget = int(std::lround(out.budget * out.density));   // the part's own figure is for density 1
        if (prog_->in_.budget >= 0) out.budget = prog_->in_.budget;
        if (prog_->in_.solid >= 0) out.solid = prog_->in_.solid;
        for (const JointRec& j : joints) out.joints.push_back({j.name, j.type, j.value, j.lo, j.hi});
        for (const auto& [n, a] : anchors) out.anchors[n] = a.pos;
    }

private:
    struct Solid { FieldP f; };
    struct Ctx {
        Xf xf;                    // here to part
        Scope* scope = nullptr;
        QString prefix;           // instance names, "left."
        Solid* solid = nullptr;   // inside a body: what shapes are added to
        Body* body = nullptr;
        Xf toBody;                // part to body
        int joint = -1, vis = 0, depth = 0;
        bool top = false;         // directly in the part
        bool meta = false;        // in the part, or a component it uses directly: name, category, spec... count
        // What the caller of this component wrote in { }, for `children`, and where it was written
        const Stmt* given = nullptr; Scope* givenScope = nullptr; const Ctx* givenCtx = nullptr;
        std::vector<Section>* keys = nullptr; Xf toKeys;          // inside sweep { }
        std::vector<OutlinePoint>* points = nullptr;              // inside extrude { } or revolve { }
    };

    AnchorFn anchorFn(const Ctx& x) {
        const Xf inv = x.xf.inverse();
        const QString prefix = x.prefix;
        return [this, inv, prefix](const QString& n, const Loc& l) {
            const auto it = lookup(prefix, n);
            if (it == known_->end()) { if (strict_) throw Error(l, "no anchor \"" + n + "\""); return standIn(prefix + n); }
            return inv.map(it->second.pos);
        };
    }
    // For an anchor that hasn't been placed yet: a different point for each name, so that a shape drawn between two of them
    // isn't refused as having no length before their real positions are known
    static Vec3 standIn(const QString& n) {
        unsigned h = 2166136261u;
        for (const QChar c : n) h = (h ^ c.unicode()) * 16777619u;
        return {0.1 + (h & 1023) * 1e-3, 0.1 + (h >> 10 & 1023) * 1e-3, 0.1 + (h >> 20 & 1023) * 1e-3};
    }
    std::map<QString, AnchorRec>::const_iterator lookup(QString prefix, const QString& n) const {
        for (;;) {   // this instance's own names first, then outward
            const auto it = known_->find(prefix + n);
            if (it != known_->end() || prefix.isEmpty()) return it;
            prefix.chop(1);
            prefix = prefix.left(prefix.lastIndexOf('.') + 1);
        }
    }

    // `param name=default ...` at the top of a component; the caller's values replace the defaults
    void params(const Stmt& comp, Scope& sc, const Stmt* call, Args* callArgs, const AnchorFn& anchor) {
        for (const Stmt& s : comp.kids) {
            if (s.name != "param") continue;
            if (!s.args.empty() || s.block) throw Error(s.loc, "write params as name=default");
            for (const auto& [k, e] : s.attrs) {
                if (QStringList{"at", "rot", "dir", "scale", "mirror", "as", "visible"}.contains(k)) throw Error(e.loc, "\"" + k + "\" is reserved");
                Value v = eval(e, sc, anchor ? anchor : [](const QString& n, const Loc& l) -> Vec3 { throw Error(l, "@" + n + " can't be used here"); });
                if (call && callArgs->has(k)) { v = callArgs->any(*callArgs->raw(k)); callArgs->allow(k); }
                else if (!call && overrides_.count(k)) v = Value(overrides_[k]);
                sc.vars[k] = v;
            }
        }
    }

    void block(const std::vector<Stmt>& v, const Ctx& x) {
        Ctx c = x;
        if (c.depth > 60) throw Error(v.empty() ? Loc{} : v[0].loc, "components are nested too deeply (does one use itself?)");
        ++c.depth;
        for (const Stmt& s : v) statement(s, c);
    }

    void statement(const Stmt& s, Ctx& x) {
        Args a(s, *x.scope, anchorFn(x));
        const QString& n = s.name;
        if (n == "param") return;   // read already
        if (n == "let") {
            if (!s.args.empty() || s.block) throw Error(s.loc, "write let as name=value");
            for (const auto& [k, e] : s.attrs) x.scope->vars[k] = a.any(e);
            return;
        }
        if (n == "if") {
            const double v = a.value(0, "a condition");
            a.done(true);
            if (v != 0) scoped(s, x);
            return;
        }
        if (n == "repeat") {
            const int k = int(std::lround(a.value(0, "a count")));
            const QString var = a.raw("as") ? a.str("as", "i") : "i";
            a.done(true);
            if (k > 1000) throw Error(s.loc, "repeat is limited to 1000");
            for (int i = 0; i < k; ++i) { Scope sc; sc.up = x.scope; sc.vars[var] = Value(double(i)); Ctx c = x; c.scope = &sc; block(s.kids, c); }
            return;
        }
        if (n == "group") { Ctx c = x; c.xf = x.xf * a.place(); c.top = c.meta = false; visible(a, c); a.done(true); scoped(s, c); return; }
        if (n == "mirror") {   // the children twice: as they are, and mirrored
            const QString ax = a.word(0, "an axis: x, y or z");
            if (!QStringList{"x", "y", "z"}.contains(ax)) throw Error(s.loc, "mirror needs x, y or z");
            a.done(true);
            Ctx c = x; c.top = c.meta = false;
            scoped(s, c);
            c.xf = x.xf * Args::flip(ax); c.prefix = x.prefix + "mirror.";
            scoped(s, c);
            return;
        }
        if (n == "children") {
            a.done(false);
            childrenUsed_ = true;
            if (!x.given) return;
            // The caller's names, at this place in the component
            Scope sc; sc.up = x.givenScope;
            Ctx c = x; c.scope = &sc; c.prefix = x.givenCtx->prefix; c.given = x.givenCtx->given; c.givenScope = x.givenCtx->givenScope; c.givenCtx = x.givenCtx->givenCtx;
            block(x.given->kids, c);
            childrenUsed_ = true;
            return;
        }
        if (n == "joint") return joint(s, a, x);
        if (n == "anchor") {
            const QString id = x.prefix + a.word(0, "a name");
            const Vec3 p = a.vec("at", {});
            a.done(false);
            if (anchors.count(id)) throw Error(s.loc, "anchor \"" + id + "\" is defined twice");
            anchors[id] = {x.xf.map(p), x.joint};
            return;
        }
        if (n == "use") return use(s, a, x);
        if (x.keys) {
            if (n != "key") throw Error(s.loc, "\"" + n + "\" can't be used in a sweep (key, group, joint, use, repeat, if, let)");
            Section k;
            k.at = x.toKeys.map(x.xf.map(a.vec("at", {})));
            const std::vector<double> z = a.list("size");
            if (z.empty() || z.size() > 3) throw Error(s.loc, "key needs size=r, (side, front) or (side, front, back)");
            for (double v : z) if (v <= 0) throw Error(s.loc, "size= must be more than 0");
            k.side = z[0]; k.front = z.size() > 1 ? z[1] : z[0]; k.back = z.size() > 2 ? z[2] : k.front;
            k.power = std::clamp(a.num("power", sweepPower_), 1.2, 20.0);
            k.corner = a.has("corner") ? a.least0("corner", 0) : sweepCorner_;
            k.twist = a.num("twist", 0);
            a.done(false);
            if (sweepCorner_ < 0 && k.corner >= 0) throw Error(s.loc, "set corner= on the sweep itself for rectangular sections");
            x.keys->push_back(k);
            return;
        }
        if (x.points) {
            if (n != "point") throw Error(s.loc, "\"" + n + "\" can't be used in an outline (point, use, repeat, if, let)");
            OutlinePoint p; p.p.x = a.value(0, "two values"); p.p.y = a.value(1, "two values"); p.r = a.least0("round", 0);
            a.done(false);
            x.points->push_back(p);
            return;
        }
        if (x.solid) return solidStatement(s, a, x);
        if (n == "body") return bodyStatement(s, a, x);
        if (n == "turn" || n == "loft" || n == "block") return skinStatement(s, a, x);
        if (n == "screen") {
            Screen q;
            q.frame = x.xf * a.place(); q.vis = x.vis;
            const double d = a.value(0, "a display number");
            if (d < 0 || d > 15 || d != std::floor(d)) throw Error(s.loc, "displays are numbered 0 to 15");
            q.material = "Display" + QString::number(int(d));
            const std::vector<double> z = a.list("size");
            if (z.size() != 2 || z[0] <= 0 || z[1] <= 0) throw Error(s.loc, "screen needs size=(width, height)");
            q.w = z[0]; q.h = z[1];
            q.corner = std::min(a.least0("corner", 0), 0.49 * std::min(q.w, q.h));
            q.curve = a.num("curve", 0);
            if (q.curve != 0 && std::fabs(q.curve) < q.w) throw Error(s.loc, "curve= is a radius, at least the screen's width");
            a.done(false);
            out.screens.push_back(q);
            return;
        }
        if (n == "socket") {
            Socket k;
            k.id = (x.prefix + a.word(0, "a name")).replace('.', '_'); k.type = a.str("type", "");
            const Xf f = x.xf * a.place();
            a.done(false);
            k.pos = f.t;
            const double z = f.scale();
            if (f.det() < 0) out.warnings.push_back("socket " + k.id + " is in a mirrored group: only its position is mirrored");
            else {
                k.rot.y = std::asin(std::clamp(-f.m[2][0] / z, -1.0, 1.0)) / sj::kDeg;   // R = Rz Ry Rx
                k.rot.x = std::atan2(f.m[2][1], f.m[2][2]) / sj::kDeg;
                k.rot.z = std::atan2(f.m[1][0], f.m[0][0]) / sj::kDeg;
            }
            out.sockets.push_back(k);
            return;
        }
        if (n == "ik") {
            IkRec k; k.loc = s.loc;
            const Expr* tip = a.raw("tip"); const Expr* target = a.raw("target");
            if (!tip || tip->op != Expr::Anchor || !target) throw Error(s.loc, "ik needs tip=@anchor and target=@anchor or a position");
            a.allow("tip");
            k.tip = tip->name; k.targetPos = x.xf.map(a.vec("target", {}));
            const auto it = lookup(x.prefix, k.tip);
            if (it != known_->end()) k.tip = it->first;
            k.chain = int(a.num("joints", 2));
            a.done(false);
            iks.push_back(k);
            return;
        }
        if (QStringList{"name", "category", "attach", "description", "spec", "triangles", "density", "facet", "slider", "solid"}.contains(n)) {
            if (n == "density" || n == "facet") { a.value(0, "a number"); a.done(false); return; }   // read before anything else, in run()
            if (n == "slider") {
                PartModel::Slider q;
                q.param = a.word(0, "a param's name");
                q.min = a.need("min"); q.max = a.need("max"); q.step = a.least0("step", 0);
                a.done(false);
                if (!x.top) return;
                const Value* v = x.scope->find(q.param);
                if (!v || v->t != Value::Num) throw Error(s.loc, "slider needs the name of a numeric param, in quotes");
                if (q.min >= q.max) throw Error(s.loc, "min= must be less than max=");
                q.value = v->n[0];
                out.sliders.push_back(q);
                return;
            }
            if (n == "triangles") { const int v = int(a.value(0, "a number")); a.done(false); if (x.meta) out.budget = v; return; }
            if (n == "solid") { const bool v = a.value(0, "0 or 1") != 0; a.done(false); if (x.meta) out.solid = v; return; }
            if (n == "spec") {
                for (const auto& [k, e] : s.attrs) { const Value v = a.figure(k, e); if (x.meta) spec(k, v); }
                a.done(false);
                return;
            }
            const QString v = a.word(0, "text");
            a.done(false);
            if (!x.meta) return;   // a part used inside another: only its shape counts
            (n == "name" ? out.name : n == "category" ? out.category : n == "attach" ? out.attach : out.description) = v;
            return;
        }
        if (kShapes.contains(n) || kOps.contains(n)) throw Error(s.loc, "\"" + n + "\" must be inside a body { }");
        throw Error(s.loc, "unknown statement \"" + n + "\"");
    }

    void spec(const QString& k, const Value& v) {   // a later figure replaces an earlier one, so a part can override a component's
        for (auto& [name, old] : out.specs) if (name == k) { old = v; return; }
        out.specs.push_back({k, v});
    }
    void scoped(const Stmt& s, const Ctx& x) { Scope sc; sc.up = x.scope; Ctx c = x; c.scope = &sc; block(s.kids, c); }
    void visible(Args& a, Ctx& c) { if (a.has("visible")) { const QStringList v{"always", "exterior", "interior"}; c.vis = int(v.indexOf(a.option("visible", "always", v))); } }

    void joint(const Stmt& s, Args& a, Ctx& x) {
        JointRec j;
        j.name = x.prefix + a.word(0, "a name");
        j.type = a.option("type", "hinge", {"hinge", "slide", "ball"});
        j.ball = j.type == "ball";
        j.axis = normalized(a.vec("axis", {1, 0, 0}));
        const Xf base = a.place();
        const double inf = 1e30;
        const double lo = a.num("min", j.ball ? 0 : -inf), hi = a.num("max", inf);   // ball: max is the cone's half angle
        if (lo > hi) throw Error(s.loc, "min= is more than max=");
        j.lo = {lo, 0, 0}; j.hi = {hi, 0, 0};
        Vec3 v = j.ball ? a.vec("rest", {}) : Vec3{a.num("rest", 0), 0, 0};
        a.done(true);
        for (const JointRec& o : joints) if (o.name == j.name) throw Error(s.loc, "joint \"" + j.name + "\" is defined twice");
        if (const auto it = pose_->find(j.name); it != pose_->end()) v = it->second;
        if (j.ball) { const double l = norm(v); if (l > hi) v = v * (hi / l); }
        else v.x = std::clamp(v.x, lo, hi);
        j.value = v; j.parent = x.joint; j.frame = x.xf * base;
        const Xf move = j.type == "slide" ? Xf::move(j.axis * v.x)
                      : j.ball ? Xf::turn(sj::Quat::fromRotationVector(v * sj::kDeg)) : Xf::turn(axisTurn(j.axis, v.x));
        joints.push_back(j);
        Ctx c = x; c.joint = int(joints.size()) - 1; c.xf = j.frame * move; c.top = c.meta = false;
        scoped(s, c);
    }

    void use(const Stmt& s, Args& a, Ctx& x) {
        const QString id = a.word(0, "a component's name");
        const auto it = prog_->comps_.find(id);
        if (it == prog_->comps_.end()) throw Error(s.loc, "no component \"" + id + "\" (is its file imported?)");
        Scope sc; sc.up = it->second.scope;
        params(it->second.body, sc, &s, &a, anchorFn(x));
        Ctx c = x; c.scope = &sc; c.top = false; c.meta = x.meta && it->second.body.name == "component";
        c.xf = x.xf * a.place();
        if (a.has("as")) c.prefix = x.prefix + a.str("as", "") + ".";
        visible(a, c);
        a.done(s.block);
        c.given = s.block ? &s : nullptr; c.givenScope = x.scope; c.givenCtx = &x;
        childrenUsed_ = false;
        block(it->second.body.kids, c);
        if (s.block && !childrenUsed_) throw Error(s.loc, id + " takes no { } (it has no `children`)");
        childrenUsed_ = true;
    }

    void bodyStatement(const Stmt& s, Args& a, Ctx& x) {
        Body b;
        b.loc = s.loc;
        b.materials.push_back(a.word(0, "a material"));
        b.name = a.str("name", b.materials[0]);
        b.frame = x.xf * a.place();
        const double k = b.frame.scale();
        b.mesh.detail = a.least0("detail", 0) / k; b.mesh.tolerance = a.least0("tolerance", 0) / k; b.mesh.density = a.num("fixed", 0) != 0 ? 1 : out.density;   // given in metres of the finished part
        facet_ = std::clamp(a.num("facet", out.facet), 0.0, 1.0);   // a body may keep its own
        b.mesh.crease = creaseOf(a.num("crease", 40), facet_); b.mesh.maxTriangles = int(a.num("triangles", 0));
        Ctx c = x; c.top = c.meta = false;
        visible(a, c);
        b.vis = c.vis;
        a.done(true);
        Solid sol; c.solid = &sol; c.body = &b; c.xf = b.frame; c.toBody = b.frame.inverse();
        scoped(s, c);
        if (!sol.f) throw Error(s.loc, "this body is empty");
        b.field = sol.f;
        out.bodies.push_back(std::move(b));
    }

    void skinStatement(const Stmt& s, Args& a, Ctx& x) {
        Skin k;
        k.material = a.word(0, "a material");
        k.name = a.str("name", k.material);
        k.frame = x.xf * a.place();
        Ctx c = x; c.top = c.meta = false;
        visible(a, c);
        k.vis = c.vis;
        if (s.name == "block") {
            const Vec3 z = a.needVec("size");
            const bool plain = out.density * coarse <= 0.5 && a.num("fixed", 0) == 0;   // the chamfers are most of a block's triangles: 44 against 12
            const double given = a.least0("chamfer", 0), ch = plain ? 0 : given;
            a.done(false);
            if (std::min({z.x, z.y, z.z}) <= 0) throw Error(s.loc, "size= must be more than 0");
            const MeshData m = gen::chamferBox(float(z.x), float(z.y), float(z.z), float(ch));
            for (size_t i = 0; i + 23 < m.data.size(); i += 24) {
                Mesh::Tri t;
                for (size_t j = 0; j < 3; ++j) { const float* d = &m.data[i + 8 * j]; t.c[j] = {{d[0], d[1], d[2]}, {d[3], d[4], d[5]}}; }
                if (dot(cross(t.c[1].p - t.c[0].p, t.c[2].p - t.c[0].p), t.c[0].n) < 0) std::swap(t.c[1], t.c[2]);
                k.tris.push_back(t);
            }
            out.skins.push_back(std::move(k));
            return;
        }
        // As drawn at density 1. A corner-section's sides stay a multiple of four. So do the sides of anything round that has a
        // multiple of four (or of two): otherwise two halves, one the other's mirror image, no longer meet corner to corner
        int sides = std::clamp(int(a.num("sides", 12)), 3, 96);
        if (const double dense = out.density * coarse; a.num("fixed", 0) == 0 && dense != 1) {
            const int unit = a.has("corner") || sides % 4 == 0 ? 4 : sides % 2 == 0 ? 2 : 1, least = std::min(sides, unit == 4 ? 8 : unit == 2 ? 6 : 5);
            sides = std::clamp(int(std::lround(sides * dense / unit)) * unit, least, 192);
        }
        const bool inside = a.num("inside", 0) != 0;   // seen from within: a well, a duct, a nozzle's bore
        if (s.name == "turn") {
            const bool smooth = a.num("smooth", 0) != 0, open = a.num("open", 0) != 0, flat = a.num("flat", 0) != 0;
            const double arc = std::clamp(a.num("arc", 45), 5.0, 90.0), crease = creaseOf(a.num("crease", 50), a.num("facet", out.facet));
            const int steps = std::clamp(int(a.num("steps", 3)), 1, 32);
            if (a.num("half", 0) != 0) k.frame = k.frame * Xf::turn(axisTurn({0, 0, 1}, 180.0 / sides));   // a flat faces +X and +Y, however many sides it ends up with
            a.done(true);
            std::vector<OutlinePoint> pts;
            c.points = &pts;
            scoped(s, c);
            if (pts.size() < (open ? 2u : 3u)) throw Error(s.loc, open ? "turn needs at least two points" : "turn needs at least three points (or open=1)");
            for (const auto& p : pts) if (p.p.x < 0) throw Error(s.loc, "turn points are (radius, z): the radius can't be negative");
            k.tris = turnSurface(outline(pts, smooth, !open, arc, steps), !open, sides, flat, crease);
        } else {
            const double cap = a.least0("cap", 0), c0 = a.least0("cap0", cap), c1 = a.least0("cap1", cap);
            const QString open = a.option("open", "none", {"none", "start", "end", "both"});
            const Vec3 up = a.vec("up", {0, 0, 1});
            const int steps = std::clamp(int(a.num("steps", 2)), 1, 32);
            const double crease = creaseOf(a.num("crease", 70), a.num("facet", out.facet));
            const bool flat = a.num("flat", 0) != 0;
            const std::vector<Section> keys = sweepKeys(s, a, c, k.frame);
            a.done(true);
            if (keys[0].corner >= 0 && (sides % 4 || sides < 8)) throw Error(s.loc, "with corner=, sides= must be 8, 12, 16...");
            k.tris = loftSurface(keys, steadyUp(keys, up, s.loc), sides, steps, c0, c1, open == "start" || open == "both", open == "end" || open == "both", crease, flat);
        }
        if (inside) for (Mesh::Tri& t : k.tris) { std::swap(t.c[1], t.c[2]); for (auto& q : t.c) q.n = -q.n; }
        out.skins.push_back(std::move(k));
    }

    // The key { } children of a sweep or loft, in the frame `f` (part)
    std::vector<Section> sweepKeys(const Stmt& s, Args& a, const Ctx& x, const Xf& f) {
        const double p0 = sweepPower_, k0 = sweepCorner_;
        sweepPower_ = a.num("power", 2); sweepCorner_ = a.has("corner") ? a.least0("corner", 0) : -1;
        std::vector<Section> keys;
        Ctx c = x; c.xf = f; c.toKeys = f.inverse(); c.keys = &keys;
        scoped(s, c);
        sweepPower_ = p0; sweepCorner_ = k0;
        if (keys.size() < 2) throw Error(s.loc, s.name + " needs at least two keys");
        for (size_t i = 1; i < keys.size(); ++i) if (norm(keys[i].at - keys[i - 1].at) < 1e-7) throw Error(s.loc, "two keys in a row are at the same place");
        return keys;
    }

    // `up` must stand clear of the path, or the section's direction is anyone's guess and flips between keys. Round sections
    // look the same either way, so they get another; for the rest it is the author's to say
    static Vec3 steadyUp(const std::vector<Section>& keys, const Vec3& up, const Loc& l) {
        const Vec3 u = normalized(up, {0, 0, 1});
        auto worst = [&](const Vec3& v) { double w = 0; for (size_t i = 0; i < keys.size(); ++i) w = std::max(w, std::fabs(dot(v, spineAt(keys, v, double(i)).T))); return w; };
        if (worst(u) < 0.985) return u;
        double least = 1;
        for (size_t i = 0; i < keys.size(); ++i) least = std::min(least, std::fabs(dot(u, spineAt(keys, u, double(i)).T)));
        if (least > 1 - 1e-9) return u;      // dead straight along `up`: always the same way round
        for (const Section& k : keys) if (k.corner >= 0 || std::fabs(k.side - k.front) > 1e-9 || std::fabs(k.side - k.back) > 1e-9)
            throw Error(l, "up= points along the path here, so the section could turn any way: give an up= that stands clear of it");
        Vec3 best = u;
        for (const Vec3& v : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) if (worst(v) < worst(best)) best = v;
        return best;
    }
    static double creaseOf(double drawn, double facet) { return drawn + (std::min(drawn, 14.0) - drawn) * facet; }   // facets shade flat
    Blend blendOf(Args& a) const {
        if (a.has("blend") && a.has("bevel")) { throw Error("use either blend= or bevel=, not both"); }
        if (a.has("bevel")) return {a.least0("bevel", 0), true};
        return {a.least0("blend", 0), false, facet_};
    }
    static void apply(Solid& s, FieldP f, Op op, Blend b, const Loc& l) {
        if (!s.f) { if (op != Op::Add) throw Error(l, "there is nothing here yet to cut"); s.f = std::move(f); return; }
        s.f = combined(s.f, std::move(f), op, b);
    }
    FieldP gather(const Stmt& s, const Ctx& x) {   // the children as a solid of their own
        Solid sub; Ctx c = x; c.solid = &sub;
        scoped(s, c);
        if (!sub.f) throw Error(s.loc, s.name + " { } is empty");
        return sub.f;
    }

    inline static const QStringList kShapes{"box", "sphere", "ellipsoid", "cylinder", "capsule", "torus", "plane", "extrude", "revolve", "sweep"};
    inline static const QStringList kOps{"add", "cut", "common", "groove", "paint", "offset", "shell"};

    void solidStatement(const Stmt& s, Args& a, Ctx& x) {
        const QString& n = s.name;
        if (n == "add" || n == "cut" || n == "common") {
            const Blend b = blendOf(a);
            a.done(true);
            apply(*x.solid, gather(s, x), n == "add" ? Op::Add : n == "cut" ? Op::Cut : Op::Common, b, s.loc);
            return;
        }
        if (n == "groove" || n == "paint" || n == "offset" || n == "shell") {
            if (!x.solid->f) throw Error(s.loc, n + " needs shapes before it");
            FieldP& f = x.solid->f;
            if (n == "offset") { f = offset(f, a.value(0, "a distance")); a.done(false); return; }
            if (n == "shell") { const double t = a.value(0, "a thickness"); a.done(false); if (t <= 0) throw Error(s.loc, "the thickness must be more than 0"); f = shell(f, t); return; }
            if (n == "groove") {
                const double w = a.positive("width"), d = a.num("depth", w);
                if (d <= 0) throw Error(s.loc, "depth= must be more than 0");
                a.done(true);
                f = groove(f, gather(s, x), w, d);
                return;
            }
            const QString mat = a.word(0, "a material");
            const double raise = a.num("raise", 0), soft = a.least0("soft", 2 * std::fabs(raise));
            a.done(true);
            const FieldP region = gather(s, x);
            if (raise != 0) f = raised(f, region, raise, soft);
            x.body->paints.push_back({region, int(x.body->materials.size())});
            x.body->materials.push_back(mat);
            return;
        }
        if (n == "body") throw Error(s.loc, "a body can't be inside another body (use a component made only of shapes)");
        if (!kShapes.contains(n)) throw Error(s.loc, "\"" + n + "\" can't be used inside a body");

        const Blend b = blendOf(a);
        Xf place = a.place();
        auto span = [&](double& length) {   // from=, to= instead of at=, dir=, length=
            if (!a.has("from") && !a.has("to")) { length = a.positive("length"); return; }
            if (a.has("at") || a.has("rot") || a.has("dir") || a.has("length")) throw Error(s.loc, "from= and to= replace at=, rot=, dir= and length=");
            const Vec3 p = a.needVec("from"), q = a.needVec("to");
            length = norm(q - p);
            if (length < 1e-9) throw Error(s.loc, "from= and to= are the same point");
            place = Xf::move((p + q) * 0.5) * Xf::turn(aimZ(q - p)) * place;
        };
        FieldP f; bool kids = false;
        if (n == "box") { const Vec3 z = a.needVec("size"); if (std::min({z.x, z.y, z.z}) <= 0) throw Error(s.loc, "size= must be more than 0"); const double r = a.least0("round", 0); const double ch = a.least0("chamfer", 0); f = makeBox(z, r, ch); if (r > 0 && ch <= 0) f = mixed(f, makeBox(z, 0, r * kFlat), facet_); }
        else if (n == "sphere") { const double r = a.positive("r"); f = mixed(makeEllipsoid({r, r, r}), makeFacetedEllipsoid({r, r, r}), facet_); }
        else if (n == "ellipsoid") { const Vec3 r = a.needVec("r"); if (std::min({r.x, r.y, r.z}) <= 0) throw Error(s.loc, "r= must be more than 0"); f = mixed(makeEllipsoid(r), makeFacetedEllipsoid(r), facet_); }
        else if (n == "cylinder") { double L = 0; span(L); const double r = a.positive("r"), r2 = a.least0("r2", r), rd = a.least0("round", 0); const double ch = a.least0("chamfer", 0); f = makeCylinder(r, r2, L, rd, ch); if (rd > 0 && ch <= 0) f = mixed(f, makeCylinder(r, r2, L, 0, rd * kFlat), facet_); }
        else if (n == "capsule") { double L = 0; span(L); const double r = a.positive("r"); const double r2 = a.least0("r2", r); f = mixed(makeCapsule(r, r2, L), makeFacetedCapsule(r, r2, L), facet_); }
        else if (n == "torus") { const double R = a.positive("R"); f = makeTorus(R, a.positive("r")); }
        else if (n == "plane") f = makeHalfspace();   // solid behind the plane: dir= points out of the solid
        else if (n == "sweep") {
            kids = true;
            const double cap = a.least0("cap", 0), c0 = a.least0("cap0", cap), c1 = a.least0("cap1", cap);
            const std::vector<Section> keys = sweepKeys(s, a, x, x.xf * place);
            const Vec3 up = steadyUp(keys, a.vec("up", {0, 0, 1}), s.loc);
            f = mixed(makeSweep(keys, up, c0, c1), makeFacetedSweep(keys, up, c0, c1), facet_);
        } else {
            kids = true;
            const bool rev = n == "revolve", smooth = a.num("smooth", 0) != 0;
            const double depth = rev ? 0 : a.positive("depth"), rd = rev ? 0 : a.least0("round", 0), ch = rev ? 0 : a.least0("chamfer", 0), taper = rev ? 1 : a.num("taper", 1);
            std::vector<OutlinePoint> pts;
            Ctx c = x; c.points = &pts;
            scoped(s, c);
            if (pts.size() < 3) throw Error(s.loc, n + " needs at least three points");
            if (taper <= 0) throw Error(s.loc, "taper= must be more than 0");
            if (rev) for (const auto& p : pts) if (p.p.x < 0) throw Error(s.loc, "revolve points are (radius, z): the radius can't be negative");
            const std::vector<P2> o = outline(pts, smooth);
            f = rev ? makeRevolve(o) : makeExtrude(o, depth, rd, ch, taper);
            if (facet_ > 0 && !rev) f = mixed(f, makeExtrude(outline(pts, false, true, 90), depth, 0, ch > 0 ? ch : rd * kFlat, taper), facet_);   // corners cut across, straight between points
        }
        a.done(kids);
        apply(*x.solid, transformed(f, x.toBody * x.xf * place), Op::Add, b, s.loc);
    }

    const Program* prog_;
    const std::map<QString, AnchorRec>* known_;
    const std::map<QString, Vec3>* pose_;
    std::map<QString, double> overrides_;
    double sweepPower_ = 2, sweepCorner_ = -1;
    double facet_ = 0;                            // of the body being read
    static constexpr double kFlat = 0.6;          // a chamfer that takes off about what a rounding of 1 does
    bool strict_;
    bool childrenUsed_ = false;
};

// ---------------- Files ----------------

void Program::load(const QString& file) { read(QFileInfo(file).absoluteFilePath(), true, {file, 0}); }

void Program::read(const QString& file, bool top, const Loc& from) {
    if (files_.contains(file)) return;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) throw Error(from, "cannot read " + file);
    files_.push_back(file);
    asts_.push_back(std::make_unique<std::vector<Stmt>>(parse(QString::fromUtf8(f.readAll()), QFileInfo(file).fileName())));
    const std::vector<Stmt>& ast = *asts_.back();
    scopes_.push_back(std::make_unique<Scope>());
    Scope* scope = scopes_.back().get();
    const AnchorFn none = [](const QString& n, const Loc& l) -> Vec3 { throw Error(l, "@" + n + " can't be used here"); };
    for (const Stmt& s : ast) {
        Args a(s, *scope, none);
        if (s.name == "import") {
            const QString rel = a.word(0, "a file");
            a.done(false);
            QStringList dirs{QFileInfo(file).path()};
            dirs += in_.libs;
            QString found;
            for (const QString& d : dirs) if (QFileInfo::exists(d + "/" + rel)) { found = QFileInfo(d + "/" + rel).canonicalFilePath(); break; }
            if (found.isEmpty()) throw Error(s.loc, "cannot find \"" + rel + "\" in: " + dirs.join(", "));
            read(found, false, s.loc);
        } else if (s.name == "let") {
            for (const auto& [k, e] : s.attrs) scope->vars[k] = a.any(e);
        } else if (s.name == "material") {
            Material m;
            m.name = a.word(0, "a name");
            m.color = linear(a.str("color", "#808080"));
            m.metal = float(a.num("metal", 0.2)); m.rough = float(a.num("rough", 0.6));
            if (a.has("emissive")) { const float k = float(a.num("glow", 1)); m.emissive = linear(a.str("emissive", "#000000"), k); }
            a.done(false);
            if (materials_.count(m.name)) throw Error(s.loc, "material \"" + m.name + "\" is defined twice");
            materials_[m.name] = m;
        } else if (s.name == "component" || s.name == "part") {
            const QString id = a.word(0, "a name");
            a.done(true);
            if (comps_.count(id)) throw Error(s.loc, "\"" + id + "\" is defined twice");
            comps_[id] = {s, scope, s.name == "part"};
            if (top && s.name == "part") parts_.push_back(id);
        } else {
            throw Error(s.loc, "\"" + s.name + "\" can't be used here (import, let, material, component, part)");
        }
    }
}

PartModel Program::build(const QString& id, double coarse) const {
    if (!comps_.count(id)) throw Error("no part \"" + id + "\"");
    std::map<QString, Runner::AnchorRec> known;
    std::map<QString, Vec3> pose = in_.pose;
    // Anchors can be used before (or in) the thing that places them, so run until their positions settle
    auto settle = [&] {
        for (int i = 0;; ++i) {
            Runner r(*this, known, pose, i >= 6);
            r.coarse = coarse;
            r.run(id);
            bool same = r.anchors.size() == known.size();
            for (const auto& [n, a] : r.anchors) { const auto it = known.find(n); same = same && it != known.end() && norm(it->second.pos - a.pos) < 1e-9; }
            known = r.anchors;
            if (same || i >= 6) return r;
        }
    };
    Runner r = settle();
    // Inverse kinematics by cyclic coordinate descent: each joint of the chain in turn swings the tip toward the target
    double miss = 0;
    for (int it = 0; it < 60 && !r.iks.empty(); ++it) {
        miss = 0;
        for (size_t q = 0; q < r.iks.size(); ++q) {
            const auto tip = r.anchors.find(r.iks[q].tip);
            if (tip == r.anchors.end()) throw Error(r.iks[q].loc, "no anchor \"" + r.iks[q].tip + "\"");
            int j = tip->second.joint;
            for (int k = 0; k < r.iks[q].chain && j >= 0; ++k) {
                const Runner::JointRec rec = r.joints[size_t(j)];
                const Xf inv = rec.frame.inverse();   // work in the joint's own frame, before its motion
                const Vec3 t = inv.map(r.anchors.at(r.iks[q].tip).pos), g = inv.map(r.iks[q].targetPos);
                Vec3 v = rec.value;
                if (rec.type == "slide") v.x += dot(g - t, rec.axis);
                else if (rec.ball) {
                    const Vec3 a = normalized(t), b = normalized(g), ax = cross(a, b);
                    if (norm(ax) > 1e-9) {
                        const sj::Quat d = sj::Quat::fromAxisAngle(ax, std::acos(std::clamp(dot(a, b), -1.0, 1.0))) * sj::Quat::fromRotationVector(v * sj::kDeg);
                        const double w = std::clamp(std::fabs(d.w), 0.0, 1.0), sgn = d.w < 0 ? -1 : 1;
                        v = normalized(Vec3{d.x, d.y, d.z} * sgn, {1, 0, 0}) * (2 * std::acos(w) / sj::kDeg);
                    }
                } else {
                    const Vec3 a = t - rec.axis * dot(t, rec.axis), b = g - rec.axis * dot(g, rec.axis);
                    if (norm(a) > 1e-9 && norm(b) > 1e-9) v.x += std::atan2(dot(cross(a, b), rec.axis), dot(a, b)) / sj::kDeg;
                }
                pose[rec.name] = v;
                j = rec.parent;
                r = settle();
            }
            miss = std::max(miss, norm(r.anchors.at(r.iks[q].tip).pos - r.iks[q].targetPos));
        }
        if (miss < 1e-5) break;
    }
    {   // the final run: any name that still isn't known is an error
        Runner f(*this, known, pose, true);
        f.coarse = coarse;
        f.run(id);
        if (miss > 1e-3) f.out.warnings.push_back(QString("ik: the tip stops %1 mm short of its target").arg(miss * 1000, 0, 'f', 1));
        for (const auto& [n, v] : in_.pose) if (std::none_of(f.joints.begin(), f.joints.end(), [&n = n](const auto& j) { return j.name == n; })) throw Error("no joint \"" + n + "\" to pose");
        return f.out;
    }
}

// ---------------- Meshing ----------------

static void addScreen(MeshData& m, const Screen& s) {
    // Columns across the glass; at the rounded corners each column is shorter. Image left is +X, as the pilot sees it.
    std::vector<double> xs;
    const double hw = s.w / 2, hh = s.h / 2, r = s.corner;
    const int arc = r > 0 ? 5 : 0, mid = s.curve != 0 ? 12 : 1;
    for (int i = 0; i < arc; ++i) xs.push_back(-hw + r * (1 - std::cos(i * 0.5 * sj::kPi / arc)));
    for (int i = 0; i <= mid; ++i) xs.push_back(-(hw - r) + 2 * (hw - r) * i / mid);
    for (int i = arc - 1; i >= 0; --i) xs.push_back(hw - r * (1 - std::cos(i * 0.5 * sj::kPi / arc)));
    auto half = [&](double x) { const double in = std::max(0.0, std::fabs(x) - (hw - r)); return hh - r + std::sqrt(std::max(0.0, r * r - in * in)); };
    const bool flip = s.frame.det() < 0;
    auto vert = [&](double x, double y) {
        Vec3 p{x, y, 0}, n{0, 0, -1};
        if (s.curve != 0) { const double R = s.curve, a = x / R; p = {R * std::sin(a), y, -R * (1 - std::cos(a))}; n = {-std::sin(a), 0, -std::cos(a)}; }   // R > 0: wraps round the viewer
        p = s.frame.map(p); n = normalized(s.frame.dir(n));
        m.vert({float(p.x), float(p.y), float(p.z)}, {float(n.x), float(n.y), float(n.z)}, float(flip ? 0.5 + x / s.w : 0.5 - x / s.w), float(0.5 - y / s.h));
    };
    for (size_t i = 0; i + 1 < xs.size(); ++i) {
        const double a = xs[i], b = xs[i + 1], ha = half(a), hb = half(b);
        const double tri[6][2] = {{a, -ha}, {b, hb}, {b, -hb}, {a, -ha}, {a, ha}, {b, hb}};   // seen from -Z, counter-clockwise
        for (int t = 0; t < 2; ++t) {
            const double* c[3] = {tri[t * 3], tri[t * 3 + 1], tri[t * 3 + 2]};
            if (ha < 1e-9 && t == 1) continue;
            if (hb < 1e-9 && t == 0) continue;
            if (flip) std::swap(c[1], c[2]);
            for (auto* q : c) vert(q[0], q[1]);
        }
    }
}

static void addTriangles(Built& b, const std::vector<Mesh::Tri>& tris, const Xf& frame, int vis, const std::vector<QString>& materials) {
    const bool flip = frame.det() < 0;
    for (const Mesh::Tri& t : tris) {
        MeshData& d = b.geo[vis][materials[size_t(t.material)]];
        Vec3 v[3], n[3];
        for (size_t i = 0; i < 3; ++i) { const Mesh::Corner& c = t.c[flip ? 2 - i : i]; v[i] = frame.map(c.p); n[i] = normalized(frame.dir(c.n)); }
        // Box-projected texture coordinates, 2 m to a tile, as the other parts (skins put wear on them)
        const Vec3 fn = cross(v[1] - v[0], v[2] - v[0]);
        const double ax = std::fabs(fn.x), ay = std::fabs(fn.y), az = std::fabs(fn.z);
        for (size_t i = 0; i < 3; ++i) {
            const double u = ax >= ay && ax >= az ? v[i].z : v[i].x, w = ax >= ay && ax >= az ? v[i].y : ay >= az ? v[i].z : v[i].y;
            d.vert({float(v[i].x), float(v[i].y), float(v[i].z)}, {float(n[i].x), float(n[i].y), float(n[i].z)}, float(u / 2), float(w / 2));
        }
    }
}

int PartModel::fixedTriangles() const {
    MeshData glass;
    for (const Screen& q : screens) addScreen(glass, q);
    int n = glass.count() / 3;
    for (const Skin& k : skins) n += int(k.tris.size());
    return n;
}

Built meshPart(const PartModel& p) {
    Built b;
    b.part = p;
    // Bodies are independent, so mesh several at once
    const size_t N = p.bodies.size();
    std::vector<std::unique_ptr<Mesher>> jobs(N);
    std::vector<std::string> why(N);
    auto each = [&](auto&& f) {
        std::atomic<size_t> next{0};
        std::vector<std::thread> workers;
        for (int t = std::clamp(int(std::thread::hardware_concurrency()) / 3, 1, 6); t > 0; --t)
            workers.emplace_back([&] { for (size_t i; (i = next++) < N;) try { f(i); } catch (const std::exception& e) { why[i] = e.what(); } });
        for (std::thread& t : workers) t.join();
    };
    each([&](size_t i) { jobs[i] = std::make_unique<Mesher>(*p.bodies[i].field, p.bodies[i].paints, p.bodies[i].mesh); });
    for (size_t i = 0; i < N; ++i) if (!why[i].empty()) throw Error(p.bodies[i].loc, QString("body %1: %2").arg(p.bodies[i].name, QString::fromStdString(why[i])));
    if (p.budget > 0) {   // over budget: every body gives up the same proportion of its accuracy, a step at a time,
                          // up to about six times its tolerance: beyond that shapes collapse, and the design should change instead
        const int fixed = p.fixedTriangles();
        int total = 0;
        for (int step = 0;; ++step) {
            total = fixed;
            for (const auto& j : jobs) total += j->triangles();
            if (total <= p.budget || step == 8) break;
            each([&](size_t i) { jobs[i]->loosen(1.25); });
        }
        if (total > p.budget) b.part.warnings.push_back(QString("over the triangle budget: %1, asked for %2. This is as coarse as it goes: to go lower, leave things out").arg(total).arg(p.budget));
    }
    std::vector<Mesh> meshes(N);
    each([&](size_t i) { meshes[i] = jobs[i]->finish(); });
    for (size_t i = 0; i < p.bodies.size(); ++i) {
        const Body& q = p.bodies[i];
        const Mesh& m = meshes[i];
        addTriangles(b, m.tris, q.frame, q.vis, q.materials);
        const double k = q.frame.scale();
        b.stats.push_back({q.name, int(m.tris.size()), m.denseTriangles, m.openEdges, m.deviation * k, m.tolerance * k, m.detail * k});
    }
    for (const Skin& s : p.skins) {
        addTriangles(b, s.tris, s.frame, s.vis, {s.material});
        b.stats.push_back({s.name, int(s.tris.size()), 0, 0, 0, 0, 0});
    }
    for (const Screen& s : p.screens) addScreen(b.geo[s.vis][s.material], s);
    bool first = true;
    for (const auto& g : b.geo) for (const auto& [n, m] : g) {
        b.triangles += m.count() / 3;
        for (size_t i = 0; i < m.data.size(); i += 8) {
            const QVector3D v(m.data[i], m.data[i + 1], m.data[i + 2]);
            if (first) { b.lo = b.hi = v; first = false; }
            for (int k = 0; k < 3; ++k) { b.lo[k] = std::min(b.lo[k], v[k]); b.hi[k] = std::max(b.hi[k], v[k]); }
        }
    }
    if (first) throw Error("part " + p.id + " has no geometry");
    return b;
}

Built buildPart(const Program& p, const QString& id) {
    // One try, with hidden triangles gone if the part asks for it
    const auto attempt = [](PartModel m, bool quick) {
        const int budget = m.budget;
        if (m.solid) m.budget = 0;   // bodies mustn't give up detail for triangles that are about to go
        Built b = meshPart(m);
        if (!m.solid) return b;
        const int before = b.triangles;
        b.hidden = dropHidden(b, quick);
        if (budget > 0 && b.triangles > budget && !m.bodies.empty()) {
            m.budget = int(double(budget) * before / std::max(1, b.triangles));
            b = meshPart(m);
            b.hidden = dropHidden(b, quick);
        }
        b.part.budget = budget;
        b.part.warnings = m.warnings;
        if (budget > 0 && b.triangles > budget) b.part.warnings.push_back(QString("over the triangle budget: %1, asked for %2. This is as coarse as it goes: to go lower, leave things out").arg(b.triangles).arg(budget));
        return b;
    };
    static constexpr double kCoarse[] = {0.85, 0.7, 0.6, 0.5, 0.42, 0.35, 0.28, 0.22, 0.16, 0.1};
    Built b = attempt(p.build(id), false);
    const int budget = b.part.budget;
    if (budget <= 0 || b.triangles <= budget) return b;
    // The bodies have given what they can: look for the finest skins that fit. Building the model again is quick. Meshing and
    // looking for hidden triangles take longer, so without them the count is worked out first
    const int fixed = b.part.fixedTriangles(), bodies = b.triangles - fixed;
    if (b.part.solid) {
        for (double coarse : kCoarse) {
            if (coarse != kCoarse[std::size(kCoarse) - 1] && attempt(p.build(id, coarse), true).triangles > budget) continue;   // a quick look first
            Built c = attempt(p.build(id, coarse), false);
            if (c.triangles < b.triangles) b = std::move(c);
            if (b.triangles <= budget) break;
        }
        return b;
    }
    PartModel best = b.part;
    int least = fixed;
    for (double coarse : kCoarse) {
        PartModel m = p.build(id, coarse);
        const int n = m.fixedTriangles();
        if (n < least) { least = n; best = std::move(m); }
        if (least + bodies <= budget) break;
    }
    return least < fixed ? meshPart(best) : b;
}

} // namespace forge
