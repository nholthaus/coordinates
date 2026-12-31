# Drawing maps

Use `projection.h` for point calculations, `map.h` for a drawing and `shoreline.h` for binary shorelines. These headers are individually opt-in. Link against `coordinates::coordinates` as usual.

For a rotating ellipsoid with sunlight, terrain, local files and timed tracks, see [Drawing a globe](globe.md).

## Draw a coastline

With the file readers enabled and a GeoJSON subset containing the mainland, Tasmania and nearby islands, the following program writes a scalable outline and a printable Letter sheet.

```cpp
#include <map.h>

using namespace units::literals;

int main()
{
    const GeoJSON australia("australia.geojson");
    const AzimuthalEquidistant projection(-27.0_deg, 134.0_deg);

    Map map(projection);
    map.outline(australia);
    map.writeSvg("australia.svg");
    map.writePdf("australia.pdf", 11.0_in, 8.5_in);
}
```

Change the declaration to `const Mercator projection(134.0_deg);` to keep the central meridian and switch to ellipsoidal Mercator. To select features in a larger file, use `GeoJSON countries("countries.geojson", "ADMIN", "Australia");`. Feature selection retains every polygon of each matching feature, including distant islands if present.

## Draw a second layer

```cpp
const KML flight("flight.kml");
map.draw(flight, Color::Red);
map.writeSvg("flight.svg", 11.0_in, 8.5_in);
const Image image = map.image(1600, 1200);
```

The first drawing sets the extent. Subsequent layers are clipped to it. Use `map.fit(area)` or `map.fit(southwest, northeast)` with two projected points to fix the extent explicitly. Do this before drawing a single isolated point. A horizontal or vertical line gets a square extent. The page uses one scale for both axes. Physical sheets have a 24 point margin. Raster arguments are width followed by height. Supply a HillshadeCanvas as the third argument of image to sample terrain underneath the vectors. This uses nearest neighbour sampling.

Use `map.draw(track)` for an ordered range of geodetic points, including a coastline stored as an open polyline. Use `outline` for closed rings. Both operations stroke geometry. They preserve holes as boundaries, without filling polygons. Successive vertices follow the short longitude interval with linear latitude interpolation and adaptive subdivision. Insert intermediate vertices to specify the long way around or to describe a particular route. The renderer cuts paths at the view seam and refines visible portions at the horizon. Subdegree visible slivers between invisible samples may be missed. Set finite bounds for views with an unbounded horizon.

## Draw contours, coastlines and tracks

Use `<map.h>` with a loaded terrain tile. Each drawing adds a layer, so omit
the outline or route when the elevation lines alone tell the story.

```cpp
Map map(Equirectangular{});
map.contours(tile, 20_m, Color{118, 79, 44});
map.outline(coastline, Color{22, 90, 153});
map.draw(track, Color::Red);
map.writeSvg("relief.svg");
```

As the first layer, contours fit the full grid even on flat terrain. With an
existing map, they use its projection and bounds. The lines carry through to
PDF and raster output. For shaded relief beneath the strokes, use
`map.image(1600, 1200, HillshadeCanvas(&tile))`. The tile's geographic
reference must match the map. Elevations keep their source reference. A zero
contour can cross inland terrain, so supply a separate coastline for land
boundaries.

### Supply your own grid

`<contours.h>` works independently of the map renderer and DTED. For a
row-major array in metres, use a sample function and a height interval.

```cpp
const ElevationGrid grid(width, height, [&](int x, int y) {
    return units::meters<>(heights[y * width + x]);
});
grid.contours(10_m, [&](const ContourSegment& s) {
    // s.level is the height. Draw from (s.a.x, s.a.y) to (s.b.x, s.b.y).
});
```

Each post is read once. `(0, 0)` is the centre of the first sample. X increases
with column and Y with row. Supply a nonfinite height for a void. The grid skips
cells touching a void and interpolates crossings linearly on valid edges. The
bilinear saddle determines how four crossings connect. A sample on a
level belongs to the high side, allowing for floating-point rounding within
one machine epsilon times the absolute height. Output consists of segments at
multiples of the positive interval in the grid's height reference.

For geographic rendering, call `map.contours(grid, 10_m, locate)` where
`locate(x, y)` returns the geographic location of a fractional sample index.
For example, if `west` and `north` locate the first post and `dx` and `dy`
are positive angular spacings on a north-up WGS84 grid, use

```cpp
const auto locate = [&](double x, double y) {
    return GeographicLocation<WGS84_G1674>(north - y * dy, west + x * dx);
};
map.contours(grid, 10_m, locate);
```

## Draw a flight over a terrain tile

With a loaded `DTEDTile tile`, create the background once. Keep it alive while working with the frames. Include `<mapcanvas.h>` alongside `<coordinates.h>`.

```cpp
const HillshadeCanvas terrain(&tile);
MapCanvas frame(terrain);
frame.drawTrack(flightPath, Color::Red);
frame.marker(destination, 3, Color{0, 220, 255});
frame.drawRay(aircraft, destination, Color{255, 240, 0});
frame.drawAircraft(aircraft, 45.0_deg, -10.0_deg, Color{255, 255, 255});
frame.writePpm("flight.ppm");
```

`flightPath` is a range of geodetic points. The aircraft and destination must already be expressed in the tile's geographic reference. Altitudes have no effect on this drawing. Use latitude within ±90° and longitude within ±180°. Tracks and rays connect points with straight segments on the raster and follow the short longitude interval at the date line. A ray here is a drawn segment. Compute the physical intersection separately.

`plot(point, color)` changes one pixel. Marker radii are in pixels. The aircraft symbol points clockwise from north with a dot at its nose. Its wing rotates by the signed bank angle, clockwise for a positive bank. This indicates attitude symbolically. The example in `sensorTerrainHit.cpp` uses a custom planform to show a particular mount location.

Each frame owns its image. Copy a frame to preserve a track while adding temporary overlays, or start another frame from the unmarked background. Use `frame.image().rgb()` to read the row-major RGB bytes. The header also accepts a north-up geographic background providing `blank()` and `project(latitude, longitude)`. A background's `writePpm(image, path)` is needed only for file output.

## Locate a pixel

`map.viewport(width, height)` captures the current projection and bounds. Use the same dimensions as `map.image` to pick a location or align an overlay. A viewport also works without a map or a renderer.

```cpp
#include <viewport.h>

using namespace units::literals;

const Equirectangular projection;
const auto sw = projection.project(-1.0_deg, -2.0_deg);
const auto ne = projection.project( 1.0_deg,  2.0_deg);
const Viewport view(projection, sw, ne, 801, 401);
const Pixel pixel = view.project(0.5_deg, -0.5_deg);  // row 100, column 300
const auto location = view.unproject(pixel);
```

Row zero is at the top and column zero is at the left. Northing increases upwards. Each dimension needs at least two pixels. The view fits both axes at one scale and centres the drawing. The first and last pixel centres span the page. `project` accepts a geodetic point or latitude and longitude. It rounds to the nearest pixel. `unproject` returns the location at the pixel centre, clamped to the fitted edge where the boundary cuts a pixel. The inverse can differ from the original by half a pixel on each axis. Points outside the bounds and pixels in the margins throw `std::out_of_range`. The projection's domain still applies when the visible surface covers only part of the page.

For a small standalone installation, `mapprojection.h` needs only `angles.h` and units. It provides Equirectangular, Mercator, WebMercator and the spherical azimuthal views. Ordinary plate carrée points can be projected at compile time. `viewport.h` adds `pixel.h` and the `MapProjection` concept. A projection supplies a nested `Point` with easting and northing in metres, `project(lat, lon)` and `unproject` from either a projected point or two lengths.

## Work with a projected point

```cpp
const LLA hobart(-42.88_deg, 147.33_deg, 0.0_m);
const UTM grid(55, Hemisphere::South);

const auto point = grid.project(hobart);
const auto east  = point.easting();
const auto north = point.northing();
const auto place = grid.unproject(point);
```

East and north are lengths. The inverse recovers a horizontal position with latitude and longitude. Altitude is discarded by projection. Projected points have the projection family in their type and carry their defining parameters. Different parameters throw on inverse. Pass two lengths directly to unproject when the grid is already known. Use visible(latitude, longitude) for a domain check. Invalid inputs and undefined inverses throw. No datum shift or automatic UTM zone change occurs.

| Construction | Model and limits |
| --- | --- |
| AzimuthalEquidistant(lat, lon) or AzimuthalEquidistant(centre) | Ellipsoidal geodesics. Excludes the last degree around the antipode. |
| Mercator(lon), WebMercator(lon) | WGS84 ellipsoid and sphere respectively. Poles excluded. Scale grows towards each pole. Mercator preserves local angles on the ellipsoid and WebMercator does so on its reference sphere. |
| Equirectangular(lon, parallel) | Sphere. Both angles default to zero. Meridional scale is constant. East-west scale is true at the standard parallel and its opposite, and grows towards either pole. Polar standard parallels are invalid. |
| TransverseMercator(lon, lat), UTM(zone, hemisphere) | WGS84, fourth-order series, within 15 degrees of the central meridian. UTMs require the selected hemisphere and latitudes from 80 S to 84 N. |
| LambertConformalConic(lat, lon, parallel1, parallel2), AlbersEqualArea(lat, lon, parallel1, parallel2) | WGS84, two standard parallels and zero false offsets. |
| Orthographic, Stereographic, Gnomonic, LambertAzimuthalEqualArea | Sphere. Supply latitude and longitude or a Hemisphere pole and optional longitude. Orthographic compresses radial distances towards the limb and excludes the far side. Gnomonic maps great circles to lines, stretches distances towards the horizon and excludes the horizon and far side. |
| Sinusoidal, Mollweide, EqualEarth, Robinson, WinkelTripel | Sphere. Optional central meridian. Robinson uses cubic Hermite interpolation of five-degree table values. Other interpolation schemes give slightly different results. |

The spherical methods use a radius of 6378137 metres. The ellipsoidal methods use WGS84 unless the centre of an azimuthal equidistant map supplies another datum. These are mathematical projections. They do not implement a general CRS database.

## Reading files

The binary readers in `shoreline.h` work without parser dependencies.

- `Shapefile("coast.shp")` reads 2D polyline and polygon records, including multipart geometry and optional DBF attributes. Supply a supported geographic WGS84 ESRI .prj or explicitly pass WGS84_G1674{} when the sidecar is absent.
- `GSHHG("gshhs_l.b")` reads native big-endian shoreline polygons and preserves container identifiers.

For GeoJSON, KML and GPX, install the nlohmann_json and tinyxml2 CMake packages and configure coordinates with `-DCOORDINATES_ENABLE_GEOGRAPHY=ON`. The option defaults to OFF. The tested versions are 3.12.0 and 11.0.0. The parsers load local files into memory. A file constructor reports the path and cause on failure.

- GeoJSON accepts geographic features, collections and multi-geometries, with longitude first.
- KML reads local placemark geometry and names. Styling is ignored. Network links, overlays, models and extended tracks are unsupported.
- GPX reads waypoints, routes and track segments.

The file adapters expose paths with source feature indices. Use already extracted data for compressed archives. KMZ and GeoPackage are outside this interface.
