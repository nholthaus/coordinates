// SPDX-License-Identifier: MIT
#include "navigation.h"
#include "ray.h"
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

	template<class T>
	concept TurnRadius = requires(const Point& p, T r) { turnArc(p, p, p, r); };
	static_assert(TurnRadius<ranges::Euclidean> && TurnRadius<units::length::kilometers<>> && !TurnRadius<ranges::Geodesic> && !TurnRadius<double>);
	template<class T>
	concept Course = requires(const Point& p, T bearing) { intersection(p, bearing, p, bearing); };
	static_assert(Course<angles::Azimuth> && Course<degrees<>> && !Course<angles::Turn> && !Course<double>);

	template<class T>
	concept MemberAlong = requires(const Point& p, T length) { p.pointAlongTrack(p, length); };
	template<class T>
	concept MemberRoute = requires(const Point& p, const T& end) { p.rhumbDistanceTo(end); };
	static_assert(MemberAlong<ranges::Geodesic> && !MemberAlong<ranges::Euclidean>);
	static_assert(MemberRoute<Point> && !MemberRoute<PositionGeodetic<datums::NAD83>>);

	template<class A, class D>
	concept Destination = requires(const Point& p, A azimuth, D distance) { p.destination(azimuth, distance); };
	template<class A, class E>
	concept Look = requires(const Point& p, A azimuth, E elevation) { p.ray(azimuth, elevation); };
	static_assert(Destination<angles::Azimuth, ranges::Geodesic> && !Destination<angles::Azimuth, ranges::Euclidean>);
	static_assert(!Destination<angles::Elevation, meters<>> && !Destination<angles::Azimuth, double>);
	static_assert(Look<angles::Azimuth, angles::Elevation> && !Look<angles::Elevation, angles::Azimuth>);
	static_assert(!Look<angles::Latitude, degrees<>> && !Look<angles::Azimuth, double>);

	TEST(Navigation, reuseGeodesicMeasurementsWithoutStrippingTheirKinds)
	{
		const Point start(42_deg, -71_deg, 23_m, 2024_yr), end(42_deg, -70_deg, 12_m, 2024_yr);
		const auto bearing = start.bearingTo(end);
		const auto length  = start.geodesicDistanceTo(end);
		const Point next   = start.destination(bearing, length);
		EXPECT_NEAR(next.latitude().raw(), 42.0, 1e-9);
		EXPECT_NEAR(next.longitude().raw(), -70.0, 1e-9);
		EXPECT_EQ(next.altitude(), start.altitude());
		EXPECT_EQ(next.date(), start.date());

		const Point plain = start.destination(0_rad, 100_ft);
		const Point north = start.destination(angles::Azimuth(0_deg), 100_ft);
		const Point feet  = start.destination(0_rad, ranges::Geodesic(30.48_m));
		EXPECT_EQ(north, plain);
		EXPECT_EQ(feet, plain);
	}

	TEST(Navigation, reuseLookAnglesOnGeodeticAndEarthFixedSites)
	{
		const Point site(0_deg, 0_deg, 10_m, 2024_yr);
		const PositionECEF<datums::WGS84_G1674> earth = site;
		const PositionAER<datums::WGS84_G1674> look(90_deg, 0_deg, 10_m, site);
		const auto az = look.azimuth();
		const auto el = look.elevation();
		const auto beam = site.ray(az, el);
		const auto tip = beam.pointAt(10_m);
		EXPECT_NEAR(tip.y().raw(), 10.0, 1e-10);
		EXPECT_EQ(tip.date(), site.date());
		for (const auto& other : {earth.ray(az, el), site.ray(az, 0_rad), site.ray(90_deg, el)})
			EXPECT_EQ(other.pointAt(10_m), tip);
	}

	TEST(Navigation, oneProjectionReturnsBothDistancesAndTheFoot)
	{
		const Point start(0_deg, 0_deg, 30_m, 2020_yr), end(0_deg, 2_deg, 50_m, 2020_yr);
		const Point fix(1_deg, 1_deg, 70_m, 2020_yr);
		const auto [along, across, foot] = fix.projectOntoTrack(start, end);
		EXPECT_NEAR(along.raw(), 111319.49079327, 1e-5);
		EXPECT_NEAR(across.raw(), -110574.38855780, 1e-5);
		EXPECT_EQ(along, fix.alongTrackDistance(start, end));
		EXPECT_EQ(across, fix.crossTrackDistance(start, end));
		EXPECT_EQ(foot, start.pointAlongTrack(end, along));
		EXPECT_NEAR(foot.latitude().raw(), 0.0, 1e-10);
		EXPECT_NEAR(foot.longitude().raw(), 1.0, 1e-10);
		EXPECT_EQ(foot.altitude(), start.altitude());
		EXPECT_EQ(foot.date(), start.date());
		EXPECT_THROW((void)fix.projectOntoTrack(start, start), std::domain_error);
	}

	TEST(Navigation, pointMembersKeepTheFreeFunctionContracts)
	{
		const Point start(42_deg, -71_deg, 0_m), end(42_deg, -70_deg, 0_m), fix(41.9_deg, -70.5_deg, 0_m);
		const auto course = start.rhumbBearingTo(end);
		EXPECT_EQ(course, rhumbBearing(start, end));
		EXPECT_EQ(start.rhumbDistanceTo(end), rhumbDistance(start, end));
		EXPECT_EQ(start.rhumbDestination(course, 12_nmi), rhumbDestination(start, course, 12_nmi));
		const auto station = fix.alongTrackDistance(start, end);
		EXPECT_EQ(station, alongTrackDistance(fix, start, end));
		EXPECT_EQ(fix.crossTrackDistance(start, end), crossTrackDistance(fix, start, end));
		EXPECT_EQ(start.pointAlongTrack(end, station), pointAlongTrack(start, end, station));
		EXPECT_EQ(start.fractionAlongTrack(end, 0.5), fractionAlongTrack(start, end, 0.5));
		EXPECT_THROW((void)start.fractionAlongTrack(end, 2.0), std::domain_error);
		EXPECT_EQ(start.intersection(62_deg, end, 310_deg), intersection(start, 62_deg, end, 310_deg));
		EXPECT_EQ(fix.radialIntercept(0_deg, start, end), radialIntercept(fix, 0_deg, start, end));
		const auto arc = start.turnArc(fix, end, 1_km);
		ASSERT_TRUE(arc);
		EXPECT_EQ(arc->entry, turnArc(start, fix, end, 1_km)->entry);
	}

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

	TEST(Navigation, LocalLegAndNorthboundRadial)
	{
		// GeodSolve from the start on 89.665429989009041 degrees to the
		// midpoint, then south to the fix. RhumbSolve due east for 12 nmi.
		const Point start(42_deg, -71_deg, 0_m), end(42_deg, -70_deg, 0_m), fix(41.9_deg, -70.5_deg, 0_m);
		const auto  station = alongTrackDistance(fix, start, end);
		const auto  foot    = pointAlongTrack(start, end, station);
		const auto  hit     = radialIntercept(fix, 0_deg, start, end);
		ASSERT_TRUE(hit);
		EXPECT_NEAR(station.raw(), 41425.145375387, 1e-5);
		EXPECT_NEAR(crossTrackDistance(fix, start, end).raw(), 11228.1799760727, 1e-5);
		EXPECT_NEAR(foot.latitude().raw(), 42.001088908864631, 1e-9);
		EXPECT_NEAR(foot.longitude().raw(), -70.5, 1e-9);
		EXPECT_NEAR(hit->latitude().raw(), 42.001088908864631, 1e-9);
		EXPECT_NEAR(hit->longitude().raw(), -70.5, 1e-9);
		const auto next = rhumbDestination(start, rhumbBearing(start, end), 12_nmi);
		EXPECT_NEAR(next.longitude().raw(), -70.731758651643830, 1e-9);
		EXPECT_TRUE(intersection(start, 62_deg, end, 310_deg));
		EXPECT_TRUE(turnArc(start, fix, end, turnRadius(180_kts, 30_deg)));
	}

	TEST(Navigation, InterpolationRetainsExactEndpoints)
	{
		const Point start(42_deg, -180_deg, 300_m, 2020.0_yr), end(42_deg, -179_deg, 80_m);
		EXPECT_EQ(pointAlongTrack(start, end, 0_m).point(), start.point());
		EXPECT_EQ(fractionAlongTrack(start, end, 0).point(), start.point());
		const auto last = fractionAlongTrack(start, end, 1);
		EXPECT_EQ(last.latitude(), end.latitude());
		EXPECT_EQ(last.longitude(), end.longitude());
		EXPECT_EQ(last.altitude(), start.altitude());
		EXPECT_EQ(last.date(), start.date());
		EXPECT_EQ(fractionAlongTrack(end, start, 1).longitude(), start.longitude());
		EXPECT_EQ(pointAlongTrack(end, start, end.distanceTo(start)).longitude(), start.longitude());
		const Point close(42_deg, -179.99999999_deg, 0_m), same(42_deg, 180_deg, 0_m);
		EXPECT_NEAR(rhumbDistance(start, close).raw(), 0.0008285071, 3e-9);
		EXPECT_NEAR(alongTrackDistance(close, start, close).raw(), 0.0008285071, 1e-7);
		EXPECT_EQ(rhumbDistance(start, same).raw(), 0);
		EXPECT_EQ(rhumbBearing(Point(42_deg, 0_deg, 0_m), start).raw(), 90);
		EXPECT_THROW((void) rhumbBearing(start, same), std::domain_error);
		EXPECT_THROW((void) fractionAlongTrack(start, same, 0), std::domain_error);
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

	TEST(Navigation, IntersectForwardRaysOnTheEllipsoid)
	{
		// Independent GeodSolve runs from (42,170) on 30 and 130 degrees,
		// back along each resulting final bearing. Neither course is cardinal.
		const Point a(42.746965449611061_deg, 170.586249309795136_deg, 17_m, 2020.0_yr);
		const Point b(41.258498424133883_deg, 171.161789505252187_deg, 0_m);
		const auto  crossing = intersection(a, 210.395119209317262_deg, b, 310.771816943853167_deg);
		ASSERT_TRUE(crossing);
		EXPECT_NEAR(crossing->latitude().raw(), 42, 1e-8);
		EXPECT_NEAR(crossing->longitude().raw(), 170, 1e-8);
		EXPECT_EQ(crossing->altitude(), a.altitude());
		EXPECT_EQ(crossing->date(), a.date());
		EXPECT_FALSE(intersection(a, 30.395119209317262_deg, b, 310.771816943853167_deg));
		const Point origin(0_deg, 0_deg, 0_m), north(1_deg, 0_deg, 0_m);
		EXPECT_FALSE(intersection(origin, 0_deg, north, 0_deg));
		EXPECT_FALSE(intersection(origin, 90_deg, north, 90.00000001_deg));
		EXPECT_FALSE(intersection(origin, 0_deg, Point(0_deg, 180_deg, 0_m), 90_deg));
		EXPECT_FALSE(intersection(origin, 0_deg, origin, 180_deg));
		EXPECT_TRUE(intersection(origin, 0_deg, origin, 90_deg));

		// From 65 S, 179 W, GeodSolve along 350 and 240 degrees over
		// 1280 and 2300 km, respectively. Both return rays cross the seam.
		const Point c(-53.633234174189752_deg, 177.660502234335326_deg, 0_m);
		const Point d(-67.325779481069745_deg, 128.766386811311264_deg, 0_m);
		const auto  distant = intersection(c, 172.886379626049671_deg, d, 108.315950256939502_deg);
		ASSERT_TRUE(distant);
		EXPECT_NEAR(distant->latitude().raw(), -65, 1e-8);
		EXPECT_NEAR(distant->longitude().raw(), -179, 1e-8);
	}

	TEST(Navigation, RadialMustMeetTheSegment)
	{
		const Point start(0_deg, 179_deg, 0_m), end(0_deg, -179_deg, 0_m), fix(-1_deg, 180_deg, 0_m);
		const auto  hit = radialIntercept(fix, 0_deg, start, end);
		ASSERT_TRUE(hit);
		EXPECT_NEAR(hit->latitude().raw(), 0, 1e-8);
		EXPECT_NEAR(std::abs(hit->longitude().raw()), 180, 1e-8);
		EXPECT_FALSE(radialIntercept(fix, 180_deg, start, end));
		EXPECT_FALSE(radialIntercept(Point(-1_deg, -178_deg, 0_m), 0_deg, start, end));
		EXPECT_FALSE(radialIntercept(Point(-1_deg, 178_deg, 0_m), 0_deg, start, end));
		EXPECT_FALSE(radialIntercept(fix, 0_deg, start, start));
		EXPECT_TRUE(radialIntercept(Point(-1_deg, 179_deg, 0_m), 0_deg, start, end));
		EXPECT_TRUE(radialIntercept(Point(-1_deg, -179_deg, 0_m), 0_deg, start, end));
	}

	TEST(Navigation, FlyByUsesSignedCourseChangeAndRequiresRoom)
	{
		// Right angle in a local azimuthal equidistant plane. The two tangent
		// points are 1 km from the vertex. GeodSolve at (0,0) gives their fixes
		// and the centre at azimuth 135 degrees and distance sqrt(2) km.
		const Point south(-1_deg, 0_deg, 0_m), fix(0_deg, 0_deg, 0_m), north(1_deg, 0_deg, 0_m);
		const Point east(0_deg, 1_deg, 0_m), west(0_deg, -1_deg, 0_m);
		const auto  right = turnArc(south, fix, east, 1_km);
		ASSERT_TRUE(right);
		EXPECT_NEAR(right->angle.raw(), 90, 1e-10);
		EXPECT_NEAR(right->length.raw(), 1570.7963267948966, 1e-8);
		EXPECT_NEAR(right->entry.latitude().raw(), -0.009043694769750, 1e-10);
		EXPECT_NEAR(right->entry.longitude().raw(), 0, 1e-10);
		EXPECT_NEAR(right->exit.latitude().raw(), 0, 1e-10);
		EXPECT_NEAR(right->exit.longitude().raw(), 0.008983152841195, 1e-10);
		EXPECT_NEAR(right->center.latitude().raw(), -0.009043694732448, 1e-10);
		EXPECT_NEAR(right->center.longitude().raw(), 0.008983152915298, 1e-10);
		const auto left = turnArc(south, fix, west, ranges::Euclidean(1000_m));
		ASSERT_TRUE(left);
		EXPECT_NEAR(left->angle.raw(), -90, 1e-10);
		EXPECT_NEAR(left->center.longitude().raw(), -0.008983152915298, 1e-10);
		EXPECT_FALSE(turnArc(south, fix, east, 120_km));
		EXPECT_FALSE(turnArc(south, fix, south, 1_km));
		EXPECT_FALSE(turnArc(south, fix, north, 1_km));
		EXPECT_THROW((void) turnArc(south, fix, east, 0_m), std::domain_error);
	}

	TEST(Navigation, TurnThroughNorthAtHighLatitude)
	{
		// GeodSolve from the fix along 170 and 20 degrees for 75 and
		// 80 km. The arrival course is 350 degrees at the fix.
		const Point start(72.337756354840025_deg, -178.615579387340944_deg, 0_m);
		const Point fix(73_deg, -179_deg, 43_m, 2020.0_yr);
		const Point end(73.671822162404453_deg, -178.128409804634913_deg, 0_m);
		const auto  arc = turnArc(start, fix, end, 1_km);
		ASSERT_TRUE(arc);
		EXPECT_NEAR(arc->angle.raw(), 30, 1e-8);
		EXPECT_NEAR(arc->length.raw(), 523.5987755982989, 1e-6);
		EXPECT_NEAR(arc->entry.latitude().raw(), 72.997635440233168, 1e-9);
		EXPECT_NEAR(arc->entry.longitude().raw(), -178.998574969844526, 1e-9);
		EXPECT_NEAR(arc->exit.latitude().raw(), 73.002256212183411, 1e-9);
		EXPECT_NEAR(arc->exit.longitude().raw(), -178.997192498453302, 1e-9);
		EXPECT_NEAR(arc->center.latitude().raw(), 72.999189030856428, 1e-9);
		EXPECT_NEAR(arc->center.longitude().raw(), -178.968410676025911, 1e-9);
		EXPECT_EQ(arc->center.date(), fix.date());
		EXPECT_EQ(arc->center.altitude(), fix.altitude());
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
