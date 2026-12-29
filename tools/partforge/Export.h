#pragma once
#include "Build.h"

namespace forge {

// Checks every material is known: a palette name or one the .forge files define.
void checkMaterials(const Built& b, const Materials& palette, const Materials& own);

// Writes <out>/parts/<id>/: part.json, mesh[.exterior|.interior].obj and materials.mtl. Without `force`, files that exist
// are kept if anything about them differs, and that is an error (they may have been edited by hand). Returns the files written.
QStringList exportPart(const Built& b, const Materials& palette, const Materials& own, const QString& source, const QString& out, bool force);

// An existing mesh, for the contact sheet. Materials that aren't known come from its .mtl, or are a plain dark grey.
Built readObj(const QString& file, bool zUp, const Materials& palette, Materials& own);

} // namespace forge
