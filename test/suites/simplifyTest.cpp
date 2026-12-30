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

#include <gtest/gtest.h>

#include "simplify.h"

inline namespace coordinates
{
	using namespace units::literals;

	TEST(SimplifyTest, keepsCornersInEitherWinding)
	{
		// The middle vertex lies on an edge in plan view. Its height must not affect the choice.
		constexpr CartesianTuple a{0.0_m, 0.0_m, 1.0_m};
		constexpr CartesianTuple b{1.0_m, 0.0_m, 99.0_m};
		constexpr CartesianTuple c{2.0_m, 0.0_m, 3.0_m};
		constexpr CartesianTuple d{0.0_m, 2.0_m, 4.0_m};
		constexpr auto forward = simplify<3>({a, b, c, d});
		constexpr auto reverse = simplify<3>({d, c, b, a});
		EXPECT_EQ(forward, (std::array{a, c, d}));
		EXPECT_EQ(reverse, (std::array{d, c, a}));
	}
}    // namespace coordinates
