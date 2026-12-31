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

This is the northwest sample of a Tasmania tile. The [product specification](https://dataspace.copernicus.eu/explore-data/data-collections/copernicus-contributing-missions/collections-description/COP-DEM) gives WGS84 G1150 horizontal coordinates and EGM2008 heights in metres. Buildings and vegetation can contribute to the surface. The type excludes bare-ground clearance. To change height references, supply the [matching model](#convert-between-egm2008-and-wgs84-heights).

Latitude and longitude must already be in the grid frame. For a typed site use `PositionGeodetic<Datum<horizontalDatums::WGS84_G1150>>`. The coordinate type checks the realization and ignores the site altitude for a terrain query. [EPSG operation 7670](https://epsg.io/7670) defines the zero tie between G1150 and ITRF2000 at epoch 2001.0.

## Convert between EGM2008 and WGS84 heights

Keep a local copy of the [PROJ EGM2008 grid](https://cdn.proj.org/us_nga_egm08_25.tif) and pass it once to `geoids::EGM2008`. The library opens the local file through GDAL and reads only the needed blocks. No model download or network access is required at runtime.

```cpp
const geoids::EGM2008 model{"us_nga_egm08_25.tif"};
const auto surface = terrain.elevation(-42_deg, 147_deg, model);
const auto h = model.ellipsoidal(37_deg, -119_deg, heights::Orthometric(100_m));
const auto H = model.orthometric(37_deg, -119_deg, heights::Ellipsoidal(100_m));
```

At 37° N, 119° W the undulation is about −26.15 m. A height of 100 m above EGM2008 becomes 73.85 m above the ellipsoid. In the opposite direction 100 m above the ellipsoid becomes 126.15 m above EGM2008. Use `model.undulation(lat, lon)` for the signed separation itself. Each call returns a checked result. The terrain overload keeps the source's horizontal realization and surface type, so a canopy is still a canopy. Supplying a different vertical model is a compile-time error.

The [PROJ distribution notes](https://cdn.proj.org/us_nga_README.txt) identify this as a public-domain grid derived from NGA's EGM2008 model using GeographicLib. It contains 8,640 × 4,321 point samples at 2.5 arc minutes, with WGS84 ellipsoidal input (EPSG 4979), EGM2008 height output (EPSG 3855) and undulations in metres. Bilinear interpolation joins the last longitude to the first. The poles are included. The grid is a separate input and is not bundled. Verify your file against the tested SHA-256 `4191d471eefebf24091b56dbc604353cb3b8cf8cc70e448bb9ae56a272bef17a` to reproduce these tests.

A default-constructed model returns `ConversionUnavailable`. Opening an unreadable file throws `TerrainException`. A conflicting reference, registration, grid geometry or measurement band is rejected. A missing post returns `NoData`. A failed terrain lookup keeps its error. The reader checks metadata, not the authenticity of a file. It never substitutes EGM96 or silently assumes zero undulation.

For the optional real-grid checks add `-DCOORDINATES_TEST_EGM2008_FILE=/path/to/us_nga_egm08_25.tif` to the GeoTIFF configuration and run `ctest --test-dir build -C Release -R EGM2008 --output-on-failure`. The [NGA harmonic checks](geoid-models-audit.md) test the sign and magnitude of both conversions. A separate PROJ calculation checks interpolation on the same input grid. Agreement with that calculation measures implementation consistency.

## Enable the reader

Install the GDAL development package, version 3.6 or newer, with the GTiff driver and its PROJ database. For example, on Ubuntu install `libgdal-dev`. From the Coordinates source directory run

```sh
cmake -S . -B build -DCOORDINATES_ENABLE_GEOTIFF=ON
cmake --build build --config Release
ctest --test-dir build -C Release -R GeoTIFFTest --output-on-failure
```

The option defaults to off. DTED and geoid tables are independent. An installed consumer uses `find_package(coordinates 2.2 CONFIG REQUIRED)` and links `coordinates::coordinates`. Keep the GDAL runtime, GDAL data directory and PROJ database available when running the application. The tests generate local files in C++ and need no downloaded tiles.

## Read a USGS seamless elevation tile

For a [USGS 3DEP bare-earth DEM](https://data.usgs.gov/datacatalog/data/USGS%3A35f9c4d4-b113-4c8d-8691-47c428c29a5b), first check the tile metadata. Use `USGS3DEP` only for area pixels in geographic NAD83 with NAVD88 heights in metres and a declared no-data value. [Other USGS products](https://www.usgs.gov/faqs/what-projection-horizontal-datum-vertical-datum-and-resolution-a-usgs-digital-elevation-model) can have different projections or vertical references.

```cpp
const Terrain terrain{USGS3DEP{"USGS_1_n42w070_20230117.tif"}};
const auto elevation = terrain.elevation(41.971597222138854_deg, -70.001180555970805_deg);
```

Here the caller supplies latitude and longitude in the tile's own grid. The [Cape Cod metadata](https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/1/TIFF/historical/n42w070/USGS_1_n42w070_20230117.xml) names NAD83 without a realization or coordinate epoch. The GeoTIFF records EPSG 4269. Neither identifies a transformation to the library's NAD83(2011). The native result carries `terrainReferences::NAD83` and `terrainReferences::NAVD88`. It accepts no typed site, infers no geoid correction and supports no clearance calculation. A conflicting embedded vertical CRS is rejected. A two-dimensional file relies on your check of its metadata.

### Repeat the Cape Cod comparison

Download the [original 17 January 2023 tile](https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/1/TIFF/historical/n42w070/USGS_1_n42w070_20230117.tif). Add `-DCOORDINATES_TEST_3DEP_FILE=/path/to/USGS_1_n42w070_20230117.tif` to the GeoTIFF configuration above. CMake checks the file hash. The optional test reads it in place. The USGS metadata identifies the public-domain source and its limitations. No tile is bundled.

The independent comparison used libtiff to read the full-resolution 512 × 512 blocks directly. The 3,612 × 3,612 Float32 image has 64,800 fill samples of −999999 and 12,618,612 valid zeroes. Those zeroes can include flattened water. The coordinates use the tie point and pixel scales with a half-cell offset. Indices below start at zero in the northwest.

| Row | Column | Native height in metres |
| --- | --- | --- |
| 0 | 0 | 0 |
| 1 | 11 | 0 |
| 1 | 12 | No data |
| 62 | 63 | −0.0051394100300967693 |
| 107 | 1, 2 | 6.3447914123535156, 2.9725291728973389 |
| 108 | 1, 2 | 12.024473190307617, 4.5322723388671875 |

The example above lies at row 107.75, column 1.25. Weighting the last four values by 3, 1, 9 and 3 respectively and dividing by 16 gives 8.988998696208 m above NAVD88. The test allows 10⁻⁸ m for arithmetic rounding. This measures reader agreement. It does not establish survey accuracy.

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

Use one file with `USGS3DEP`. Its seamless tiles can include overlapping margins. The generic multi-file reader requires disjoint aligned posts and never silently trims or resamples those margins.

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

- Supply local, single-band, north-up geographic rasters. The reader opens only the GTiff driver and takes georeferencing from the file. For WGS84 the supported realizations are G1150, G1674 and G2296. Use `ellipsoids::WGS84`, `geoids::EGM96` or `geoids::EGM2008` as the vertical reference. A declared 3D EPSG 4979 grid requires ellipsoidal metres. The separate native NAD83 grid accepts only NAVD88. Compound CRS tags must match the declared horizontal and vertical references in metres.
- Construction throws `TerrainException` for an unreadable or unsupported file. Missing horizontal CRS, projected or rotated grids, incompatible references and unit conflicts fail explicitly. The product name is a caller declaration. The reader cannot authenticate an individual dataset or infer a missing reference from a filename.
- Bilinear sampling uses only the posts or pixel centres that contribute to the requested point. [GDAL normalizes both registrations](https://gdal.org/en/stable/development/rfc/rfc33_gtiff_pixelispoint.html) to a corner transform. Each query reads at most four samples at full resolution. Copies share synchronized datasets and GDAL manages the block cache.
- A location outside the first and last sample centres returns `OutsideCoverage`. This includes the outer half-cell margins of area rasters. Copernicus COGs omit shared eastern and southern posts. Include the adjacent files for those posts. This reader does not extend a tile to the pole, identify ocean from an absent file or fetch data. A failed read returns `ReadFailure`.
