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

# Jupiter: Cassini global map (PIA07782), cylindrical, sRGB.
magick "$SRC/PIA07782.tif" -filter Lanczos -resize 4096x2048! -quality 92 "$OUT/jupiter.jpg"
ls -la "$OUT"
