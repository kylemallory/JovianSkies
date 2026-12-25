# Texture credits

All these images are works of US government agencies (NASA, USGS), which are not subject to copyright in the United States. They are credited as their publishers ask. `tools/make_sky_textures.sh` rebuilds them from the originals.

| File | Source | Credit |
|---|---|---|
| `milkyway.jpg` | NASA SVS, *Deep Star Maps 2020* (`starmap_2020_8k.exr`), https://svs.gsfc.nasa.gov/4851 | NASA/Goddard Space Flight Center Scientific Visualization Studio; visualization by Ernie Wright (USRA). Star data: Gaia DR2 (ESA/Gaia/DPAC), Hipparcos-2, Tycho-2. |
| `io.jpg` | USGS Astrogeology, *Io Galileo SSI / Voyager Color Merged Global Mosaic 1 km* | USGS Astrogeology Science Center; NASA/JPL Galileo SSI and Voyager. |
| `europa.jpg` | USGS Astrogeology, *Europa Voyager - Galileo SSI Global Mosaic 500 m* | USGS Astrogeology Science Center; NASA/JPL Galileo SSI and Voyager. |
| `ganymede.jpg` | USGS Astrogeology, *Ganymede Voyager - Galileo SSI Global Mosaic 1 km* | USGS Astrogeology Science Center; NASA/JPL Galileo SSI and Voyager. |
| `callisto.jpg` | USGS Astrogeology, *Callisto Voyager - Galileo SSI Global Mosaic 1 km* | USGS Astrogeology Science Center; NASA/JPL Galileo SSI and Voyager. |
| `jupiter.jpg` | NASA Photojournal **PIA07782**, *Cassini's Best Maps of Jupiter* | NASA/JPL/Space Science Institute. |

How each file is stored:

- **`milkyway.jpg`:** celestial (J2000 equatorial) equirectangular, 0h right ascension at the centre, RA increasing to the left. It stores the cube root of linear radiance, which the renderer cubes back.
- **`io.jpg`:** simple cylindrical, longitude 0 (the sub-Jupiter point) at the centre, east to the right. Values are linear reflectance.
- **`europa.jpg`, `ganymede.jpg`, `callisto.jpg`:** greyscale at 4096 × 2048, rolled so longitude 0 is at the centre like Io. Brightness is normalised to a mean of 0.5; the renderer applies each moon's albedo and tint.
- **`jupiter.jpg`:** cylindrical, sRGB.
