//--------------------------------------------------------------------------------------------------
//
//	Coordinates: A compile-time c++23 coordinate conversion library based on `units`
//
//--------------------------------------------------------------------------------------------------
//
// The MIT License (MIT)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software
// and associated documentation files (the "Software"), to deal in the Software without
// restriction, including without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or
// substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
// BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
// DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
//--------------------------------------------------------------------------------------------------
//
// Copyright (c) 2016 Nic Holthaus
//
//--------------------------------------------------------------------------------------------------

#ifndef coordinateTest_h__
#define coordinateTest_h__

//------------------------
//	INCLUDES
//------------------------

#include <type_traits>

#include <coordinate.h>
#include <coordinates.h>

using namespace coordinates;
using namespace coordinates::coordinateFrames;
using namespace units;
using namespace units::length;
using namespace units::angle;

namespace
{
	class CoordinateTest : public ::testing::Test
	{
	protected:
		CoordinateTest() {}
		~CoordinateTest() override {}
		void SetUp() override {}
		void TearDown() override {}
	};

	using WgsHoriz = horizontalDatums::WGS84_G1674;
	using Wgs      = datums::WGS84_G1674;
	using EcefCoord = Coordinate<ECEFFrame<WgsHoriz>, CartesianTuple>;
	using GeoCoord  = Coordinate<Geodetic3DFrame<Wgs>, SphericalTuple>;

	// The unified body satisfies the same structural contract the position classes do.
	static_assert(coordinates::traits::is_point<EcefCoord>);
	static_assert(coordinates::traits::is_point<GeoCoord>);

	// C-1a: prove the shared body's storage + point interface directly (no aliases wired yet).
	TEST_F(CoordinateTest, storesAndReturnsTheTuple)
	{
		EcefCoord c(CartesianTuple(1.0_m, 2.0_m, 3.0_m));
		EXPECT_UNITS_EQ(1.0_m, std::get<0>(c.point()));
		EXPECT_UNITS_EQ(2.0_m, std::get<1>(c.point()));
		EXPECT_UNITS_EQ(3.0_m, std::get<2>(c.point()));

		c.setPoint(CartesianTuple(4.0_m, 5.0_m, 6.0_m));
		EXPECT_UNITS_EQ(4.0_m, std::get<0>(c.point()));
		EXPECT_UNITS_EQ(6.0_m, std::get<2>(c.point()));
	}

	// Component constructor forwards into the tuple; heterogeneous frames (geodetic = angle/angle/length) work.
	TEST_F(CoordinateTest, componentConstructor)
	{
		GeoCoord g(10.0_deg, 20.0_deg, 100.0_m);
		EXPECT_UNITS_EQ(10.0_deg, std::get<0>(g.point()));
		EXPECT_UNITS_EQ(20.0_deg, std::get<1>(g.point()));
		EXPECT_UNITS_EQ(100.0_m, std::get<2>(g.point()));
	}

	template<class P, class... Args>
	concept acceptsComponents = requires(P& p, Args... args) { p.setPoint(args...); };

	template<class P, class A>
	concept acceptsLatitude = requires(P& p, A value) { p.setLatitude(value); };

	template<class P, class H>
	concept acceptsAltitude = requires(P& p, H value) { p.setAltitude(value); };

	static_assert(!std::constructible_from<LLA, angles::Longitude, angles::Latitude, meters<>>);
	static_assert(!std::constructible_from<LLA, angles::Azimuth, degrees<>, meters<>>);
	static_assert(!std::constructible_from<LLA, degrees<>, angles::Latitude, meters<>>);
	static_assert(!std::constructible_from<LLA, degrees<>, degrees<>, ranges::Euclidean, years<>>);
	static_assert(!std::constructible_from<LLA, degrees<>, degrees<>, heights::Orthometric>);
	static_assert(!std::constructible_from<AER, angles::Azimuth, angles::Elevation, ranges::Geodesic, LLA>);
	static_assert(!std::constructible_from<AER, degrees<>, degrees<>, meters<>, angles::Longitude, angles::Latitude, meters<>>);
	static_assert(!acceptsComponents<LLA, angles::Longitude, angles::Latitude, meters<>>);
	static_assert(!acceptsComponents<LLA, degrees<>, degrees<>, ranges::Euclidean>);
	static_assert(!acceptsComponents<AER, angles::Latitude, degrees<>, meters<>>);
	static_assert(!acceptsLatitude<LLA, angles::Azimuth>);
	static_assert(!acceptsAltitude<LLA, ranges::Euclidean>);
	static_assert(!acceptsAltitude<LLA, heights::Orthometric>);
	static_assert(!acceptsAltitude<PositionGeodetic<datums::WGS84_G1674_MSL>, heights::Ellipsoidal>);

	static_assert([] {
		LLA p(10_deg, 20_deg, 15_m);
		p.setLatitude({});
		p.setAltitude({});
		p.setPoint(p.latitude(), p.longitude(), p.altitude());
		return p.latitude().value() == 0 && p.longitude().value() == 20 && p.altitude().value() == 0;
	}());

	TEST_F(CoordinateTest, namedComponentsRetainTheirMeaningAcrossStorageUnits)
	{
		const LLA site(30_deg, -45_deg, 100_ft);
		PositionGeodetic<Wgs, radians, feet> stored(site.latitude(), site.longitude(), site.altitude(), 2020_yr);
		const auto [lat, lon, height] = stored.point();
		EXPECT_UNITS_NEAR(30_deg, lat, 1e-12_deg);
		EXPECT_UNITS_NEAR(-45_deg, lon, 1e-12_deg);
		EXPECT_UNITS_NEAR(100_ft, height, 1e-10_ft);
		stored.setPoint(site.latitude(), 0_rad, 50_ft);
		EXPECT_UNITS_EQ(0_deg, stored.longitude());
		EXPECT_UNITS_NEAR(15.24_m, stored.altitude(), 1e-10_m);
		stored.setLatitude(angles::Latitude{15_deg});
		stored.setLongitude(site.longitude());
		stored.setAltitude(site.altitude());
		EXPECT_UNITS_NEAR(15_deg, stored.latitude(), 1e-12_deg);
		EXPECT_UNITS_NEAR(-45_deg, stored.longitude(), 1e-12_deg);
		EXPECT_UNITS_NEAR(30.48_m, stored.altitude(), 1e-10_m);
		EXPECT_UNITS_EQ(2020_yr, stored.date());

		const PositionGeodetic<datums::WGS84_G1674_MSL> msl(site.latitude(), site.longitude(), heights::Orthometric{8_m});
		EXPECT_UNITS_EQ(8_m, msl.altitude());
	}

	TEST_F(CoordinateTest, taggedLookAnglesAndOriginComponents)
	{
		const LLA site(30_deg, -45_deg, 100_ft);
		const AER look(90_deg, 0_deg, 25_m, site);
		PositionAER<Wgs, radians, feet> stored(look.azimuth(), 0_rad, look.range(), site, 2020_yr);
		EXPECT_UNITS_NEAR(90_deg, stored.azimuth(), 1e-12_deg);
		EXPECT_UNITS_NEAR(25_m, stored.range(), 1e-10_m);
		stored.setPoint(look.azimuth(), look.elevation(), look.range());
		stored.setAzimuth(angles::Azimuth{180_deg});
		stored.setElevation(angles::Elevation{10_deg});
		stored.setRange(ranges::Euclidean{30_m});
		const AER copy(stored.azimuth(), stored.elevation(), stored.range(),
		               site.latitude(), site.longitude(), site.altitude(), stored.date());
		EXPECT_UNITS_NEAR(180_deg, copy.azimuth(), 1e-12_deg);
		EXPECT_UNITS_NEAR(10_deg, copy.elevation(), 1e-12_deg);
		EXPECT_UNITS_NEAR(30_m, copy.range(), 1e-10_m);
		EXPECT_EQ(site.point(), copy.origin().point());
		EXPECT_UNITS_EQ(2020_yr, copy.date());
	}

	// The converting constructor runs the frame pipeline: an ECEF coordinate built from a geodetic one must
	// match the legacy PositionECEF-from-LLA truth (WGS84, from the existing positionGeodetic test data).
	TEST_F(CoordinateTest, convertingConstructorMatchesLegacy)
	{
		// LLA (42.459284, -71.268002, 50 m) -> ECEF, MATLAB truth from positionGeodeticTest.
		GeoCoord  lla(42.459284_deg, -71.268002_deg, 50.0_m);
		EcefCoord ecef(lla);
		EXPECT_UNITS_NEAR(1513460.90425574_m, std::get<0>(ecef.point()), 1.0e-6_m);
		EXPECT_UNITS_NEAR(-4463118.57366578_m, std::get<1>(ecef.point()), 1.0e-6_m);
		EXPECT_UNITS_NEAR(4283412.81104103_m, std::get<2>(ecef.point()), 1.0e-6_m);

		// round-trip back to geodetic.
		GeoCoord back(ecef);
		EXPECT_UNITS_NEAR(42.459284_deg, std::get<0>(back.point()), 1.0e-8_deg);
		EXPECT_UNITS_NEAR(-71.268002_deg, std::get<1>(back.point()), 1.0e-8_deg);
		EXPECT_UNITS_NEAR(50.0_m, std::get<2>(back.point()), 1.0e-6_m);
	}

	// A local (origin-carrying) frame converts through the is_local branch. Build an ENU Coordinate with an
	// origin, then a NED Coordinate from it: the NED<->ENU shortcut is a pure axis swap (E,N,U)->(N,E,-U).
	TEST_F(CoordinateTest, localFrameConversionAndFastPath)
	{
		using EnuCoord = Coordinate<ENUFrame<WgsHoriz>, CartesianTuple>;
		using NedCoord = Coordinate<NEDFrame<WgsHoriz>, CartesianTuple>;

		static_assert(coordinates::traits::is_local_frame<ENUFrame<WgsHoriz>>);

		// An ENU point relative to a Boston-ish origin, expressed via a legacy PositionENU with the same origin
		// so both share the identical FrameData.origin (the fast-path precondition).
		LLA origin(42.3601_deg, -71.0589_deg, 0.0_m);
		ENU legacyEnu(100.0_m, 200.0_m, 300.0_m, origin);    // (E,N,U) about origin

		// Build the unified ENU Coordinate from the legacy ENU (adopts its origin), then swap to NED. ENU->ENU
		// is a different C++ type but the same frame, so it round-trips through ECEF (as the legacy code also
		// does -- no ENU->ENU shortcut exists), hence the ~nm float drift, not exact.
		EnuCoord enu(legacyEnu);
		EXPECT_UNITS_NEAR(100.0_m, std::get<0>(enu.point()), 5.0e-6_m);
		EXPECT_UNITS_NEAR(200.0_m, std::get<1>(enu.point()), 5.0e-6_m);
		EXPECT_UNITS_NEAR(300.0_m, std::get<2>(enu.point()), 5.0e-6_m);

		NedCoord ned(enu);    // NED<->ENU fast path: (E,N,U) -> (N,E,-U), exact
		EXPECT_UNITS_NEAR(200.0_m, std::get<0>(ned.point()), 5.0e-6_m);     // N
		EXPECT_UNITS_NEAR(100.0_m, std::get<1>(ned.point()), 5.0e-6_m);     // E
		EXPECT_UNITS_NEAR(-300.0_m, std::get<2>(ned.point()), 5.0e-6_m);    // D = -U

		// And the unified NED Coordinate matches the legacy PositionNED-from-ENU for the same input.
		NED legacyNed(legacyEnu);
		EXPECT_UNITS_NEAR(std::get<0>(legacyNed.point()), std::get<0>(ned.point()), 5.0e-9_m);
		EXPECT_UNITS_NEAR(std::get<2>(legacyNed.point()), std::get<2>(ned.point()), 5.0e-9_m);
	}

	TEST_F(CoordinateTest, zeroOriginIsAnAnchor)
	{
		const LLA zero(0_deg, 0_deg, 0_m);
		const LLA east(0_deg, 90_deg, 0_m);
		const ENU source(0_m, 0_m, 5_m, east, 2012_yr);
		const auto a = ellipsoids::WGS84::a();
		const auto check = [&](const ENU& p)
		{
			EXPECT_EQ(zero.point(), p.frameData().origin);
			EXPECT_UNITS_NEAR(a + 5_m, p.east(), 1.0e-8_m);
			EXPECT_UNITS_NEAR(0_m, p.north(), 1.0e-8_m);
			EXPECT_UNITS_NEAR(-a, p.up(), 1.0e-8_m);
		};

		const ENU pinned(source, zero, 2025_yr);
		check(pinned);
		EXPECT_UNITS_EQ(2025_yr, pinned.date());

		ENU assigned(zero);
		EXPECT_TRUE(assigned.hasOrigin());
		assigned = source;
		check(assigned);
		EXPECT_UNITS_EQ(2012_yr, assigned.date());

		ENU converted;
		converted.setFrameData(FrameData(zero.point(), 2015_yr));
		convert(source, converted);
		check(converted);
		EXPECT_UNITS_EQ(2015_yr, converted.date());

		ENU inherited;
		inherited = NED{};
		EXPECT_FALSE(inherited.hasOrigin());
		inherited = source;
		EXPECT_TRUE(inherited.hasOrigin());
		EXPECT_EQ(east.point(), inherited.frameData().origin);
		EXPECT_EQ(source.point(), inherited.point());
		inherited.setOrigin(zero);
		check(inherited);

		const NED swapped(source, zero);
		EXPECT_UNITS_NEAR(a + 5_m, swapped.east(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(a, swapped.down(), 1.0e-8_m);
	}

	TEST_F(CoordinateTest, toleranceUsesLocalAxesWithoutTranslatingLimits)
	{
		const LLA chicago(41.8781_deg, -87.6298_deg, 180_m);
		const ENU here(chicago);
		const ENU limits(1_m, 2_m, 3_m, chicago);
		EXPECT_TRUE(chicago.isSame(here, 1_m));
		const ENU east(1_m, 0_m, 0_m, chicago);
		const ENU bare(1.1_m, 0.1_m, 0.1_m);
		EXPECT_TRUE(here.isSame(east, bare));
		EXPECT_TRUE(east.isSame(chicago, bare));
		EXPECT_TRUE(chicago.isSame(east, bare));
		EXPECT_FALSE(here.isSame(east, ENU(1.1_m, 0.1_m, 0.1_m, LLA(0_deg, 0_deg, 0_m))));
		EXPECT_TRUE(chicago.isSame(here, limits));
		EXPECT_TRUE(here.isSame(chicago, limits));
		EXPECT_TRUE(here.isSame(NED(2_m, 1_m, -3_m, chicago), limits));
		EXPECT_FALSE(here.isSame(NED(1_m, 2_m, -3_m, chicago), limits));
		EXPECT_FALSE(here.isSame(here, ENU(-1_m, 2_m, 3_m, chicago)));

		const LLA origin(45_deg, 45_deg, 0_m);
		const PositionENU<Wgs, feet> feetLimits(3_ft, 3_ft, 3_ft, origin);
		EXPECT_TRUE(origin.isSame(ENU(0.9_m, 0_m, 0_m, origin), feetLimits));
		EXPECT_FALSE(origin.isSame(ENU(1_m, 0_m, 0_m, origin), feetLimits));
		EXPECT_FALSE(origin.isSame(ENU(LLA(45_deg, 45_deg, 100_m)), feetLimits));
	}

	TEST_F(CoordinateTest, toleranceDoesNotChangeObservationDate)
	{
		using Fixed = Coordinate<ECEFFrame<horizontalDatums::ITRF2008>, CartesianTuple>;
		using Local = PositionENU<datums::NAD83>;
		const PositionGeodetic<datums::NAD83> origin(0_deg, 0_deg, 0_m);
		const Fixed point(CartesianTuple(ellipsoids::GRS80::a() + 12_m, -23_m, 45_m), 2025_yr);
		const Local target(point, origin, 2025_yr);
		const Local limits(1_cm, 1_cm, 1_cm, origin);
		EXPECT_TRUE(point.isSame(target, limits));
		EXPECT_TRUE(target.isSame(point, limits));
	}

	TEST_F(CoordinateTest, angularLimitsWrapLongitudeAndAzimuth)
	{
		const LLA west(45_deg, -179.999_deg, 100_m);
		const LLA east(45_deg, 179.999_deg, 100_m);
		const LLA limits(0.001_deg, 0.002_deg, 0.5_m);
		EXPECT_TRUE(west.isSame(east, limits));
		EXPECT_FALSE(west.isSame(east, LLA(0.001_deg, 0.001_deg, 0.5_m)));
		EXPECT_FALSE(west.isSame(LLA(45_deg, -179.999_deg, 101_m), limits));
		EXPECT_FALSE(west.isSame(LLA(45.002_deg, -179.999_deg, 100_m), limits));

		const AER north(359.9_deg, 10_deg, 100_m, west);
		EXPECT_TRUE(north.isSame(AER(0.1_deg, 10_deg, 100_m, west), AER(0.2_deg, 0_deg, 0_m, west)));
		const AER look(359_deg, 10_deg, 100_m, west);
		const AER bounds(2_deg, 1_deg, 5_m, west);
		EXPECT_TRUE(look.isSame(AER(1_deg, 11_deg, 105_m, west), bounds));
		EXPECT_FALSE(look.isSame(AER(2_deg, 10_deg, 100_m, west), bounds));
		EXPECT_FALSE(look.isSame(AER(0_deg, 12_deg, 100_m, west), bounds));
		EXPECT_FALSE(look.isSame(AER(0_deg, 10_deg, 106_m, west), bounds));
	}

	// The two spherical frames deliberately retain the same storage contract.
	// Their conversion edges must reject each other's named quantities.
	template<class Frame, class A, class B, class R>
	concept packsAxes = requires(A a, B b, R r) { Frame::axes::point(a, b, r); };

	static_assert(std::same_as<LLA::tuple_type, AER::tuple_type>);
	static_assert(packsAxes<Geodetic3DFrame<Wgs>, angles::Latitude, angles::Longitude, heights::Ellipsoidal>);
	static_assert(!packsAxes<Geodetic3DFrame<Wgs>, angles::Longitude, angles::Latitude, heights::Ellipsoidal>);
	static_assert(!packsAxes<Geodetic3DFrame<Wgs>, angles::Latitude, angles::Longitude, heights::Orthometric>);
	static_assert(packsAxes<AERFrame<Wgs>, angles::Azimuth, angles::Elevation, ranges::Euclidean>);
	static_assert(!packsAxes<AERFrame<Wgs>, angles::Azimuth, angles::Elevation, heights::Ellipsoidal>);

	static_assert([] {
		const LLA zero(0_deg, 0_deg, 0_m);
		const ENU source(3_m, 4_m, 12_m, zero, 2024_yr);
		const NED direct = source;
		NED general(zero);
		coordinates::convert(source, general);
		const auto [north, east, down] = direct.point();
		return north == 4_m && east == 3_m && down == -12_m && general.point() == direct.point() &&
		       direct.hasOrigin() && direct.date() == 2024_yr &&
		       coordinates::convert<NEDFrame<Wgs>, ENUFrame<Wgs>>(direct.point(), direct.frameData()) == source.point();
	}());

	static_assert([] {
		using Geo = Geodetic3DFrame<Wgs>;
		const PositionGeodetic<Wgs, radians, feet> source(0_rad, 0_rad, 100_ft);
		const auto base = coordinates::convert<Geo, Geo::base_frame_type>(source.point());
		return std::get<2>(base) == 30.48_m &&
		       coordinates::convert<Geo::base_frame_type, Geo>(base) == base;
	}());

	template<class P>
	constexpr bool axesNear(const P& a, const P& b, auto firstTwo, meters<> third)
	{
		const auto [x, y, z] = a.point();
		const auto [u, v, w] = b.point();
		const auto near = [](auto value, auto expected, auto tol) { return expected - tol <= value && value <= expected + tol; };
		return near(x, u, firstTwo) && near(y, v, firstTwo) && near(z, w, third);
	}

	TEST_F(CoordinateTest, obliqueSiteAndLookAnglesFoldInBothDirections)
	{
		using Site = PositionGeodetic<datums::ITRS2008>;
		constexpr Site site(30_deg, -45_deg, 120_m);
		// GRS80 prime vertical radius a / sqrt(1 - e^2 / 4) at 30 degrees.
		constexpr ITRS reference(3909141.242491836_m, -3909141.242491835_m, 3170433.735292082_m);
		constexpr ITRS earth = site;
		constexpr Site back = reference;
		static_assert(axesNear(earth, reference, 1e-7_m, 1e-7_m));
		static_assert(axesNear(back, site, 1e-10_deg, 1e-7_m));

		// Horizontal 3-4-5 triangle, with a 12 m rise and a 13 m slant range.
		constexpr LLA origin(30_deg, -45_deg, 120_m);
		constexpr NED target(4_m, 3_m, -12_m, origin);
		constexpr AER angles(36.869897645844_deg, 67.380135051960_deg, 13_m, origin);
		constexpr AER look = target;
		constexpr NED local = angles;
		static_assert(axesNear(look, angles, 1e-10_deg, 1e-10_m));
		static_assert(axesNear(local, target, 1e-10_m, 1e-10_m));

		// Squaring either horizontal leg directly would underflow or overflow.
		constexpr AER tiny = NED(3e-200_m, 4e-200_m, 0_m, origin);
		constexpr AER huge = NED(3e200_m, 4e200_m, 0_m, origin);
		static_assert(tiny.range().raw() > 4.999999999999e-200 && tiny.range().raw() < 5.000000000001e-200);
		static_assert(huge.range().raw() > 4.999999999999e200 && huge.range().raw() < 5.000000000001e200);

		volatile double latitude = 30, east = 3;
		const ITRS runtimeEarth = Site(degrees<>(+latitude), -45_deg, 120_m);
		const AER runtimeLook = NED(4_m, meters<>(+east), -12_m, origin);
		EXPECT_TRUE(axesNear(runtimeEarth, earth, 1e-7_m, 1e-7_m));
		EXPECT_TRUE(axesNear(Site(runtimeEarth), back, 1e-10_deg, 1e-7_m));
		EXPECT_TRUE(axesNear(runtimeLook, look, 1e-10_deg, 1e-10_m));
		EXPECT_TRUE(axesNear(NED(runtimeLook), local, 1e-10_m, 1e-10_m));
	}

	TEST_F(CoordinateTest, mountedPointFoldsThroughLocalAxesAndDatedEarthFrames)
	{
		using Datum = datums::ITRS2008;
		using Mount = BodyFrame<NEDFrame<Datum>, Offset<1_m, 2_m, 3_m>>;
		using Local = PositionENU<Datum>;
		using Result = PositionECEF<datums::ITRS2014>;
		constexpr PositionGeodetic<Datum> site(30_deg, -45_deg, 120_m);
		constexpr Local local(3_m, 4_m, 12_m, site, 2020_yr);
		// Project east, north and up onto the three GRS80 Earth axes at the site.
		constexpr ITRS reference(3909149.298067845_m, -3909145.055427157_m, 3170443.199393697_m, 2020_yr);
		constexpr ITRS earth = local;
		constexpr Local back(reference, site, 2020_yr);
		static_assert(axesNear(earth, reference, 1e-7_m, 1e-7_m));
		static_assert(axesNear(back, local, 1e-7_m, 1e-7_m));

		// NED (4, 3, -12) becomes ENU (3, 4, 12). At 2020 the 2008 -> 2014
		// tie adds (-1.6, -1.9, -1.4) mm and scales by -0.28 ppb.
		constexpr Result expected(3909149.295373283_m, -3909145.056232597_m, 3170443.197105973_m);
		constexpr Result folded = PositionXYZ<Mount>(3_m, 1_m, -15_m, site, 2020_yr);
		static_assert(folded.date() == 2020_yr && axesNear(folded, expected, 1e-7_m, 1e-7_m));

		volatile double year = 2020;
		const PositionXYZ<Mount> point(3_m, 1_m, -15_m, site, years<>(+year));
		const Result runtime = point;
		EXPECT_UNITS_EQ(2020_yr, runtime.date());
		EXPECT_TRUE(axesNear(runtime, folded, 1e-7_m, 1e-7_m));
		EXPECT_TRUE(axesNear(Local(ITRS(point), site, 2020_yr), back, 1e-7_m, 1e-7_m));
	}

#if defined(COORDINATES_ENABLE_EGM96) && COORDINATES_ENABLE_EGM96
	TEST_F(CoordinateTest, foldedEarthPointCanFinishWithARuntimeGeoidLookup)
	{
		constexpr ECEF chicago = LLA(41.87917_deg, -87.62917_deg, 100_m, 2020_yr);
		const PositionGeodetic<datums::WGS84_G1674_MSL> msl = chicago;
		EXPECT_UNITS_NEAR(41.87917_deg, msl.latitude(), 1e-10_deg);
		EXPECT_UNITS_NEAR(-87.62917_deg, msl.longitude(), 1e-10_deg);
		EXPECT_UNITS_NEAR(133.94_m, msl.altitude(), 0.01_m);
		EXPECT_UNITS_EQ(2020_yr, msl.date());
	}
#endif

	TEST_F(CoordinateTest, lookAnglesUseTheDestinationOriginOnBothPaths)
	{
		const LLA site(0_deg, 0_deg, 12_m);
		const PositionENU<Wgs, feet> source(3_m, 4_m, 12_m, site);
		using Look = PositionAER<Wgs, radians, feet>;
		const auto check = [&](const LLA& anchor, degrees<> elevation, meters<> range)
		{
			const Look projected(source, anchor);
			Look general(anchor);
			coordinates::convert(source, general);
			const auto [az, el, r] = projected.point();
			static_assert(std::same_as<Look::tuple_type, std::tuple<radians<>, radians<>, feet<>>>);
			EXPECT_UNITS_NEAR(36.869897645844_deg, az, 1e-10_deg);
			EXPECT_UNITS_NEAR(elevation, el, 1e-9_deg);
			EXPECT_UNITS_NEAR(range, r, 1e-8_m);
			EXPECT_EQ(anchor.point(), projected.origin().point());
			EXPECT_EQ(projected.point(), general.point());
			Look copy(anchor);
			copy.setPoint(projected.point());
			EXPECT_UNITS_NEAR(range, copy.range(), 1e-8_m);
		};
		// At 12 m the 3-4-5 horizontal triangle and the 12 m rise give 13 m.
		check(site, 67.38013505196_deg, 13_m);
		// At 24 m the target is level. At the explicit zero origin it is 24 m above.
		check(LLA(0_deg, 0_deg, 24_m), 0_deg, 5_m);
		check(LLA(0_deg, 0_deg, 0_m), 78.23171106798_deg, 24.515301344263_m);
	}

	TEST_F(CoordinateTest, rotatedMountInheritsItsNedOriginAcrossProjection)
	{
		using Mount = BodyFrame<NEDFrame<Wgs>, BodyTransform<4_m, 5_m, 6_m, 90_deg, 0_deg, 0_deg>>;
		Coordinate<Mount, CartesianTuple> point(2_m, 3_m, 6_m);
		const LLA site(0_deg, 90_deg, 0_m);
		point.setFrameData(FrameData(site.point()));

		// Yaw maps (2,3,6) to (-3,2,6) before the offset. NED becomes (1,7,12).
		const ENU local(point, site);
		EXPECT_UNITS_NEAR(7_m, local.east(), 1e-12_m);
		EXPECT_UNITS_NEAR(1_m, local.north(), 1e-12_m);
		EXPECT_UNITS_NEAR(-12_m, local.up(), 1e-12_m);

		// At 90 E the target's ECEF axes are (-7, a - 12, 1). At Greenwich
		// east follows +Y, north follows +Z and up starts at X = a.
		ENU moved(LLA(0_deg, 0_deg, 0_m));
		moved = point;
		EXPECT_UNITS_NEAR(6378125_m, moved.east(), 1e-8_m);
		EXPECT_UNITS_NEAR(1_m, moved.north(), 1e-8_m);
		EXPECT_UNITS_NEAR(-6378144_m, moved.up(), 1e-8_m);
	}

	TEST_F(CoordinateTest, localProjectionPreservesStorageUnits)
	{
		const LLA origin(0_deg, 0_deg, 0_m);
		const PositionNED<Wgs, feet> source(1_ft, 2_ft, 3_ft, origin);
		const PositionENU<Wgs, feet> swapped(source, origin);
		EXPECT_UNITS_NEAR(2_ft, swapped.east(), 1.0e-12_ft);
		EXPECT_UNITS_NEAR(1_ft, swapped.north(), 1.0e-12_ft);
		EXPECT_UNITS_NEAR(-3_ft, swapped.up(), 1.0e-12_ft);

		const PositionENU<Wgs, feet> moved(source, LLA(0_deg, 0_deg, 10_ft));
		EXPECT_UNITS_NEAR(2_ft, moved.east(), 1.0e-8_ft);
		EXPECT_UNITS_NEAR(1_ft, moved.north(), 1.0e-8_ft);
		EXPECT_UNITS_NEAR(-13_ft, moved.up(), 1.0e-8_ft);
	}

	TEST_F(CoordinateTest, bodyFrameInheritsItsParentOrigin)
	{
		using Mount = BodyFrame<ENUFrame<Wgs>, Offset<1_m, 0_m, 0_m>>;
		using Point = Coordinate<Mount, CartesianTuple>;
		Point lhs, rhs;
		lhs.setFrameData(FrameData(LLA(0_deg, 0_deg, 0_m).point()));
		rhs.setFrameData(FrameData(LLA(0_deg, 90_deg, 0_m).point()));
		const auto [east, north, up] = (lhs + rhs).point();
		const auto a = ellipsoids::WGS84::a();
		EXPECT_UNITS_NEAR(a - 1_m, east, 1.0e-8_m);
		EXPECT_UNITS_NEAR(0_m, north, 1.0e-8_m);
		EXPECT_UNITS_NEAR(-a - 1_m, up, 1.0e-8_m);
	}

	TEST_F(CoordinateTest, compoundArithmeticHonorsInheritedOrigins)
	{
		using Mount = BodyFrame<ENU::reference_frame, Offset<0_m, 0_m, 0_m>>;
		using Point = Coordinate<Mount, CartesianTuple>;
		const LLA ground(0_deg, 0_deg, 0_m), tower(0_deg, 0_deg, 10_m);
		const Point a = ENU(0_m, 0_m, 1_m, ground, 2024_yr);
		const Point b = ENU(0_m, 0_m, 2_m, tower, 2024_yr);

		auto difference = a;
		difference -= b;
		EXPECT_UNITS_NEAR(-11_m, difference.point().z(), 1e-8_m);
		EXPECT_EQ((a - b).point(), difference.point());
		EXPECT_EQ(a.frameData(), difference.frameData());

		auto sum = a;
		sum += b;
		EXPECT_UNITS_NEAR(13_m, sum.point().z(), 1e-8_m);
		EXPECT_EQ((a + b).point(), sum.point());
		EXPECT_EQ(a.frameData(), sum.frameData());

		// A second mount also inherits its grandparent's origin. Reverse the operands.
		using Child = Coordinate<BodyFrame<Mount, Offset<0_m, 0_m, 3_m>>, CartesianTuple>;
		const Child low(a), high(b);
		auto reverse = high;
		reverse -= low;
		EXPECT_UNITS_NEAR(11_m, reverse.point().z(), 1e-8_m);
		EXPECT_EQ((high - low).point(), reverse.point());
		EXPECT_EQ(high.frameData(), reverse.frameData());
	}

	TEST_F(CoordinateTest, cartesianArithmeticUsesLeftAxes)
	{
		const LLA origin(41_deg, -88_deg, 15_m);
		const NED ned(1_m, 2_m, 3_m, origin);
		const ENU enu(10_m, 20_m, 30_m, origin);
		EXPECT_EQ((NED(21_m, 12_m, -27_m, origin).point()), (ned + enu).point());
		EXPECT_EQ((NED(-19_m, -8_m, 33_m, origin).point()), (ned - enu).point());
		EXPECT_EQ((ENU(12_m, 21_m, 27_m, origin).point()), (enu + ned).point());
		EXPECT_EQ((ENU(8_m, 19_m, 33_m, origin).point()), (enu - ned).point());
	}

	// The frame_axes-driven AxisAccessors mixin gives each frame its named member accessors with the right
	// (possibly tagged) return type -- ecef.x(), lla.latitude(), aer.azimuth() -- on the ONE Coordinate body.
	TEST_F(CoordinateTest, namedMemberAccessors)
	{
		EcefCoord ecef(CartesianTuple(1.0_m, 2.0_m, 3.0_m));
		static_assert(std::is_same_v<decltype(ecef.x()), meters<double>>);
		EXPECT_UNITS_EQ(1.0_m, ecef.x());
		EXPECT_UNITS_EQ(2.0_m, ecef.y());
		EXPECT_UNITS_EQ(3.0_m, ecef.z());
		ecef.setZ(9.0_m);
		EXPECT_UNITS_EQ(9.0_m, ecef.z());

		GeoCoord lla(40.0_deg, -75.0_deg, 100.0_m);
		static_assert(std::is_same_v<decltype(lla.latitude()), angles::Latitude>);
		static_assert(std::is_same_v<decltype(lla.altitude()), heights::Ellipsoidal>);    // WGS84 is ellipsoid-referenced
		EXPECT_UNITS_EQ(40.0_deg, lla.latitude());
		EXPECT_UNITS_EQ(-75.0_deg, lla.longitude());
		EXPECT_UNITS_EQ(100.0_m, lla.altitude());
		EXPECT_UNITS_NEAR(39.8107_deg, lla.geocentricLatitude(), 1.0e-3_deg);    // geocentric < geodetic

		Coordinate<AERFrame<WgsHoriz>, SphericalTuple> aer(SphericalTuple(30.0_deg, 45.0_deg, 1000.0_m));
		static_assert(std::is_same_v<decltype(aer.azimuth()), angles::Azimuth>);
		static_assert(std::is_same_v<decltype(aer.range()), ranges::Euclidean>);
		EXPECT_UNITS_EQ(30.0_deg, aer.azimuth());
		EXPECT_UNITS_EQ(1000.0_m, aer.range());
	}
}

#endif    // coordinateTest_h__
