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

#include "gtest_units.h"
#include <heightKinds.h>

namespace
{
	using namespace units::literals;

	template<class A, class B, class Tol>
	concept AcceptsTolerance = requires(const A& a, const B& b, const Tol& tol)
	{
		gtest_units::UnitsNearAbs("a", "b", "tol", a, b, tol);
	};

	template<class Tol>
	concept AcceptsRelativeTolerance = requires(const Tol& tol)
	{
		gtest_units::UnitsNearRel("a", "b", "tol", 1_km, 1000_m, tol);
	};

	using Height = coordinates::heights::Ellipsoidal;
	static_assert(AcceptsTolerance<Height, decltype(0_m), decltype(1_mm)>);
	static_assert(!AcceptsTolerance<Height, decltype(0_m), decltype(1_deg)>);
	static_assert(!AcceptsTolerance<Height, decltype(0_deg), decltype(1_mm)>);
	static_assert(!AcceptsTolerance<Height, decltype(0_m), double>);
	static_assert(AcceptsRelativeTolerance<double>);
	static_assert(!AcceptsRelativeTolerance<decltype(1_deg)>);

	TEST(GTestUnitsTest, absoluteTolerance)
	{
		const Height origin(0.0_m);
		EXPECT_UNITS_NEAR(origin, 0.001_m, 1_mm);
		EXPECT_UNITS_NEAR(origin, 0.001_m, 0.001_m);
		EXPECT_UNITS_NEAR(1_mm, origin, 0.001_m);

		EXPECT_FALSE(gtest_units::UnitsNearAbs("a", "b", "tol", origin, 0.002_m, 1_mm));
		EXPECT_FALSE(gtest_units::UnitsNearAbs("a", "b", "tol", origin, 0.002_m, 0.001_m));
	}

	TEST(GTestUnitsTest, relativeTolerance)
	{
		EXPECT_UNITS_REL_NEAR(1.0_km, 1009.0_m, 0.01);
		EXPECT_UNITS_REL_NEAR(1009.0_m, 1.0_km, 0.01);
		EXPECT_FALSE(gtest_units::UnitsNearRel("a", "b", "tol", 1.0_km, 1100.0_m, 0.01));
	}
}
