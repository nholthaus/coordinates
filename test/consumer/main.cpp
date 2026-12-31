#include <coordinates.h>
#include <egm96gravity.h>
#if defined(COORDINATES_ENABLE_GEOTIFF) && COORDINATES_ENABLE_GEOTIFF
#include <geotiffterrain.h>
#endif
#include <cmath>

int main()
{
    using namespace coordinates;
    using namespace units::literals;

    // Contours work from an in-memory grid even without terrain file readers.
    const ElevationGrid grid(2, 2, [](int x, int) { return (2 * x - 1) * 1_m; });
    int crossings = 0;
    grid.contours(2_m, [&](const ContourSegment& line) {
        if (line.level == 0_m && line.a.x == 0.5 && line.b.x == 0.5)
            ++crossings;
    });
    if (crossings != 1)
        return 1;

    // Preserve the side of the date line and the meridian near the north pole.
    constexpr ECEF west = LLA(0_deg, -180_deg, 0_m);
    constexpr LLA meridian = west;
    static_assert(west.y() < 0_m && meridian.longitude() < angles::Longitude{-179.999999_deg});
    constexpr ECEF polar = LLA(90_deg, -45_deg, 0_m);
    static_assert(polar.x() > 0_m && polar.y() < 0_m);
    constexpr LLA south = ECEF(0_m, 0_m, -6370000_m);
    static_assert(south.latitude() == angles::Latitude{-90_deg} && south.longitude() == angles::Longitude{0_deg});

    const LLA site(42_deg, -71_deg, 23_m, 2024.5_yr);
    const ECEF ecef = site;
    if (ecef.date() != site.date())
        return 1;

#if defined(COORDINATES_ENABLE_GEOTIFF) && COORDINATES_ENABLE_GEOTIFF
    const geoids::EGM2008 geoid;
    if (geoid.undulation(site.latitude(), site.longitude()) != std::unexpected(TerrainError::ConversionUnavailable))
        return 1;
#endif

    // The displacement keeps the site's axes and epoch across the vector migration.
    const ENU a(10_m, 20_m, 30_m, site, site.date());
    const ENU b(13_m, 24_m, 42_m, site, site.date());
    const Vector<ENU::reference_frame> step = b - a;
    const Vector<NED::reference_frame> ned = step;
    const ENU midpoint = a + step / 2;
    if (ned.north() != 4_m || ned.east() != 3_m || ned.down() != -12_m ||
        midpoint.up() != 36_m || midpoint.date() != site.date())
        return 1;

    // Explicit UT1, the same two-argument conversion as the installed example.
    using Fixed = ECEFFrame<horizontalDatums::WGS84_G1674>;
    using Inertial = ECIFrame<horizontalDatums::WGS84_G1674>;
    constexpr EarthRotation at(6_hr);
    constexpr CartesianTuple equator(6378137_m, 0_m, 0_m);
    constexpr auto inertial = convert<Fixed, Inertial>(equator, at);
    constexpr auto back = convert<Inertial, Fixed>(inertial, at);
    static_assert(back.x() > 6378136.999999_m && back.x() < 6378137.000001_m);
    static_assert(back.y() > -1e-6_m && back.y() < 1e-6_m);

    constexpr Vector<Fixed> radius(6378137_m, 0_m, 0_m);
    constexpr RelativeVelocity<Fixed> parked{};
    constexpr auto moving = parked.relativeTo<Inertial>(radius);
    constexpr auto orbit = moving.expressedIn<Inertial>(at);
    if (orbit.speed() < 465_mps || orbit.speed() > 466_mps)
        return 1;

    Entity<datums::WGS84_G1674> aircraft(ECEF(6378137_m, 0_m, 0_m));
    // The installed headers must carry the observation through both a point and a ray.
    auto& sensor = aircraft.attach(CartesianTuple(5_m, 0_m, 0_m));
    const auto reading = sensor.position(aircraft);
    if (distance(reading, sensor.ray(aircraft).pointAt(2_m)) != 2_m)
        return 1;
    const VelocityVector<NED::reference_frame> velocity(0_mps, 100_mps, 0_mps, site);
    if (site.transportRate(velocity).date() != site.date())
        return 1;
    const auto longLeg = LLA(0_deg, 0_deg, 0_m).inverseTo(LLA(0.5_deg, 179.5_deg, 0_m));
    if (longLeg.usedSphericalFallback() || std::abs(longLeg.distance().raw() - 19936288.57896531) > 0.001)
        return 1;

    const auto linear = 2_mps / 1_s;
    const auto roll = 1_rad / 1_s / 1_s;
    const auto change = aircraft.derivative({linear, {}, {}}, {roll, {}, {}});
    const auto rate = aircraft.worldAngularRate();
    if (change.angularAcceleration.x() != roll || !rate.isNull())
        return 1;

    constexpr LLA start(42_deg, -71_deg, 0_m), end(42_deg, -70_deg, 0_m);
    static_assert(start.normalGravity().value() > 9.8);
    constexpr auto air = standardAtmosphere(heights::Geometric{0_m});
    static_assert(air.pressure.value() == 101325);
    constexpr ECEF origin(6378137_m, 0_m, 0_m);
    constexpr ECEF offset = origin + Vector<Fixed>(0_m, 3_m, 4_m);
    static_assert(offset.y() == 3_m && offset.z() == 4_m);
    const NED local(end, start);
    const ENU eastNorthUp = local;
    const AER look = local;
    if (eastNorthUp.east() != local.east() || look.range().raw() <= 0)
        return 1;
    const LLA next = start.destination(90_deg, 1_km);
    if (next.longitude() <= start.longitude())
        return 1;
    const auto halfway = start.fractionAlongTrack(end, 0.5);
    if (std::abs(halfway.longitude().value() + 70.5) > 1e-8)
        return 1;
    const LLA fix(41.9_deg, -70.5_deg, 0_m);
    const auto [along, across, foot] = fix.projectOntoTrack(start, end);
    const auto bearing = start.bearingTo(end);
    const LLA check = start.destination(bearing, along);
    if (across.raw() <= 0 || check.distance(foot).raw() > 1e-5)
        return 1;

    // At latitude and longitude zero, east is +Y and north is +Z.
    PositionECEF<datums::ITRS2014> station(6378137.0_m, 0.0_m, 0.0_m, 2020.0_yr);
    const auto year = units::time::julian_years<>(1.0);
    const HorizontalVelocity drift{0.020_m / year, -0.010_m / year};
    const auto movement = station.displacement(drift, 2022.0_yr);
    const auto predicted = station.propagated(drift, 2022.0_yr);
    if (station.date() != 2020.0_yr || movement.y() != predicted.y() || movement.z() != predicted.z())
        return 1;
    station.propagate(drift, 2022.0_yr);
    if (station.point() != predicted.point() || station.date() != predicted.date())
        return 1;
    const bool correct = predicted.date() == 2022.0_yr
                      && predicted.x() == 6378137_m
                      && predicted.y() > 39.999999999_mm && predicted.y() < 40.000000001_mm
                      && predicted.z() > -20.000000001_mm && predicted.z() < -19.999999999_mm;
    return correct ? 0 : 1;
}
