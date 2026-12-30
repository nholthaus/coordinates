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

#ifndef geodesicTest_h
#define geodesicTest_h

//------------------------
//	INCLUDES
//------------------------

#include <cmath>
#include <gtest/gtest.h>

#include "gtest_units.h"
#include "positionGeodetic.h"

inline namespace coordinates
{
	//	----------------------------------------------------------------------------
	//	CLASS		GeodesicTest
	//  ----------------------------------------------------------------------------
	///	@brief		Unit tests for geodesic algorithms (inverse/direct).
	///	@details	Truth data derived from GeographicLib's GeodSolve examples (WGS84 ellipsoid).
	//  ----------------------------------------------------------------------------
	class GeodesicTest : public ::testing::Test
	{
	};

	TEST_F(GeodesicTest, inverse_JFK_to_Singapore_truthData)
	{
		using G = PositionGeodetic<WGS84_G1674>;

		// JFK Airport: 40:38:23N 073:46:44W
		G jfk(40.63972222222222_deg, -73.77888888888889_deg, 0.0_m);

		// Singapore Changi: 01:21:33N 103:59:22E
		G sin(1.3591666666666669_deg, 103.98944444444444_deg, 0.0_m);

		auto result = geodesicInverse(jfk, sin);
		EXPECT_FALSE(result.usedSphericalFallback());

		// GeodSolve -i -: -p 0 output:
		//   003:18:29.9 177:29:09.2 15347628
		EXPECT_UNITS_NEAR(15347628.0_m, result.distance(), 1.0_m);
		EXPECT_UNITS_NEAR(3.308305555555555_deg, result.initialBearing(), 1.0e-4_deg);
		EXPECT_UNITS_NEAR(177.48588888888887_deg, result.finalBearing(), 1.0e-4_deg);
	}

	TEST_F(GeodesicTest, destinationTakesTheRequestedPointType)
	{
		using G = PositionGeodetic<WGS84_G1674>;
		const G start(0_deg, 0_deg, 123_m, 2024.5_yr);
		const auto leg = start.destination(90_deg, 111319.49079327357_m);
		static_assert(std::is_convertible_v<decltype(leg), G>);
		static_assert(!std::is_convertible_v<decltype(leg), angles::Azimuth>);
		static_assert(!std::is_convertible_v<decltype(leg), PositionGeodetic<datums::NAD83>>);
		const G end = leg;
		EXPECT_NEAR(end.longitude().raw(), 1.0, 1e-10);
		EXPECT_NEAR(end.latitude().raw(), 0.0, 1e-10);
		EXPECT_EQ(end.altitude(), start.altitude());
		EXPECT_EQ(end.date(), start.date());
		EXPECT_EQ(end.point(), leg.destination().point());
		G position = start;
		position = position.destination(90_deg, 111319.49079327357_m);
		EXPECT_EQ(position.point(), end.point());
		EXPECT_EQ(position.date(), end.date());
	}

	TEST_F(GeodesicTest, direct_JFK_to_Singapore_roundTrip)
	{
		using G = PositionGeodetic<WGS84_G1674>;

		G jfk(40.63972222222222_deg, -73.77888888888889_deg, 0.0_m);

		// Solve direct using the GeodSolve example values.
		auto direct = geodesicDirect(jfk, 3.308305555555555_deg, 15347628.0_m);

		// Expected destination is Singapore Changi (from the inverse example inputs).
		EXPECT_UNITS_NEAR(1.3591666666666669_deg, direct.destination().latitude(), 5.0e-6_deg);
		EXPECT_UNITS_NEAR(103.98944444444444_deg, direct.destination().longitude(), 5.0e-6_deg);

		// Expected final bearing from GeodSolve output.
		EXPECT_UNITS_NEAR(177.48588888888887_deg, direct.finalBearing(), 1.0e-4_deg);
	}

	TEST_F(GeodesicTest, inverseThroughTheAntipodalRegion)
	{
		static_assert(!GeodesicInverseResult().usedSphericalFallback());
		static_assert(!GeodesicInverseResult(1_m, 90_deg, 90_deg).usedSphericalFallback());
		using G = PositionGeodetic<WGS84_G1674>;
		const G start(0_deg, 0_deg, 0_m);
		const auto coincident = start.inverseTo(start);
		EXPECT_FALSE(coincident.usedSphericalFallback());
		EXPECT_EQ(coincident.distance().raw(), 0);

		// GeographicLib, WGS84. The last two equatorial pairs have multiple shortest paths.
		for (const auto& [longitude, metres] : {std::pair{179_deg, 19926188.85199597},
		                                       std::pair{179.9_deg, 20003008.42150941},
		                                       std::pair{180_deg, 20003931.45862545}})
		{
			const auto leg = start.inverseTo(G(0_deg, longitude, 0_m));
			EXPECT_FALSE(leg.usedSphericalFallback());
			EXPECT_NEAR(leg.distance().raw(), metres, 1e-4);
		}
	}

	TEST_F(GeodesicTest, nearlyAntipodalForwardBearingsAndClosure)
	{
		using G = PositionGeodetic<WGS84_G1674>;
		const G start(0_deg, 0_deg, 0_m);
		const G end(0.5_deg, 179.5_deg, 0_m);
		const auto leg = start.inverseTo(end);
		// GeographicLib 2.1, WGS84. The spherical result misses the distance by 22.5 km.
		ASSERT_FALSE(leg.usedSphericalFallback());
		EXPECT_NEAR(leg.distance().raw(), 19936288.57896531, 1e-4);
		EXPECT_NEAR(leg.initialBearing().raw(), 25.6718728683, 1e-8);
		EXPECT_NEAR(leg.finalBearing().raw(), 154.3270854699, 1e-8);
		EXPECT_EQ(start.geodesicDistanceTo(end), leg.distance());
		EXPECT_EQ(start.bearingTo(end), leg.initialBearing());
		EXPECT_EQ(start.finalBearingTo(end), leg.finalBearing());
		const auto reverse = geodesicInverse(end, start);
		EXPECT_NEAR(reverse.distance().raw(), leg.distance().raw(), 1e-6);
		EXPECT_NEAR(reverse.initialBearing().raw(), 334.3270854699, 1e-8);
		EXPECT_NEAR(reverse.finalBearing().raw(), 205.6718728683, 1e-8);
		const G restored = start.destination(leg.initialBearing(), leg.distance());
		EXPECT_NEAR(0, geodesicDistance(restored, end).raw(), 0.001);

		// A custom body beyond the supported flattening can still require the flagged approximation.
		using Flat = Ellipsoid<6378137.0_m, 2.0>;
		const auto approximate = geodesicInverse<G, WGS84_G1674, Flat>(start, G(0_deg, 179.9_deg, 0_m));
		EXPECT_TRUE(approximate.usedSphericalFallback());
		EXPECT_NEAR(approximate.distance().raw(), 20026376.393709913, 1e-4);
	}
	TEST_F(GeodesicTest, directPreservesZeroDistanceAndEvaluatesAFullCircuit)
	{
		using G = PositionGeodetic<WGS84_G1674>;
		const G start(42_deg, -180_deg, 57_m, 2024.5_yr);
		const auto here = geodesicDirect(start, -45_deg, 0_m);
		EXPECT_EQ(here.destination().point(), start.point());
		EXPECT_EQ(here.destination().frameData(), start.frameData());
		EXPECT_EQ(here.finalBearing().raw(), 315);

		// The initial arc rounds to exactly 2 pi in double precision. A loop
		// sentinel of 2 pi skipped the solve entirely. GeodSolve -p 10, WGS84.
		const auto lap = geodesicDirect(G(1_deg, 0_deg, 0_m), 0_deg, 40007862.917247169_m);
		EXPECT_NEAR(lap.destination().latitude().raw(), 0.999999999966337, 1e-9);
		EXPECT_NEAR(lap.destination().longitude().raw(), 0, 1e-9);
		EXPECT_NEAR(lap.finalBearing().raw(), 0, 1e-9);
	}

	TEST_F(GeodesicTest, directRejectsUnconvergedResult)
	{
		using G = PositionGeodetic<WGS84_G1674>;
		// Deliberately extreme flattening to exercise exhaustion outside Earth datums.
		using Flat = Ellipsoid<6378137.0_m, 2.0>;
		const G start(0_deg, 0_deg, 0_m);
		EXPECT_THROW((void) (geodesicDirect<G, WGS84_G1674, Flat>(start, 0_deg, 1000_m)), std::runtime_error);
	}

	TEST_F(GeodesicTest, nearAntipodalArrivalContinuesForward)
	{
		using G = PositionGeodetic<WGS84_G1674>;
		const G start(0_deg, 0_deg, 0_m);

		// The forward arrival and the departure on the reverse path point in opposite directions.
		// Check the relationship without requiring a particular distance model.
		for (const auto lon : {-179.9_deg, 179.9_deg})
		{
			const G end(0.1_deg, lon, 0_m);
			const auto arrival = finalBearing(start, end);
			const auto reverse = initialBearing(end, start);
			EXPECT_UNITS_NEAR(0_deg, wrap180(arrival - reverse - 180_deg), 1.0e-8_deg);
		}
	}

	TEST_F(GeodesicTest, antipodalDistanceIsFinite)
	{
		using G = PositionGeodetic<WGS84_G1674>;
		// Multiple shortest paths can have the same distance.
		for (const auto lat : {0_deg, 64_deg, 73.6_deg, 87.5_deg, 88.2_deg})
		{
			const auto distance = geodesicDistance(G(lat, 0_deg, 0_m), G(-lat, 180_deg, 0_m));
			EXPECT_TRUE(std::isfinite(distance.raw()));
			EXPECT_NEAR(distance.raw(), 20003931.45862545, 1e-4);
		}
	}

	TEST_F(GeodesicTest, wrapHelpers_basic)
	{
		EXPECT_UNITS_EQ(0.0_deg, wrap360(360.0_deg));
		EXPECT_UNITS_EQ(359.0_deg, wrap360(-1.0_deg));
		EXPECT_UNITS_EQ(-1.0_deg, wrap180(359.0_deg));
		EXPECT_UNITS_EQ(180.0_deg, wrap180(180.0_deg));
	}
}

#endif
