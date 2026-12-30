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

#ifndef pointTest_h__
#define pointTest_h__

//------------------------
//	INCLUDES
//------------------------

#include "coordinates.h"

#include <cmath>
#include <stdexcept>
#include <type_traits>

using namespace coordinates;
using namespace units;

namespace
{
	// The fixture for testing class Foo.
	class PointTest : public ::testing::Test {
	protected:
		// You can remove any or all of the following functions if its body
		// is empty.

		PointTest()
		{
			// You can do set-up work for each test here.
			boston_wgs84 = std::make_tuple<double, double, double>(42.354991, -71.065599, 0.0);
			nevada_wgs84 = std::make_tuple<double, double, double>(37.235000, -115.811100, 0.0);
			boston_nad83 = std::make_tuple<double, double, double>(42.354982, -71.065598, 0.0);
			nevada_nad83 = std::make_tuple<double, double, double>(37.234995, -115.811088, 0.0);
		}

		virtual ~PointTest()
		{
			// You can do clean-up work that doesn't throw exceptions here.
		}

		// If the constructor and destructor are not enough for setting up
		// and cleaning up each test, you can define the following methods:

		virtual void SetUp()
		{
			// Code here will be called immediately after the constructor (right
			// before each test).
		}

		virtual void TearDown()
		{
			// Code here will be called immediately after each test (right
			// before the destructor).
		}



		std::tuple<double, double, double> boston_wgs84;
		std::tuple<double, double, double> nevada_wgs84;
		std::tuple<double, double, double> boston_nad83;
		std::tuple<double, double, double> nevada_nad83;

		struct NotAPoint {};


	};

	// A minimal standalone type that satisfies the `is_point` concept structurally -- no base class. This is
	// exactly the point of the concept-only design: anything providing the typedefs + interface is a point.
	struct TestPoint
	{
		TestPoint() {};

		using reference_frame = ENUFrame<horizontalDatums::ITRF2008>;
		using tuple_type      = coordinates::CartesianTuple;
		using frame_data_type = coordinates::FrameData;

		tuple_type point() const { return tuple_type(); }
		void setPoint(const tuple_type&) {}
		void setPoint(tuple_type&&) {}

		frame_data_type frameData() const { return frame_data_type(); }
		void setFrameData(const frame_data_type&) { return; }
		void setFrameData(frame_data_type&&) { return; }
	};

	struct TestSphericalPoint
	{
		TestSphericalPoint() {};

		using reference_frame = Geodetic2DFrame<horizontalDatums::NAD83>;
		using tuple_type      = coordinates::SphericalTuple;
		using frame_data_type = coordinates::FrameData;

		tuple_type point() const { return tuple_type(); }
		void setPoint(const tuple_type&) {}
		void setPoint(tuple_type&&) {}

		frame_data_type frameData() const { return frame_data_type(); }
		void setFrameData(const frame_data_type&) {}
		void setFrameData(frame_data_type&&) {}
	};

	TEST_F(PointTest, is_default_constructible)
	{
		EXPECT_TRUE(std::is_default_constructible_v<double>);
		EXPECT_TRUE(std::is_default_constructible_v<NotAPoint>);
		EXPECT_TRUE(std::is_default_constructible_v<TestPoint>);
	}

	TEST_F(PointTest, has_reference_frame)
	{
		EXPECT_FALSE((coordinates::traits::has_reference_frame<double>));
		EXPECT_FALSE((coordinates::traits::has_reference_frame<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::has_reference_frame<TestPoint>));
	}

	TEST_F(PointTest, has_tuple_type)
	{
		EXPECT_FALSE((coordinates::traits::has_tuple_type<double, coordinates::traits::point_traits>));
		EXPECT_FALSE((coordinates::traits::has_tuple_type<NotAPoint, coordinates::traits::point_traits>));
		EXPECT_TRUE((coordinates::traits::has_tuple_type<TestPoint, coordinates::traits::point_traits>));
	}

	TEST_F(PointTest, has_frame_data_type)
	{
		EXPECT_FALSE((coordinates::traits::has_frame_data_type<double>));
		EXPECT_FALSE((coordinates::traits::has_frame_data_type<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::has_frame_data_type<TestPoint>));
	}

	TEST_F(PointTest, has_point)
	{
		EXPECT_FALSE((coordinates::traits::has_point<double>));
		EXPECT_FALSE((coordinates::traits::has_point<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::has_point<TestPoint>));
	}

	TEST_F(PointTest, has_setPoint)
	{
		EXPECT_FALSE((coordinates::traits::has_setPoint<double>));
		EXPECT_FALSE((coordinates::traits::has_setPoint<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::has_setPoint<TestPoint>));
	}

	TEST_F(PointTest, has_frameData)
	{
		EXPECT_FALSE((coordinates::traits::has_frameData<double>));
		EXPECT_FALSE((coordinates::traits::has_frameData<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::has_frameData<TestPoint>));
	}

	TEST_F(PointTest, has_setFrameData)
	{
		EXPECT_FALSE((coordinates::traits::has_setFrameData<double>));
		EXPECT_FALSE((coordinates::traits::has_setFrameData<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::has_setFrameData<TestPoint>));
	}

	TEST_F(PointTest, is_point)
	{
		EXPECT_FALSE((coordinates::traits::is_point<double>));
		EXPECT_FALSE((coordinates::traits::is_point<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::is_point<TestPoint>));
		EXPECT_TRUE((coordinates::traits::is_point<TestSphericalPoint>));
	}

	TEST_F(PointTest, is_cartesian_point)
	{
		EXPECT_FALSE((coordinates::traits::is_cartesian_point<double>));
		EXPECT_FALSE((coordinates::traits::is_cartesian_point<NotAPoint>));
		EXPECT_TRUE((coordinates::traits::is_cartesian_point<TestPoint>));
		EXPECT_FALSE((coordinates::traits::is_cartesian_point<TestSphericalPoint>));
	}

	TEST_F(PointTest, is_convertible_point)
	{
		EXPECT_FALSE((coordinates::traits::is_convertible_point<double, ECEF>));
		EXPECT_FALSE((coordinates::traits::is_convertible_point<NotAPoint, ECEF>));
		EXPECT_TRUE((coordinates::traits::is_convertible_point<TestPoint, ECEF>));
		EXPECT_TRUE((coordinates::traits::is_convertible_point<ECEF, ECEF>));
	}

	TEST_F(PointTest, equal)
	{
		PositionECEF<NAD83, inches> ecef1(12_in, 24_in, 36_in);
		PositionECEF<NAD83, inches> ecef2(12_in, 24_in, 36_in);
		PositionECEF<NAD83, feet> ecef3(1_ft, 2_ft, 3_ft);
		ECEF ecef4(0_m, 0_m, 0_m);

		EXPECT_TRUE(ecef1 == ecef2);
		EXPECT_TRUE(ecef1 == ecef3);
		EXPECT_FALSE(ecef1 == ecef4);

		PositionGeodetic<NAD83> geo1(1_deg, 2_deg, 36_in);
		PositionGeodetic<NAD83, radians> geo2(1_deg, 2_deg, 36_in);
		PositionGeodetic<NAD83, degrees, feet> geo3(1_deg, 2_deg, 3_ft);
		LLA geo4(0_deg, 0_deg, 0_m);

		EXPECT_TRUE(geo1 == geo2);
		EXPECT_TRUE(geo1 == geo3);
		EXPECT_FALSE(geo1 == geo4);

		PositionENU<NAD83> enu1(0_m, 0_m, 0_m, 42_deg, -71_deg, 0_m);
		PositionENU<NAD83> enu2(0_m, 0_m, 0_m, 42_deg, -71_deg, 0_m);
		PositionENU<NAD83> enu3(1_m, 2_m, 3_m, 42_deg, -71_deg, 0_m);
		PositionENU<NAD83> enu4(0_m, 0_m, 0_m, 34_deg, -118_deg, 0_m);

		EXPECT_TRUE(enu1 == enu2);
		EXPECT_FALSE(enu1 == enu3);
		EXPECT_FALSE(enu1 == enu4);

		ENU enu5(enu1);
		EXPECT_TRUE(enu1 == enu5);
	}

	TEST_F(PointTest, notEqual)
	{
		PositionECEF<NAD83, inches> ecef1(12_in, 24_in, 36_in);
		PositionECEF<NAD83, inches> ecef2(12_in, 24_in, 36_in);
		PositionECEF<NAD83, feet> ecef3(1_ft, 2_ft, 3_ft);
		ECEF ecef4(0_m, 0_m, 0_m);

		EXPECT_FALSE(ecef1 != ecef2);
		EXPECT_FALSE(ecef1 != ecef3);
		EXPECT_TRUE(ecef1 != ecef4);

		PositionGeodetic<NAD83> geo1(1_deg, 2_deg, 36_in);
		PositionGeodetic<NAD83, units::angle::radians> geo2(1_deg, 2_deg, 36_in);
		PositionGeodetic<NAD83, units::angle::degrees, units::length::feet> geo3(1_deg, 2_deg, 3_ft);
		LLA geo4(0_deg, 0_deg, 0_m);

		EXPECT_FALSE(geo1 != geo2);
		EXPECT_FALSE(geo1 != geo3);
		EXPECT_TRUE(geo1 != geo4);

		PositionENU<NAD83> enu1(0_m, 0_m, 0_m, 42_deg, -71_deg, 0_m);
		PositionENU<NAD83> enu2(0_m, 0_m, 0_m, 42_deg, -71_deg, 0_m);
		PositionENU<NAD83> enu3(1_m, 2_m, 3_m, 42_deg, -71_deg, 0_m);
		PositionENU<NAD83> enu4(0_m, 0_m, 0_m, 34_deg, -118_deg, 0_m);

		EXPECT_FALSE(enu1 != enu2);
		EXPECT_TRUE(enu1 != enu3);
		EXPECT_TRUE(enu1 != enu4);

		ENU enu5(enu1);
		EXPECT_FALSE(enu1 != enu5);
	}

	TEST_F(PointTest, commonOriginKeepsLocalAxesAndRequestedDistanceUnit)
	{
		using East = PositionENU<datums::ITRS2008, feet>;
		using North = PositionNED<datums::ITRS2008>;
		const PositionGeodetic<datums::ITRS2008> origin(42_deg, -71_deg, 150_m);
		const East  a(1_ft, 2_ft, 3_ft, origin);
		const North same(2_ft, 1_ft, -3_ft, origin);
		EXPECT_TRUE(a == same);
		EXPECT_FALSE(a != same);
		EXPECT_EQ(coordinates::distanceSquared(a, same), 0_m2);

		// Three feet east and four feet north. The output scale is independent of storage.
		const North b(6_ft, 4_ft, -3_ft, origin);
		const auto length = coordinates::distance<East, North, feet<>>(a, b);
		const auto area = coordinates::distanceSquared<East, North, feet<>>(a, b);
		static_assert(std::same_as<decltype(length), const feet<>>);
		static_assert(std::same_as<decltype(area), const decltype(pow<2>(1_ft))>);
		EXPECT_NEAR(length.raw(), 5.0, 1e-12);
		EXPECT_NEAR(area.raw(), 25.0, 1e-12);
		EXPECT_UNITS_NEAR(1.524_m, coordinates::distance(b, a), 1e-12_m);
	}

	TEST_F(PointTest, productsUseTheSharedCartesianAxes)
	{
		using East = PositionENU<datums::ITRS2008, feet>;
		using North = PositionNED<datums::ITRS2008>;
		const PositionGeodetic<datums::ITRS2008> origin(0_deg, 0_deg, 0_m);
		const East east(1_ft, 0_ft, 0_ft, origin);
		const North north(2_m, 0_m, 0_m, origin);
		const auto product = east.crossProduct(north);
		static_assert(std::same_as<decltype(product), decltype(coordinates::crossProduct(east, north)) const>);
		const auto [x, y, z] = product;
		EXPECT_EQ(0_m2, x);
		EXPECT_EQ(0_m2, y);
		EXPECT_UNITS_NEAR(0.6096_m2, z, 1e-14_m2);
		EXPECT_EQ(0_m2, east.dotProduct(north));
		EXPECT_EQ(product, coordinates::crossProduct(east, north));

		// A shared origin preserves offsets smaller than the spacing of ECEF coordinates.
		const East up(0_ft, 0_ft, 1_ft, origin);
		const North tiny(0_m, 0_m, -1e-10_m, origin);
		const auto area = up.dotProduct(tiny);
		static_assert(std::same_as<decltype(area), const decltype(pow<2>(1_ft))>);
		EXPECT_NEAR(area.raw(), 1e-10 / 0.3048, 1e-24);

		// A geodetic point projects to Cartesian lengths before forming the product.
		const PositionECEF<datums::ITRS2008> axis(0_m, 1_m, 0_m);
		const auto [xx, yy, zz] = origin.crossProduct(axis);
		EXPECT_EQ(0_m2, xx);
		EXPECT_EQ(0_m2, yy);
		EXPECT_EQ(6378137_m2, zz);
	}

	TEST_F(PointTest, dotProductUsesTheLeftOriginAcrossRepresentations)
	{
		const ENU low(0_m, 0_m, 1_m, 0_deg, 0_deg, 0_m, 2024_yr);
		const ENU high(0_m, 0_m, 2_m, 0_deg, 0_deg, 10_m, 2024_yr);
		const ECEF xyz = high;
		const LLA geodetic(0_deg, 0_deg, 12_m, 2024_yr);

		// The right point is 12 m above the left origin, even with matching frame data.
		EXPECT_EQ(12_m2, low.dotProduct(high));
		EXPECT_EQ(12_m2, low.dotProduct(xyz));
		EXPECT_EQ(12_m2, low.dotProduct(geodetic));
		EXPECT_UNITS_NEAR(12_m2, AER(low).dotProduct(xyz), 1e-12_m2);

		// Changing the left origin changes both position vectors.
		EXPECT_EQ(-18_m2, high.dotProduct(low));
		EXPECT_EQ(6378149_m * 6378138_m, xyz.dotProduct(low));
		EXPECT_EQ(6378149_m * 6378138_m, geodetic.dotProduct(low));

		using Mount = BodyFrame<ENU::reference_frame, Offset<0_m, 0_m, 10_m>>;
		const Coordinate<Mount, CartesianTuple> mounted(0_m, 0_m, 2_m, 2024_yr);
		EXPECT_EQ(-18_m2, coordinates::dotProduct(mounted, low));
	}

	TEST_F(PointTest, equalOffsetsAtDifferentOriginsAreDifferentPoints)
	{
		using Local = PositionENU<datums::ITRS2008>;
		const Local low(0_m, 0_m, 0_m, 0_deg, 0_deg, 0_m);
		const Local high(0_m, 0_m, 0_m, 0_deg, 0_deg, 5_m);
		const Local lifted(0_m, 0_m, 5_m, 0_deg, 0_deg, 0_m);
		EXPECT_FALSE(low == high);
		EXPECT_TRUE(low != high);
		EXPECT_EQ(coordinates::distance(low, high), 5_m);
		EXPECT_EQ(high.distanceSquared(low), 25_m2);
		EXPECT_EQ(high.distanceSquared(low), coordinates::distanceSquared(high, low));
		EXPECT_TRUE(lifted == high);
		EXPECT_FALSE(low.isSame(high, 4_m));
		EXPECT_TRUE(low.isSame(high, 5_m));
		const Local east(1_m, 0_m, 0_m, 0_deg, 0_deg, 5_m);
		const auto [x, y, z] = low.crossProduct(east);
		EXPECT_EQ(0_m2, x);
		EXPECT_EQ(0_m2, y);
		EXPECT_EQ(6378137_m2, z);
		EXPECT_FALSE(lifted != high);
		EXPECT_EQ(coordinates::distance(lifted, high), 0_m);
	}

	TEST_F(PointTest, distinctEpochsUseEachPointsOwnFrameTie)
	{
		using Station = PositionECEF<datums::ITRS2014>;
		const Station first(6378137_m, 0_m, 0_m, 2010_yr);
		const Station last(6378137_m, 0_m, 0_m, 2020_yr);
		// Over ten years the ITRF2014 tie to ITRF2008 changes by 0.30 ppb and 1 mm in Z.
		const double expected = std::hypot(6378137.0 * 3e-10, 0.001);
		EXPECT_FALSE(first == last);
		EXPECT_TRUE(first != last);
		EXPECT_NEAR(coordinates::distance(first, last).raw(), expected, 3e-9);
		EXPECT_NEAR(coordinates::distanceSquared(last, first).raw(), expected * expected, 2e-11);

		// North is +Z here. The two points lie 0.5 mm either side of the 2015 origin.
		const PositionENU<datums::ITRS2014> north(0_m, 1_m, 0_m, 0_deg, 0_deg, 0_m, 2015_yr);
		EXPECT_UNITS_NEAR(0.0005_m2, north.dotProduct(first), 1e-12_m2);
		EXPECT_UNITS_NEAR(-0.0005_m2, north.dotProduct(last), 1e-12_m2);
	}

	TEST_F(PointTest, plus)
	{
		PositionECEF<NAD83, inches> ecef1(12_in, 24_in, 36_in);
		PositionECEF<NAD83, inches> ecef2(36_in, 24_in, 12_in);
		PositionECEF<NAD83, feet>	ecef_ft(1_ft, 2_ft, 3_ft);

		EXPECT_EQ(12_in, ecef1.x());
		EXPECT_EQ(24_in, ecef1.y());
		EXPECT_EQ(36_in, ecef1.z());

		EXPECT_EQ(36_in, ecef2.x());
		EXPECT_EQ(24_in, ecef2.y());
		EXPECT_EQ(12_in, ecef2.z());

		EXPECT_EQ(1_ft, ecef_ft.x());
		EXPECT_EQ(2_ft, ecef_ft.y());
		EXPECT_EQ(3_ft, ecef_ft.z());

		// same units
		auto test1 = ecef1 + ecef2;

		EXPECT_EQ(48_in, test1.x());
		EXPECT_EQ(48_in, test1.y());
		EXPECT_EQ(48_in, test1.z());

		EXPECT_EQ(12_in, ecef1.x());
		EXPECT_EQ(24_in, ecef1.y());
		EXPECT_EQ(36_in, ecef1.z());

		EXPECT_EQ(36_in, ecef2.x());
		EXPECT_EQ(24_in, ecef2.y());
		EXPECT_EQ(12_in, ecef2.z());

		// different units
		auto test2 = ecef2 + ecef_ft;

		EXPECT_EQ(48_in, test2.x());
		EXPECT_EQ(48_in, test2.y());
		EXPECT_EQ(48_in, test2.z());

		EXPECT_EQ(36_in, ecef2.x());
		EXPECT_EQ(24_in, ecef2.y());
		EXPECT_EQ(12_in, ecef2.z());

		EXPECT_EQ(1_ft, ecef_ft.x());
		EXPECT_EQ(2_ft, ecef_ft.y());
		EXPECT_EQ(3_ft, ecef_ft.z());

		// different units, reversed
		auto test3 = ecef_ft + ecef2;

		EXPECT_EQ(4_ft, test3.x());
		EXPECT_EQ(4_ft, test3.y());
		EXPECT_EQ(4_ft, test3.z());

		EXPECT_EQ(36_in, ecef2.x());
		EXPECT_EQ(24_in, ecef2.y());
		EXPECT_EQ(12_in, ecef2.z());

		EXPECT_EQ(1_ft, ecef_ft.x());
		EXPECT_EQ(2_ft, ecef_ft.y());
		EXPECT_EQ(3_ft, ecef_ft.z());

		LLA Boston(42_deg, -71_deg, 0_m);
		LLA LA(34_deg, -118_deg, 0_m);
		
		ENU enu1(12_m, 24_m, 36_m, Boston);
		ENU enu2(12_m, 24_m, 36_m, Boston);
		ENU enu3(0_m, 0_m, 0_m, LA);
		ENU enu4(12_m, 24_m, 36_m, LA);

		// same units/origin
		auto test4 = enu1 + enu2;
		EXPECT_EQ(24_m, test4.east());
		EXPECT_EQ(48_m, test4.north());
		EXPECT_EQ(72_m, test4.up());
		EXPECT_TRUE(test4.frameData() == enu1.frameData());

		EXPECT_EQ(12_m, enu1.east());
		EXPECT_EQ(24_m, enu1.north());
		EXPECT_EQ(36_m, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu2.east());
		EXPECT_EQ(24_m, enu2.north());
		EXPECT_EQ(36_m, enu2.up());
		EXPECT_TRUE(enu2.frameData().origin == Boston.point());

		// same units/different origin
		// when dissimilar origins are added, the result is equal to the left-hand side, plus the
		// right-hand side *expressed in the ENU coordinate frame of the left-hand side*. This is *not*
		// equivalent to adding the two points/vectors in ECEF space.
		auto test5 = enu1 + enu3;
		EXPECT_NEAR(-3871232.076971372, test5.east().to<double>(), 5.0e-9);
		EXPECT_NEAR(241254.0467010568, test5.north().to<double>(), 5.0e-9);
		EXPECT_NEAR(-1312751.256969204, test5.up().to<double>(), 5.0e-9);
		EXPECT_TRUE(test5.frameData() == enu1.frameData());

		EXPECT_EQ(12_m, enu1.east());
		EXPECT_EQ(24_m, enu1.north());
		EXPECT_EQ(36_m, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu2.east());
		EXPECT_EQ(24_m, enu2.north());
		EXPECT_EQ(36_m, enu2.up());
		EXPECT_TRUE(enu2.frameData().origin == Boston.point());

		NED ned1(12_m, 24_m, 36_m, Boston);
		NED ned2(12_m, 24_m, 36_m, Boston);
		NED ned3(0_m, 0_m, 0_m, LA);

		// same units/origin
		auto test6 = ned1 + ned2;
		EXPECT_EQ(24_m, test6.north());
		EXPECT_EQ(48_m, test6.east());
		EXPECT_EQ(72_m, test6.down());
		EXPECT_TRUE(test6.frameData() == enu1.frameData());

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, ned2.north());
		EXPECT_EQ(24_m, ned2.east());
		EXPECT_EQ(36_m, ned2.down());
		EXPECT_TRUE(ned2.frameData().origin == Boston.point());

		// same units/different origin
		// when dissimilar origins are added, the result is equal to the left-hand side, plus the
		// right-hand side *expressed in the ENU coordinate frame of the left-hand side*. This is *not*
		// equivalent to adding the two points/vectors in ECEF space.
		auto test7 = ned1 + ned3;
		EXPECT_NEAR(241242.0467010568, test7.north().to<double>(), 5.0e-9);
		EXPECT_NEAR(-3871220.076971372, test7.east().to<double>(), 5.0e-9);
		EXPECT_NEAR(1312823.256969204, test7.down().to<double>(), 5.0e-9);
		EXPECT_TRUE(test7.frameData() == ned1.frameData());

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(0_m, ned3.north());
		EXPECT_EQ(0_m, ned3.east());
		EXPECT_EQ(0_m, ned3.down());
		EXPECT_TRUE(ned3.frameData().origin == LA.point());

		// ENU + NED, same origin
		auto test8 = enu1 + ned1;
		EXPECT_NEAR(36, test8.east().to<double>(), 5.0e-9);
		EXPECT_NEAR(36, test8.north().to<double>(), 5.0e-9);
		EXPECT_NEAR(0, test8.up().to<double>(), 5.0e-9);
		EXPECT_TRUE(test8.frameData() == ned1.frameData());

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu1.east());
		EXPECT_EQ(24_m, enu1.north());
		EXPECT_EQ(36_m, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		// NED + ENU, different origin
		auto test9 = ned1 + enu4;
		EXPECT_NEAR(241258.4253779157, test9.north().to<double>(), 5.0e-9);
		EXPECT_NEAR(-3871223.905272964, test9.east().to<double>(), 5.0e-9);
		EXPECT_NEAR(1312781.626655115, test9.down().to<double>(), 5.0e-9);
		EXPECT_TRUE(test9.frameData() == ned1.frameData());

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu4.east());
		EXPECT_EQ(24_m, enu4.north());
		EXPECT_EQ(36_m, enu4.up());
		EXPECT_TRUE(enu4.frameData().origin == LA.point());

	}

	TEST_F(PointTest, minus)
	{
		PositionECEF<NAD83, inches> zero;
		PositionECEF<NAD83, inches> ecef1(12_in, 24_in, 36_in);
		PositionECEF<NAD83, inches> ecef2(2_in, 4_in, 6_in);
		PositionECEF<NAD83, feet> ecef_ft(1_ft, 2_ft, 3_ft);

		EXPECT_EQ(12_in, ecef1.x());
		EXPECT_EQ(24_in, ecef1.y());
		EXPECT_EQ(36_in, ecef1.z());

		EXPECT_EQ(2_in, ecef2.x());
		EXPECT_EQ(4_in, ecef2.y());
		EXPECT_EQ(6_in, ecef2.z());

		EXPECT_EQ(1_ft, ecef_ft.x());
		EXPECT_EQ(2_ft, ecef_ft.y());
		EXPECT_EQ(3_ft, ecef_ft.z());

		// same units
		auto test1 = ecef1 - ecef2;

		EXPECT_EQ(10_in, test1.x());
		EXPECT_EQ(20_in, test1.y());
		EXPECT_EQ(30_in, test1.z());

		EXPECT_EQ(12_in, ecef1.x());
		EXPECT_EQ(24_in, ecef1.y());
		EXPECT_EQ(36_in, ecef1.z());

		EXPECT_EQ(2_in, ecef2.x());
		EXPECT_EQ(4_in, ecef2.y());
		EXPECT_EQ(6_in, ecef2.z());

		// different units
		auto test2 = ecef1 - ecef_ft;

		EXPECT_TRUE((test2.isSame(zero, inches(1e-14))));

		EXPECT_EQ(12_in, ecef1.x());
		EXPECT_EQ(24_in, ecef1.y());
		EXPECT_EQ(36_in, ecef1.z());

		EXPECT_EQ(1_ft, ecef_ft.x());
		EXPECT_EQ(2_ft, ecef_ft.y());
		EXPECT_EQ(3_ft, ecef_ft.z());

		// different units, reversed
		auto test3 = ecef_ft - ecef1;

		EXPECT_TRUE((test3.isSame(zero, inches(1e-14))));

		EXPECT_EQ(12_in, ecef1.x());
		EXPECT_EQ(24_in, ecef1.y());
		EXPECT_EQ(36_in, ecef1.z());

		EXPECT_EQ(1_ft, ecef_ft.x());
		EXPECT_EQ(2_ft, ecef_ft.y());
		EXPECT_EQ(3_ft, ecef_ft.z());

		LLA Boston(42_deg, -71_deg, 0_m);
		LLA LA(34_deg, -118_deg, 0_m);

		ENU enu1(12_m, 24_m, 36_m, Boston);
		ENU enu2(12_m, 24_m, 36_m, Boston);
		ENU enu3(0_m, 0_m, 0_m, LA);
		ENU enu4(12_m, 24_m, 36_m, LA);

		// same units/origin
		auto test4 = enu1 - enu2;
		EXPECT_EQ(0_m, test4.east());
		EXPECT_EQ(0_m, test4.north());
		EXPECT_EQ(0_m, test4.up());
		EXPECT_TRUE(test4.frameData() == enu1.frameData());

		EXPECT_EQ(12_m, enu1.east());
		EXPECT_EQ(24_m, enu1.north());
		EXPECT_EQ(36_m, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu2.east());
		EXPECT_EQ(24_m, enu2.north());
		EXPECT_EQ(36_m, enu2.up());
		EXPECT_TRUE(enu2.frameData().origin == Boston.point());

		// same units/different origin
		EXPECT_THROW(enu1 - enu3, std::logic_error);

		EXPECT_EQ(12_m, enu1.east());
		EXPECT_EQ(24_m, enu1.north());
		EXPECT_EQ(36_m, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu2.east());
		EXPECT_EQ(24_m, enu2.north());
		EXPECT_EQ(36_m, enu2.up());
		EXPECT_TRUE(enu2.frameData().origin == Boston.point());

		NED ned1(12_m, 24_m, 36_m, Boston);
		NED ned2(12_m, 24_m, 36_m, Boston);
		NED ned3(0_m, 0_m, 0_m, LA);

		// same units/origin
		auto test6 = ned1 - ned2;
		EXPECT_EQ(0_m, test6.north());
		EXPECT_EQ(0_m, test6.east());
		EXPECT_EQ(0_m, test6.down());
		EXPECT_TRUE(test6.frameData() == enu1.frameData());

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, ned2.north());
		EXPECT_EQ(24_m, ned2.east());
		EXPECT_EQ(36_m, ned2.down());
		EXPECT_TRUE(ned2.frameData().origin == Boston.point());

		// same units/different origin
		// when dissimilar origins are added, the result is equal to the left-hand side, plus the
		// right-hand side *expressed in the ENU coordinate frame of the left-hand side*. This is *not*
		// equivalent to adding the two points/vectors in ECEF space.
		EXPECT_THROW(ned1-ned3, std::logic_error);

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(0_m, ned3.north());
		EXPECT_EQ(0_m, ned3.east());
		EXPECT_EQ(0_m, ned3.down());
		EXPECT_TRUE(ned3.frameData().origin == LA.point());

		// ENU - NED, same origin
		auto test8 = enu1 - ned1;
		EXPECT_NEAR(-12, test8.east().to<double>(), 5.0e-9);
		EXPECT_NEAR(12, test8.north().to<double>(), 5.0e-9);
		EXPECT_NEAR(72, test8.up().to<double>(), 5.0e-9);
		EXPECT_TRUE(test8.frameData() == ned1.frameData());

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu1.east());
		EXPECT_EQ(24_m, enu1.north());
		EXPECT_EQ(36_m, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		// NED - ENU, different origin
		auto test9 = ned1 - enu4;
		EXPECT_NEAR(-241234.4253779157, test9.north().to<double>(), 5.0e-9);
		EXPECT_NEAR(3871271.905272964, test9.east().to<double>(), 5.0e-9);
		EXPECT_NEAR(-1312709.626655115, test9.down().to<double>(), 5.0e-9);
		EXPECT_TRUE(test9.frameData() == ned1.frameData());

		EXPECT_EQ(12_m, ned1.north());
		EXPECT_EQ(24_m, ned1.east());
		EXPECT_EQ(36_m, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		EXPECT_EQ(12_m, enu4.east());
		EXPECT_EQ(24_m, enu4.north());
		EXPECT_EQ(36_m, enu4.up());
		EXPECT_TRUE(enu4.frameData().origin == LA.point());
	}

	TEST_F(PointTest, multiply)
	{
		// ECEF
		PositionECEF<NAD83, nautical_miles> ecef1(4_nmi, 4_nmi, 4_nmi);
		EXPECT_EQ(4_nmi, ecef1.x());
		EXPECT_EQ(4_nmi, ecef1.y());
		EXPECT_EQ(4_nmi, ecef1.z());

		// point first
		auto test1 = ecef1 * 4.0;
		EXPECT_EQ(16_nmi, test1.x());
		EXPECT_EQ(16_nmi, test1.y());
		EXPECT_EQ(16_nmi, test1.z());

		// factor first
		auto test2 = 3.0 * ecef1;
		EXPECT_EQ(12_nmi, test2.x());
		EXPECT_EQ(12_nmi, test2.y());
		EXPECT_EQ(12_nmi, test2.z());
		
		// ENU
		LLA Boston(42_deg, -71_deg, 0_m);
		ENU enu1(4_nmi, 4_nmi, 4_nmi, Boston);
		EXPECT_EQ(4_nmi, enu1.east());
		EXPECT_EQ(4_nmi, enu1.north());
		EXPECT_EQ(4_nmi, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		// point first
		auto test3 = enu1 * 4.0;
		EXPECT_EQ(16_nmi, test3.east());
		EXPECT_EQ(16_nmi, test3.north());
		EXPECT_EQ(16_nmi, test3.up());
		EXPECT_TRUE(test3.frameData() == enu1.frameData());

		// factor first
		auto test4 = 3.0 * enu1;
		EXPECT_EQ(12_nmi, test4.east());
		EXPECT_EQ(12_nmi, test4.north());
		EXPECT_EQ(12_nmi, test4.up());
		EXPECT_TRUE(test4.frameData() == enu1.frameData());

		// different origin
		ENU enu2(4_nmi, 4_nmi, 4_nmi, 34_deg, -118_deg, 0_m, 2018_yr);
		auto test5 = 3.0 * enu2;
		EXPECT_EQ(12_nmi, test5.east());
		EXPECT_EQ(12_nmi, test5.north());
		EXPECT_EQ(12_nmi, test5.up());
		EXPECT_TRUE(test5.frameData() == enu2.frameData());

		// NED
		NED ned1(4_nmi, 4_nmi, 4_nmi, Boston);
		EXPECT_EQ(4_nmi, ned1.north());
		EXPECT_EQ(4_nmi, ned1.east());
		EXPECT_EQ(4_nmi, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		// point first
		auto test6 = ned1 * 4.0;
		EXPECT_EQ(16_nmi, test6.north());
		EXPECT_EQ(16_nmi, test6.east());
		EXPECT_EQ(16_nmi, test6.down());
		EXPECT_TRUE(test6.frameData() == ned1.frameData());

		// factor first
		auto test7 = 3.0 * ned1;
		EXPECT_EQ(12_nmi, test7.north());
		EXPECT_EQ(12_nmi, test7.east());
		EXPECT_EQ(12_nmi, test7.down());
		EXPECT_TRUE(test7.frameData() == ned1.frameData());

		// different origin
		NED ned2(4_nmi, 4_nmi, 4_nmi, 34_deg, -118_deg, 0_m, 2018_yr);
		auto test8 = 3.0 * ned2;
		EXPECT_EQ(12_nmi, test8.north());
		EXPECT_EQ(12_nmi, test8.east());
		EXPECT_EQ(12_nmi, test8.down());
		EXPECT_TRUE(test8.frameData() == ned2.frameData());
	}

	TEST_F(PointTest, divide)
	{
		PositionECEF<NAD83, nautical_miles> ecef1(4_nmi, 4_nmi, 4_nmi);
		EXPECT_EQ(4_nmi, ecef1.x());
		EXPECT_EQ(4_nmi, ecef1.y());
		EXPECT_EQ(4_nmi, ecef1.z());

		auto test1 = ecef1 / 2.0;
		EXPECT_EQ(2_nmi, test1.x());
		EXPECT_EQ(2_nmi, test1.y());
		EXPECT_EQ(2_nmi, test1.z());

		// ENU
		LLA Boston(42_deg, -71_deg, 0_m);
		ENU enu1(4_nmi, 4_nmi, 4_nmi, Boston);
		EXPECT_EQ(4_nmi, enu1.east());
		EXPECT_EQ(4_nmi, enu1.north());
		EXPECT_EQ(4_nmi, enu1.up());
		EXPECT_TRUE(enu1.frameData().origin == Boston.point());

		// point first
		auto test3 = enu1 / 2.0;
		EXPECT_EQ(2_nmi, test3.east());
		EXPECT_EQ(2_nmi, test3.north());
		EXPECT_EQ(2_nmi, test3.up());
		EXPECT_TRUE(test3.frameData() == enu1.frameData());

		// different origin
		ENU enu2(4_nmi, 4_nmi, 4_nmi, 34_deg, -118_deg, 0_m, 2018_yr);
		auto test4 = enu2 / 2;
		EXPECT_EQ(2_nmi, test4.east());
		EXPECT_EQ(2_nmi, test4.north());
		EXPECT_EQ(2_nmi, test4.up());
		EXPECT_TRUE(test4.frameData() == enu2.frameData());

		// NED
		NED ned1(4_nmi, 4_nmi, 4_nmi, Boston);
		EXPECT_EQ(4_nmi, ned1.north());
		EXPECT_EQ(4_nmi, ned1.east());
		EXPECT_EQ(4_nmi, ned1.down());
		EXPECT_TRUE(ned1.frameData().origin == Boston.point());

		// point first
		auto test5 = ned1 / 2.0;
		EXPECT_EQ(2_nmi, test5.north());
		EXPECT_EQ(2_nmi, test5.east());
		EXPECT_EQ(2_nmi, test5.down());
		EXPECT_TRUE(test5.frameData() == ned1.frameData());

		// different origin
		NED ned2(4_nmi, 4_nmi, 4_nmi, 34_deg, -118_deg, 0_m, 2018_yr);
		auto test6 = ned2 / 2;
		EXPECT_EQ(2_nmi, test6.north());
		EXPECT_EQ(2_nmi, test6.east());
		EXPECT_EQ(2_nmi, test6.down());
		EXPECT_TRUE(test6.frameData() == ned2.frameData());
	}
}

#endif // pointTest_h__