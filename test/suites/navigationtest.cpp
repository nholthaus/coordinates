// SPDX-License-Identifier: MIT
#include "navigation.h"
#include <gtest/gtest.h>

namespace
{
	using namespace units::literals;
	using Point = PositionGeodetic<datums::WGS84_G1674>;
	template<class T>
	concept Along = requires(const Point& p, T distance) { pointAlongTrack(p, p, distance); };
	static_assert(Along<ranges::Geodesic> && Along<units::length::kilometers<>> && !Along<ranges::Euclidean> && !Along<degrees<>> && !Along<double>);
	template<class T>
	concept SameRoute = requires(const Point& p, const T& end) { rhumbDistance(p, end); };
	static_assert(SameRoute<Point> && !SameRoute<PositionGeodetic<datums::NAD83>>);

	// GeographicLib 2.5, RhumbSolve and GeodSolve -p 10, WGS84.
	const Point jfk(40.63972222222222_deg, -73.77888888888889_deg, 300.0_m, 2020.0_yr);
	const Point changi(1.3591666666666669_deg, 103.98944444444444_deg, 0.0_m);

	TEST(Navigation, RhumbControls)
	{
		EXPECT_NEAR(rhumbDistance(jfk, changi).raw(), 18523563.0423774272, 1e-5);
		EXPECT_NEAR(rhumbBearing(jfk, changi).raw(), 103.582833003410954, 1e-10);
		const auto waypoint = rhumbDestination(jfk, 103.58283333333333_deg, 2000.0_km);
		EXPECT_NEAR(waypoint.latitude().raw(), 36.408423772239978, 1e-10);
		EXPECT_NEAR(waypoint.longitude().raw(), -51.473998971379373, 1e-10);
		EXPECT_EQ(waypoint.date(), jfk.date());
		EXPECT_EQ(waypoint.altitude(), jfk.altitude());

		const Point west(0.0_deg, 179.0_deg, 0.0_m), east(0.0_deg, -179.0_deg, 0.0_m);
		EXPECT_NEAR(rhumbDistance(west, east).raw(), 222638.9815865472, 1e-6);
		EXPECT_NEAR(rhumbBearing(west, east).raw(), 90, 1e-10);
		EXPECT_NEAR(rhumbBearing(east, west).raw(), 270, 1e-10);
		EXPECT_NEAR(rhumbDestination(west, 90_deg, rhumbDistance(west, east)).longitude().raw(), -179, 1e-12);
		EXPECT_NEAR(rhumbDistance(Point(-45_deg, 165_deg, 0_m), Point(38_deg, 165_deg, 0_m)).raw(), 9192442.3971321564, 1e-5);
		EXPECT_NEAR(rhumbDistance(Point(72_deg, 45_deg, 0_m), Point(72_deg, 135_deg, 0_m)).raw(), 3105381.3106498471, 1e-6);
		EXPECT_NEAR(rhumbDistance(Point(50_deg, 10_deg, 0_m), Point(50.0000000001_deg, 45_deg, 0_m)).raw(), 2509351.3765575020, 1e-5);
		EXPECT_NEAR(rhumbDistance(Point(-85_deg, 179_deg, 0_m), Point(85_deg, -179_deg, 0_m)).raw(), 18887314.9208874404, 1e-5);
		EXPECT_NEAR(rhumbDistance(Point(-89.999_deg, 10_deg, 0_m), Point(-89.9991_deg, 30_deg, 0_m)).raw(), 38.6538239992, 1e-6);
		const auto parallel = rhumbDestination(Point(75_deg, 110_deg, 0_m), 90_deg, 2500_km);
		EXPECT_NEAR(parallel.latitude().raw(), 75, 1e-12);
		EXPECT_NEAR(parallel.longitude().raw(), -163.500813180525483, 1e-10);
	}

	TEST(Navigation, GeodesicAndRhumbFollowDifferentPaths)
	{
		const auto mid = fractionAlongTrack(jfk, changi, 0.5);
		EXPECT_NEAR(mid.latitude().raw(), 70.341444255605722, 1e-8);
		EXPECT_NEAR(mid.longitude().raw(), 97.024826294762406, 1e-8);
		EXPECT_EQ(mid.date(), jfk.date());
		EXPECT_EQ(mid.altitude(), jfk.altitude());
		EXPECT_NEAR(crossTrackDistance(mid, jfk, changi).raw(), 0, 1e-4);
		EXPECT_NEAR(alongTrackDistance(mid, jfk, changi).raw(), 15347627.6596356146 / 2, 1e-4);
		const auto p = pointAlongTrack(jfk, changi, units::length::meters<>(15347627.6596356146 / 2));
		EXPECT_NEAR(p.latitude().raw(), 70.341444255605722, 1e-8);
		EXPECT_NEAR(p.longitude().raw(), 97.024826294762406, 1e-8);
	}

	TEST(Navigation, SignedPerpendicularToObliqueLeg)
	{
		// GeodSolve at (42,170) on azimuth 63, stations -230000 and 540000.
		// Right and left offsets from the same foot use 153 and -27 degrees.
		const Point a(41.033740987814198_deg, 167.562808147980263_deg, 0_m);
		const Point b(44.052650101972297_deg, 176.007996041959586_deg, 0_m);
		const Point right(41.719071246360954_deg, 170.190948449555719_deg, 0_m);
		const Point left(42.216488426293651_deg, 169.851546350119918_deg, 0_m);
		EXPECT_NEAR(crossTrackDistance(right, a, b).raw(), 35000, 1e-4);
		EXPECT_NEAR(crossTrackDistance(left, a, b).raw(), -27000, 1e-4);
		EXPECT_NEAR(alongTrackDistance(left, a, b).raw(), 230000, 1e-4);
		EXPECT_NEAR(alongTrackDistance(right, b, a).raw(), 540000, 1e-4);
		EXPECT_NEAR(crossTrackDistance(right, b, a).raw(), -35000, 1e-4);
		const auto foot = pointAlongTrack(a, b, 230_km);
		EXPECT_NEAR(foot.latitude().raw(), 42, 1e-8);
		EXPECT_NEAR(foot.longitude().raw(), 170, 1e-8);
		EXPECT_NEAR(crossTrackDistance(foot, a, b).raw(), 0, 1e-5);
		EXPECT_NEAR(alongTrackDistance(foot, a, b).raw(), 230000, 1e-5);
	}

	TEST(Navigation, SignedExtensionAtDateLine)
	{
		const Point a(0_deg, 179_deg, 0_m), b(0_deg, -179_deg, 0_m);
		const Point before(1_deg, 178_deg, 0_m), beyond(-1_deg, -178_deg, 0_m);
		EXPECT_NEAR(alongTrackDistance(before, a, b).raw(), -111319.4907932736, 1e-5);
		EXPECT_NEAR(alongTrackDistance(beyond, a, b).raw(), 3 * 111319.4907932736, 1e-5);
		EXPECT_NEAR(crossTrackDistance(before, a, b).raw(), -110574.3885577988, 1e-5);
		EXPECT_NEAR(crossTrackDistance(beyond, a, b).raw(), 110574.3885577988, 1e-5);
		EXPECT_NEAR(pointAlongTrack(a, b, units::length::meters<>(-111319.4907932736)).longitude().raw(), 178.0, 1e-9);
	}

	TEST(Navigation, TurnRadiusAndInvalidCases)
	{
		const Point origin(0_deg, 0_deg, 0_m);
		EXPECT_NEAR(turnRadius(100_mps, 45_deg).raw(), 10000 / 9.80665, 1e-9);
		EXPECT_NEAR(turnRadius(100_mps, -45_deg).raw(), 10000 / 9.80665, 1e-9);
		EXPECT_THROW((void) turnRadius(100_mps, 0_deg), std::domain_error);
		EXPECT_THROW((void) turnRadius(100_mps, 90_deg), std::domain_error);
		EXPECT_EQ(rhumbDistance(origin, origin).raw(), 0);
		EXPECT_THROW((void) crossTrackDistance(Point(80_deg, 0_deg, 0_m), origin, Point(0_deg, 5_deg, 0_m)), std::domain_error);
		EXPECT_THROW((void) rhumbBearing(origin, origin), std::domain_error);
		EXPECT_THROW((void) rhumbDestination(origin, 0_deg, 11000_km), std::domain_error);
		EXPECT_THROW((void) rhumbDistance(origin, Point(90_deg, 0_deg, 0_m)), std::domain_error);
		EXPECT_THROW((void) pointAlongTrack(origin, origin, 1_km), std::domain_error);
		EXPECT_THROW((void) pointAlongTrack(origin, Point(0_deg, 179.9_deg, 0_m), 1_km), std::domain_error);
		EXPECT_THROW((void) fractionAlongTrack(jfk, changi, 1.1), std::domain_error);
	}
}    // namespace
