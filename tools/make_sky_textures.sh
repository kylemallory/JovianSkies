#!/bin/sh
# Builds assets/textures/ from public-domain NASA and USGS imagery (credits: assets/textures/CREDITS.md).
#   tools/make_sky_textures.sh <download-dir>
# Downloads the sources into <download-dir> if missing (~350 MB). Needs curl, ImageMagick 7 (with
# OpenEXR) and python3 with numpy and Pillow. Players need none of this: the results are embedded.
set -eu
cd "$(dirname "$0")/.."
SRC="${1:?usage: tools/make_sky_textures.sh <download-dir>}"
OUT=assets/textures
mkdir -p "$SRC" "$OUT"

fetch() { [ -s "$SRC/$1" ] || curl -fL --retry 3 -o "$SRC/$1" "$2"; }
fetch starmap_2020_8k.exr https://assets.science.nasa.gov/content/dam/science/cds/svs/a000000/a004800/a004851/starmap_2020_8k.exr
fetch io_clrmerge_1km.tif https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/Io_GalileoSSI-Voyager_Global_Mosaic_ClrMerge_1km.tif
fetch PIA07782.tif https://assets.science.nasa.gov/content/dam/science/psd/photojournal/pia/pia07/pia07782/PIA07782.tif
fetch Europa_Voyager_GalileoSSI_global_mosaic_500m.tif https://planetarymaps.usgs.gov/mosaic/Europa_Voyager_GalileoSSI_global_mosaic_500m.tif
fetch Ganymede_Voyager_GalileoSSI_global_mosaic_1km.tif https://planetarymaps.usgs.gov/mosaic/Ganymede_Voyager_GalileoSSI_global_mosaic_1km.tif
fetch Callisto_Voyager_GalileoSSI_global_mosaic_1km.tif https://planetarymaps.usgs.gov/mosaic/Callisto_Voyager_GalileoSSI_global_mosaic_1km.tif

# Milky Way: linear HDR (0..1), celestial coordinates, RA 0h at the centre increasing to the left.
# Stored as v = L^(1/3) in 8 bits so the faint Milky Way survives; the renderer cubes it back.
magick "$SRC/starmap_2020_8k.exr" -define quantum:format=floating-point -depth 32 "rgb:$SRC/starmap_8k.f32"
python3 -I - "$SRC/starmap_8k.f32" "$OUT/milkyway.jpg" <<'EOF'
import sys
import numpy as np
from PIL import Image
a = np.fromfile(sys.argv[1], dtype=np.float32).reshape(4096, 8192, 3)
v = np.cbrt(np.clip(a, 0.0, 1.0))
Image.fromarray((v * 255.0 + 0.5).astype(np.uint8), "RGB").save(sys.argv[2], quality=90, optimize=True)
EOF
rm -f "$SRC/starmap_8k.f32"

# Io: Galileo SSI / Voyager colour mosaic, simple cylindrical, longitude 0 (sub-Jupiter) at the centre,
# east to the right. Values are linear reflectance (DN x 0.004724); kept linear.
# (Read with Pillow: ImageMagick misreads this TIFF's planar band layout and returns grey.)
python3 -I - "$SRC/io_clrmerge_1km.tif" "$OUT/io.jpg" <<'EOF'
import sys
from PIL import Image
Image.MAX_IMAGE_PIXELS = None
Image.open(sys.argv[1]).convert("RGB").resize((8192, 4096), Image.LANCZOS).save(sys.argv[2], quality=92, optimize=True)
EOF

# Europa, Ganymede, Callisto: Voyager/Galileo greyscale mosaics, simple cylindrical but centred on
# longitude 180, so they are rolled half a turn (longitude 0 at the centre, east to the right, as Io).
# Brightness is normalised to a mean of 0.5; the renderer applies each moon's real albedo and tint.
for m in Europa:500m Ganymede:1km Callisto:1km; do
    name=${m%%:*}; res=${m##*:}
    python3 -I - "$SRC/${name}_Voyager_GalileoSSI_global_mosaic_${res}.tif" "$OUT/$(echo "$name" | tr A-Z a-z).jpg" <<'EOF'
import sys
import numpy as np
from PIL import Image
Image.MAX_IMAGE_PIXELS = None
im = Image.open(sys.argv[1]).convert("L").resize((4096, 2048), Image.LANCZOS)
a = np.roll(np.asarray(im).astype(np.float32), 2048, axis=1)
nodata = a <= 2                                    # unimaged areas (near the poles) are 0
mean = a[~nodata].mean()
for y in range(a.shape[0]):                        # fill them with the row's mean (or the global mean)
    row = a[y]; hole = nodata[y]
    if hole.any():
        row[hole] = row[~hole].mean() if (~hole).sum() > 0.2 * row.size else mean
a = np.clip(a * (128.0 / mean), 0, 255)
Image.fromarray(a.astype(np.uint8), "L").save(sys.argv[2], quality=92, optimize=True)
EOF
done

# Jupiter: Cassini global map (PIA07782), cylindrical, sRGB.
magick "$SRC/PIA07782.tif" -filter Lanczos -resize 4096x2048! -quality 92 "$OUT/jupiter.jpg"
ls -la "$OUT"
