// sj_partforge: turns .forge definitions into part folders for the game (docs/partforge/).
//   sj_partforge check   side-stick.forge                    parse, build and report; writes nothing
//   sj_partforge preview side-stick.forge                    the contact sheet in a window; P saves it, Enter exports the part
//   sj_partforge sheet   side-stick.forge --png sheet.png    the contact sheet, without a window
//   sj_partforge build   side-stick.forge --out assets       writes assets/parts/<id>/

#include "Export.h"
#include "Preview.h"
#include "Window.h"

#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>

#include <cstdio>
#include <memory>
#include <mutex>

using namespace forge;

int main(int argc, char** argv) {
    // Only the preview needs a display
    if (argc > 1 && qstrcmp(argv[1], "preview") != 0 && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QCommandLineParser cl;
    cl.setApplicationDescription("Builds ship and cockpit parts from .forge definitions.");
    cl.addHelpOption();
    cl.addPositionalArgument("command", "check, preview, sheet or build");
    cl.addPositionalArgument("file", "a .forge file (sheet also takes any .obj)");
    const QCommandLineOption part("part", "Only this part of the file.", "id"), out("out", "Assets directory to write to (default: assets).", "dir", "assets"),
        png("png", "The contact sheet's file (several parts: the part's name is added).", "file"), force("force", "Replace files that differ."),
        lib("lib", "Another folder to find imports in (repeatable).", "dir"), pose("pose", "Pose a joint: name=value or name=x,y,z (repeatable).", "joint"),
        set("set", "Override a part's param: name=value, in metres and degrees (repeatable).", "param"), views("views", "The sheet's four views.", "a,b,c,d"),
        wire("wire", "Show the triangles on the sheet."), angle("angle", "The three-quarter view's yaw and pitch, degrees.", "yaw,pitch"), panel("panel", "Pixels per panel (default 640).", "px"),
        zoom("zoom", "Magnify the three-quarter view.", "factor"), zup("z-up", "The .obj has Z up (and its back toward +Y)."), density("density", "Triangle density, instead of the part's own (1: as drawn, 0.5: about half).", "x"), facet("facet", "How blocky, instead of the part's own figure: 0 smooth, 1 flat facets.", "x"), solid("solid", "Leave out triangles that can't be seen from outside: 1 or 0, instead of the part's own figure.", "0|1"), budget("triangles", "The most triangles a part may have, instead of its own figure.", "n"), palette("palette", "The game's palette (default: <out>/palette.json, else assets/palette.json).", "file");
    cl.addOptions({part, out, png, force, lib, pose, set, views, wire, angle, panel, zoom, zup, budget, density, facet, solid, palette});
    cl.process(app);
    const QStringList pos = cl.positionalArguments();
    if (pos.size() != 2 || !QStringList{"check", "preview", "sheet", "build"}.contains(pos[0])) { std::fprintf(stderr, "%s", qPrintable(cl.helpText())); return 2; }

    try {
        BuildInputs in;
        in.libs = cl.values(lib);
        auto pair = [](const QString& s) { const int i = int(s.indexOf('=')); if (i < 1) throw Error("expected name=value, not \"" + s + "\""); return std::pair(s.left(i), s.mid(i + 1)); };
        auto number = [](const QString& s) { bool ok; const double v = s.toDouble(&ok); if (!ok) throw Error("\"" + s + "\" is not a number"); return v; };
        for (const QString& s : cl.values(pose)) {
            const auto [k, v] = pair(s);
            const QStringList c = v.split(',');
            if (c.size() != 1 && c.size() != 3) throw Error("a pose is one number or three: " + s);
            in.pose[k] = {number(c[0]), c.size() > 2 ? number(c[1]) : 0, c.size() > 2 ? number(c[2]) : 0};
        }
        for (const QString& s : cl.values(set)) { const auto [k, v] = pair(s); in.set[k] = number(v); }
        SheetOptions o;
        if (cl.isSet(views)) o.views = cl.value(views).split(',');
        if (cl.isSet(angle)) { const QStringList a = cl.value(angle).split(','); if (a.size() != 2) throw Error("--angle is yaw,pitch"); o.yaw = number(a[0]); o.pitch = number(a[1]); }
        if (cl.isSet(panel)) o.panel = std::clamp(int(number(cl.value(panel))), 64, 4096);
        if (cl.isSet(zoom)) o.zoom = number(cl.value(zoom));
        o.wire = cl.isSet(wire);
        QString pf = cl.value(palette);
        if (pf.isEmpty()) { pf = cl.value(out) + "/palette.json"; if (!QFileInfo::exists(pf)) pf = "assets/palette.json"; }
        const Materials pal = loadPalette(pf);

        if (cl.isSet(budget)) in.budget = int(number(cl.value(budget)));
        if (cl.isSet(density)) in.density = number(cl.value(density));
        if (cl.isSet(solid)) in.solid = number(cl.value(solid)) != 0;
        if (cl.isSet(facet)) in.facet = number(cl.value(facet));
        auto make = [](const Program& p, const QString& id) { return buildPart(p, id); };
        if (pos[1].endsWith(".obj", Qt::CaseInsensitive)) {   // any mesh on the same sheet, to compare with
            if (pos[0] != "sheet") throw Error("only `sheet` takes an .obj");
            Materials own;
            const Built b = readObj(pos[1], cl.isSet(zup), pal, own);
            const QString f = cl.isSet(png) ? cl.value(png) : QFileInfo(pos[1]).completeBaseName() + ".png";
            if (!contactSheet(b, pal, own, o).save(f)) throw Error("cannot write " + f);
            std::printf("%s: %d triangles\n  saved %s\n", qPrintable(b.part.id), b.triangles, qPrintable(f));
            return 0;
        }

        auto prog = std::make_shared<Program>(in);
        prog->load(pos[1]);
        QStringList ids = prog->partIds();
        if (cl.isSet(part)) { if (!ids.contains(cl.value(part))) throw Error("no part \"" + cl.value(part) + "\" in " + pos[1] + " (it has: " + ids.join(", ") + ")"); ids = {cl.value(part)}; }
        if (ids.isEmpty()) throw Error(pos[1] + " has no part");
        const QString source = QFileInfo(pos[1]).fileName();
        auto pngFor = [&](const QString& id) {
            QString f = cl.value(png);
            if (f.isEmpty()) return id.section('/', -1) + ".png";
            if (ids.size() > 1) { const QFileInfo i(f); f = i.path() + "/" + i.completeBaseName() + "-" + id.section('/', -1) + ".png"; }
            return f;
        };

        if (pos[0] == "preview") {
            // Reads the files again each time, so edits show; the last good program stays if they don't parse
            std::mutex lock;   // the window builds on another thread, which swaps `prog`
            auto current = [&] { const std::lock_guard g(lock); return prog; };
            PreviewWindow w(ids, [&](const QString& id, const Tuning& t) {
                    BuildInputs i = in; i.density = t.density; i.facet = t.facet; i.budget = t.budget; i.solid = t.solid;
                    for (const auto& [k, v] : t.set) i.set[k] = v;
                    auto p = std::make_shared<Program>(i); p->load(pos[1]); Built b = make(*p, id); checkMaterials(b, pal, p->materials()); const std::lock_guard g(lock); prog = p; return b; },
                [&] { return current()->materials(); }, [&] { return current()->files(); }, pal, o, Tuning{in.density, in.facet, in.budget, in.solid, in.set},
                [&](const Built& b, const QImage& img) { const QString f = pngFor(b.part.id); if (!img.save(f)) throw Error("cannot write " + f); return "Saved " + QFileInfo(f).absoluteFilePath(); },
                [&](const Built& b) { exportPart(b, pal, current()->materials(), source, cl.value(out), cl.isSet(force)); return "Exported to " + cl.value(out) + "/parts/" + b.part.id; });
            w.show();
            return app.exec();
        }
        bool bad = false;
        for (const QString& id : ids) {
            QElapsedTimer t; t.start();
            const Built b = make(*prog, id);
            checkMaterials(b, pal, prog->materials());
            std::printf("%s: %d triangles, %lld ms\n", qPrintable(id), b.triangles, static_cast<long long>(t.elapsed()));
            if (b.part.solid) std::printf("  %d hidden triangles left out (the list below counts them)\n", b.hidden);
            for (const auto& s : b.stats) {
                if (!s.dense) { std::printf("  %-14s %5d triangles, regular\n", qPrintable(s.name), s.triangles); continue; }
                std::printf("  %-14s %5d triangles (from %d), off the surface by %.2f mm at most (asked %.2f), grid %.2f mm%s\n", qPrintable(s.name), s.triangles, s.dense, s.deviation * 1e3, s.tolerance * 1e3,
                            s.detail * 1e3, s.open ? qPrintable(QString("  NOT CLOSED: %1 edges").arg(s.open)) : "");
                bad = bad || s.open;
            }
            for (const JointInfo& j : b.part.joints) std::printf("  joint %s (%s) at %g\n", qPrintable(j.name), qPrintable(j.type), j.type == "ball" ? norm(j.value) : j.value.x);
            for (const QString& w : b.part.warnings) std::printf("  warning: %s\n", qPrintable(w));
            if (pos[0] == "sheet") { const QString f = pngFor(id); if (!contactSheet(b, pal, prog->materials(), o).save(f)) throw Error("cannot write " + f); std::printf("  saved %s\n", qPrintable(f)); }
            if (pos[0] == "build") for (const QString& f : exportPart(b, pal, prog->materials(), source, cl.value(out), cl.isSet(force))) std::printf("  wrote %s\n", qPrintable(f));
        }
        return bad ? 1 : 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
