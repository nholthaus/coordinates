# Read a local elevation grid

For a [Copernicus GLO-90 or GLO-30 surface tile](https://copernicus-dem-90m.s3.amazonaws.com/readme.html), pass the local file directly to `CopernicusDEM`. The same call works with a local cloud-optimized GeoTIFF (COG).

```cpp
#include <geotiffterrain.h>
#include <iostream>

using namespace coordinates;
using namespace units::literals;

int main()
{
    const Terrain terrain{CopernicusDEM{"Copernicus_DSM_COG_30_S43_00_E147_00_DEM.tif"}};
    const auto elevation = terrain.elevation(-42_deg, 147_deg);
    if (!elevation)
        return 1;
    std::cout << elevation->height.raw() << " m above EGM2008\n";
}
```

This is the northwest sample of a Tasmania tile. The [product specification](https://dataspace.copernicus.eu/explore-data/data-collections/copernicus-contributing-missions/collections-description/COP-DEM) gives WGS84 G1150 horizontal coordinates and EGM2008 heights in metres. Buildings and vegetation can contribute to the surface. The type excludes bare-ground clearance. A conversion that needs an EGM2008 undulation returns `TerrainError::ConversionUnavailable`.

Latitude and longitude must already be in the grid frame. For a typed site use `PositionGeodetic<Datum<horizontalDatums::WGS84_G1150>>`. The coordinate type checks the realization and ignores the site altitude for a terrain query. [EPSG operation 7670](https://epsg.io/7670) defines the zero tie between G1150 and ITRF2000 at epoch 2001.0.

## Enable the reader

Install the GDAL development package, version 3.6 or newer, with the GTiff driver and its PROJ database. For example, on Ubuntu install `libgdal-dev`. From the Coordinates source directory run

```sh
cmake -S . -B build -DCOORDINATES_ENABLE_GEOTIFF=ON
cmake --build build --config Release
ctest --test-dir build -C Release -R GeoTIFFTest --output-on-failure
```

The option defaults to off. DTED and geoid tables are independent. An installed consumer uses `find_package(coordinates CONFIG REQUIRED)` and links `coordinates::coordinates`. Keep the GDAL runtime, GDAL data directory and PROJ database available when running the application. The tests generate local files in C++ and need no downloaded tiles.

## Select a different product

Declare the realization, vertical reference, surface and band units from the data provider. A geographic EPSG 4326 grid alone cannot establish these. For example, a bare-earth survey in G1674 with EGM96 heights in metres and a documented raw fill value of −9999 can be read as follows.

```cpp
using Survey = GeoTIFF<horizontalDatums::WGS84_G1674, geoids::EGM96, TerrainSurface::Ground>;
const Survey source{"survey.tif", RasterUnit::Meters, -9999};
const Terrain terrain{source};
const auto height = terrain.elevation(40.5_deg, -75.5_deg);
```

Omit the fill argument when the file declares its own no-data value or the provider specifies no sentinel. An explicit fill must agree with any declared value. Masked or missing samples return `NoData` before the band scale and offset are applied. Zero and negative heights remain valid unless flagged. `RasterUnit::Feet` means international feet. Results use metres. Inspect `source.grid()` for the path, registration, size, first sample, steps, unit, scale, offset and fill. Keep the product release and provenance with your input file.

## Cross a file boundary

Pass neighbouring files from the same product together. For instance, two GLO-90 tiles at 71° N meet at the antimeridian. Their last and first posts are at 179.9975° E and 180° W. Sample halfway between them with the same `elevation` call.

```cpp
const Terrain terrain{CopernicusDEM{"Copernicus_DSM_COG_30_N71_00_E179_00_DEM.tif",
                                   "Copernicus_DSM_COG_30_N71_00_W180_00_DEM.tif"}};
const auto midpoint = terrain.elevation(72_deg, 179.99875_deg);
```

For the survey type above, use `Survey{{"west.tif", "east.tif"}, RasterUnit::Meters, -9999}`.
Both readers also accept an array or vector of `std::filesystem::path`. Inspect `source.grid(i)` for each file in input order, starting at zero. `source.grid()` describes the first file. The reader keeps each file open, so supply the local set needed for the query area.

All files must use the same horizontal and vertical references, surface, band units, registration, sample spacing and grid alignment. Combine only disjoint sets of posts. The reader rejects overlapping posts, half-cell shifts and changes of spacing, including Copernicus latitude bands with different longitude steps. It applies each file's own mask, fill, scale and offset. An exact post needs no neighbours. At a seam or four-file corner, a missing contributor returns `OutsideCoverage` and a masked or fill sample returns `NoData`.

To compare the antimeridian example with the two native edge columns, put the named tiles in one folder and add `-DCOORDINATES_TEST_COPERNICUS_DIR=/path/to/folder` to the CMake configuration above. The standard tests use a generated sloping grid, with and without file boundaries.

## Coverage and limits

- Supply local, single-band, north-up geographic WGS84 rasters. The reader opens only the GTiff driver and takes georeferencing from the file. The supported horizontal realizations are G1150, G1674 and G2296. Use `ellipsoids::WGS84`, `geoids::EGM96` or `geoids::EGM2008` as the vertical reference. A declared 3D EPSG 4979 grid requires ellipsoidal metres. Compound CRS tags must agree with EGM96 or EGM2008 heights in metres.
- Construction throws `TerrainException` for an unreadable or unsupported file. Missing horizontal CRS, projected or rotated grids, incompatible references and unit conflicts fail explicitly. The product name is a caller declaration. The reader cannot authenticate an individual dataset or infer a missing reference from a filename.
- Bilinear sampling uses only the posts or pixel centres that contribute to the requested point. [GDAL normalizes both registrations](https://gdal.org/en/stable/development/rfc/rfc33_gtiff_pixelispoint.html) to a corner transform. Each query reads at most four samples at full resolution. Copies share synchronized datasets and GDAL manages the block cache.
- A location outside the first and last sample centres returns `OutsideCoverage`. This includes the outer half-cell margins of area rasters. Copernicus COGs omit shared eastern and southern posts. Include the adjacent files for those posts. This reader does not extend a tile to the pole, identify ocean from an absent file or fetch data. A failed read returns `ReadFailure`.
