// sj_partgen: writes the built-in hulls as part OBJs and assembly files.
//   sj_partgen [--out assets] [--force]
// Existing files are kept unless --force is given (so edits made in Blender survive a re-run).

#include "PartGen.h"

#include <QCoreApplication>
#include <QCommandLineParser>

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription("Writes the built-in ships as part OBJ meshes and assembly files.");
    parser.addHelpOption();
    QCommandLineOption outDir("out", "Assets directory (default: assets).", "dir", "assets");
    QCommandLineOption force("force", "Overwrite existing files.");
    parser.addOptions({outDir, force});
    parser.process(app);

    Out out(parser.value(outDir), parser.isSet(force));
    buildMetis(out);
    buildAmalthea(out);
    buildThebe(out);
    buildAdrastea(out);
    buildHimalia(out);
    buildCarme(out);
    out.palette();
    out.wearTexture();
    qInfo("sj_partgen: %d files written, %d existing files kept%s", out.written, out.skipped,
          out.skipped && !parser.isSet(force) ? " (use --force to overwrite)" : "");
    return 0;
}
