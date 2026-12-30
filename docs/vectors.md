# Moving displacements to Vector

Use the position’s frame for the new vector. Construct it directly from a legacy displacement to keep its origin and observation date. Existing point subtraction still returns the legacy type.

```cpp
#include <coordinates.h>
using namespace coordinates;
using namespace units::literals;
using EastNorthUp   = Vector<ENU::reference_frame>;
using NorthEastDown = Vector<NED::reference_frame>;
using Earth         = Vector<ECEF::reference_frame>;

const LLA site(42_deg, -71_deg, 23_m, 2024.5_yr);
const ENU start(10_m, 20_m, 30_m, site, site.date());
const ENU end(13_m, 24_m, 42_m, site, site.date());

const EastNorthUp step = end - start;
const auto [east, north, up] = step.vector();  // 3 m, 4 m, 12 m
const NorthEastDown ned = step;                // 4 m, 3 m, -12 m
```

The displacement has length 13 m in either frame. Changing from ENU to NED swaps the two horizontal components and reverses the vertical one. Converting to ECEF rotates the displacement without adding the site’s Earth-centered position. For a sum, first express both operands in the same frame and unit. For example, `step + EastNorthUp(ned)` is twice the original step.

| Existing WGS84 G1674 type | Generic type above | Named axes in storage order |
| --- | --- | --- |
| `VectorENU<D>` or `VecENU` | `EastNorthUp` | `east()`, `north()`, `up()` |
| `VectorNED<D>` or `VecNED` | `NorthEastDown` | `north()`, `east()`, `down()` |
| `VectorECEF<D>` or `VecECEF` | `Earth` | `x()`, `y()`, `z()` |

Here `D` is `datums::WGS84_G1674`, the datum of the short aliases. For another datum, use the corresponding position’s frame, for example `Vector<PositionENU<datums::NAD83>::reference_frame>`. The legacy local vector’s frame tag uses just the horizontal datum. The position’s tag includes its full datum and matches the point offset operators.

## Moving points

For a Cartesian position, add or subtract a displacement in the same frame using `+`, `-`, `+=` or `-=`. Units convert automatically. A velocity is a different quantity and fails to compile. Local positions and displacements must also share the origin, orientation and observation date. A mismatch throws `std::logic_error`. Explicitly pass `site.date()` when constructing local components. Omitting it selects the datum epoch. Converting a displacement from an existing vector carries its frame data on the same horizontal datum.

```cpp
const ENU halfway = start + step / 2; // 11.5 m east, 22 m north, 36 m up

NED local(site, site.date());
local += ned;                      // 4 m north, 3 m east, 12 m down

const ECEF a(6378137_m, 0_m, 0_m, 2024.5_yr);
const ECEF b(6378137.001_m, 3_m, -4_m, 2024.5_yr);
const Earth delta = b - a;
const ECEF moved = a + delta;
```

The moved ECEF point keeps the point’s date. ECEF subtraction carries the left point’s frame data. Align epochs before subtraction. These operations do no motion prediction.

## Storage and component access

Use the same axis names on a position and a vector. Both preserve the chosen storage unit. The legacy `vector()` always returns a `CartesianTuple` in metres. The generic `vector()` returns a `std::tuple` of the storage unit. Use structured bindings for named components, `components()` for a read-only `Vector3`, and `setVector(x, y, z)` to replace all components in frame order.

```cpp
using units::length::feet;
const VectorENU<datums::WGS84_G1674, feet> old(10_ft, 20_ft, 30_ft, site, site.date());
const Vector<ENU::reference_frame, feet<>> imperial = old;
const EastNorthUp metric = old;
const auto eastFeet = imperial.east(); // 10 ft
const auto eastMetres = metric.east(); // 3.048 m
```

Choose the quantity type explicitly to retain the representation, for example `feet<float>`. A component tuple alone carries no origin or date. If an existing local API still needs a legacy vector, copy both the components and frame data.

```cpp
VecENU adapter;
adapter.setVector(CartesianTuple(imperial.vector()));
adapter.setFrameData(imperial.frameData());
```
