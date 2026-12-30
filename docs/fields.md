# Gravity and the standard atmosphere

Use a geodetic position to find local gravity. For air properties, specify the altitude convention of your input.

```cpp
#include "fields.h"
using namespace units::literals;

using Wgs = datums::WGS84_G1674;
constexpr PositionGeodetic<Wgs> site(50_deg, 4_deg, 1_km, 2024_yr);
constexpr auto gravity = site.normalGravity();  // 9.80762 m/s²
constexpr auto down    = site.gravityVector();  // local NED, positive down
const AccelerationVector<ECEFFrame<Wgs::horizontal_datum>> ecef = down;

constexpr auto air = standardAtmosphere(heights::Geometric{11_km});
constexpr auto tropopause = standardAtmosphere(heights::Geopotential{11_km});
constexpr auto geometric = geometricAltitude(heights::Geopotential{11_km}); // about 11,019 m
constexpr auto potential = geopotentialAltitude(geometric);
```

## Which altitude?

The atmosphere model measures geometric altitude **Z** from standard sea level. Geopotential altitude **H** represents the same change in gravitational potential at constant standard gravity. The model uses `H = r Z / (r + Z)` with an effective radius of 6,356,766 m. At 11 km geometric altitude the air is about 216.774 K. The tropopause at 11 km geopotential altitude is about 19 metres higher and 216.65 K.

The two tags keep the convention visible. A bare length or a tagged GPS height cannot silently select either input convention. Resolve the height reference first. A GPS ellipsoidal height and a sea-level altitude can differ by the local geoid undulation.

| Member | Quantity | Unit |
| --- | --- | --- |
| `air.temperature` | Kinetic temperature | K |
| `air.pressure` | Static pressure | Pa |
| `air.density` | Mass density | kg/m³ |
| `air.speedOfSound` | Speed of sound | m/s |

The seven layers cover sea level through **86 km geometric** (about 84.852 km geopotential). Inputs outside this interval throw `std::out_of_range`. The implementation derives base pressures once at compile time to keep adjacent layers continuous. Above 80 km geometric, it interpolates the mean molecular weight ratio to convert molecular-scale temperature to kinetic temperature. Pressure, density and sound speed use the molecular-scale temperature. These are reference conditions for dry air.

## What gravity includes

`normalGravity` uses the WGS 84 ellipsoid, Somigliana's formula and a second-order height correction. Use it near the surface where height is small compared with Earth's radius. It includes the effect of Earth's rotation on a stationary observer. Adding centrifugal acceleration again would double count it. The approximation omits local mass anomalies and the deflection of the vertical.

`gravityVector` points along geodetic down and preserves the site's origin, vertical datum and observation date. Convert this vector through the usual frame graph to express the acceleration in other axes. Both functions require a geodetic position on the WGS 84 ellipsoid, with latitude in [−90°, 90°], longitude in [−180°, 180°] or [0°, 360°] and a finite height. Invalid values throw `std::out_of_range`.

The atmosphere functions and normal gravity at ellipsoidal sites can run at compile time. Orthometric sites use the datum's geoid at runtime to recover ellipsoidal height. The EGM96 grid in Coordinates stores geoid heights at 15 arc-minute intervals. That grid supplies a height correction only. Computing the acceleration uses separate harmonic coefficients.

## Use the EGM96 field

Save the [ICGEM EGM96.gfc coefficient file](https://icgem.gfz.de/getmodel/gfc/971b0a3b49a497910aad23cd85e066d4cd9af0aeafe7ce6301a696bed8570be3/EGM96.gfc) locally. Include the optional header and reuse the model across sites.

```cpp
#include <egm96gravity.h>
using namespace units::literals;

const EGM96Gravity model{"EGM96.gfc"};
const PositionGeodetic<datums::WGS84_G1674> site(45_deg, 45_deg, 1_km);
const auto local = site.gravityVector(model);
const auto [north, east, down] = local.vector();
```

At this site the components are about −0.00001885, −0.00035389 and 9.80283794 m/s². This is apparent gravity in Earth-fixed axes. It includes centrifugal acceleration. Adding that term again in a simulation would count Earth's spin twice. Use ordinary vector conversion to express the result in ECEF or ENU.

The reader accepts the tide-free, fully normalized ICGEM file in degree order, with degree one omitted. Loading checks the model name, constants, ordering and completeness. A missing or incompatible file raises `std::runtime_error`. The model evaluates all degrees and orders through 360 in memory. The calculation differentiates the potential in geocentric coordinates and rotates the result into geodetic north and down. At a pole the supplied longitude sets the local axes. The file gives a radius of 6,378,136.3 m and GM of 398,600,441,500,000 m³/s². WGS 84 still defines the position ellipsoid. Use this exterior field near or above Earth's surface. The calculation rejects geocentric radii below 99% of the model radius. It cannot resolve local terrain density or tides.

The [tests](../test/suites/egm96gravitytest.cpp) generate a synthetic field in C++ for closed-form checks, including a polar case and the final order. For the 24 full-field comparisons, configure with the path to your copy.

```sh
cmake -S . -B build -DCOORDINATES_TEST_EGM96_FILE=/path/to/EGM96.gfc
cmake --build build --config Release
ctest --test-dir build -C Release -R 'GravityCoefficients|Egm96Gravity' --output-on-failure
```

The reference file's SHA-256 is `5247a9e9c316dd2c8f8fd491d53be0e163cb5cb3676b021754240cc9e44cb43b`. To reproduce the comparison with [GeographicLib 2.5 Gravity](https://geographiclib.sourceforge.io/C++/doc/Gravity.1.html), copy its [EGM96 distribution](https://downloads.sourceforge.net/project/geographiclib/gravity-distrib/egm96.zip) to a separate directory. Set `ModelRadius` and `ModelMass` in the copied `egm96.egm` to the two ICGEM values above. Leave the reference ellipsoid unchanged. Run `Gravity -d <directory> -n egm96 -N 360 -M 360 -G -p 16` on latitude, longitude and ellipsoidal height. Compare its east, north, up output to the corresponding signed components here. This tests numerical agreement for a specified model. Local gravity measurements can differ.

## References and independent checks

- [WGS 84, NGA.STND.0036](https://w3.uch.edu.tw/ccchang50/NGA.STND.0036_1.0.0_WGS84.pdf#page=36), table 3.6 and equations 4-1 and 4-3. [AHRS WGS examples](https://ahrs.readthedocs.io/en/latest/geodesy/wgs84.html) supply independent values at 50° latitude.
- [NGA Earth gravitational models](https://earth-info.nga.mil/?action=wgs84&dir=wgs84) describes the separate EGM96 coefficient and geoid-height products.
- [U.S. Standard Atmosphere, 1976](https://ntrs.nasa.gov/citations/19770009539), part 1, tables 8 and 9. Tests compare the layer boundaries with [NASA/TM-2005-213659](https://ntrs.nasa.gov/citations/20050207438) and interior geometric altitudes with [PDAS table 1](https://www.pdas.com/bigtables.html).
