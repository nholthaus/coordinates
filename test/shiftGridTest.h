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

#ifndef shiftGridTest_h
#define shiftGridTest_h

#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <stdexcept>

#include <gtest/gtest.h>

#include "gtest_units.h"
#include "shiftGrid.h"

inline namespace coordinates
{
	using namespace units::literals;

	class ShiftGridTest : public ::testing::Test
	{
	protected:
		using Angle = units::angle::degrees<>;
		using Shift = units::angle::arcseconds<>;

		// Deliberately unequal axis spacings and counts. Includes a row^2 column^2 term.
		static constexpr QuadraticGrid grid{40_deg, 230_deg, 0.5_deg, 0.25_deg, 5, 7};
		static constexpr double        polynomial(double row, double col)
		{
			return (row * row + 2 * row + 3) * (col * col - 3 * col + 4);
		}
		static constexpr double sample(std::size_t row, std::size_t col)
		{
			return polynomial(static_cast<double>(row), static_cast<double>(col));
		}
	};

	TEST_F(ShiftGridTest, interpolatesBothAxesAndKeepsAngularUnits)
	{
		static_assert(grid.interpolate(40.75_deg, 230.625_deg, sample) == 22.6875);
		const auto shift = grid.interpolate(40.75_deg, 230.625_deg, [](std::size_t row, std::size_t col) { return Shift(sample(row, col)); });
		static_assert(std::same_as<decltype(shift), const Shift>);
		EXPECT_UNITS_EQ(22.6875_arcsec, shift);

		// The final half cell in each direction must still use the query's actual position.
		EXPECT_DOUBLE_EQ(polynomial(3.875, 0.125), grid.interpolate(41.9375_deg, 230.03125_deg, sample));
		EXPECT_DOUBLE_EQ(polynomial(0.125, 5.875), grid.interpolate(40.0625_deg, 231.46875_deg, sample));
	}

	TEST_F(ShiftGridTest, promotesUnsignedRasterBeforeTakingDifferences)
	{
		constexpr auto raster = [](std::size_t i, std::size_t j)
		{
			return 100u - 10u * i - j;
		};
		static_assert(grid.interpolate(40.75_deg, 230.625_deg, raster) == 82.5);
	}

	TEST_F(ShiftGridTest, includesEveryNodeAndBothEndpointsOfTheSmallestGrid)
	{
		for (std::size_t row = 0; row < 5; ++row)
		{
			for (std::size_t col = 0; col < 7; ++col)
			{
				const Angle latitude(40.0 + 0.5 * static_cast<double>(row));
				const Angle longitude(230.0 + 0.25 * static_cast<double>(col));
				EXPECT_DOUBLE_EQ(sample(row, col), grid.interpolate(latitude, longitude, sample));
			}
		}

		constexpr QuadraticGrid small{-3_deg, -80_deg, 1_deg, 2_deg, 3, 3};
		EXPECT_DOUBLE_EQ(sample(0, 0), small.interpolate(-3_deg, -80_deg, sample));
		EXPECT_DOUBLE_EQ(sample(2, 2), small.interpolate(-1_deg, -76_deg, sample));
		EXPECT_DOUBLE_EQ(polynomial(1.25, 0.5), small.interpolate(-1.75_deg, -79_deg, sample));
	}

	TEST_F(ShiftGridTest, selectsNineNodesInOrderAndRoundsMidpointsNorthAndEast)
	{
		constexpr QuadraticGrid nodes{0_deg, 0_deg, 1_deg, 1_deg, 6, 7};
		const auto              check = [&](Angle latitude, Angle longitude, std::size_t firstRow, std::size_t firstCol)
		{
			std::size_t reads  = 0;
			const auto  result = nodes.interpolate(latitude,
                                                  longitude,
                                                  [&](std::size_t row, std::size_t col)
                                                  {
                                                      EXPECT_EQ(firstRow + reads / 3, row);
                                                      EXPECT_EQ(firstCol + reads % 3, col);
                                                      ++reads;
                                                      return 1.0;
                                                  });
			EXPECT_EQ(9u, reads);
			EXPECT_DOUBLE_EQ(1.0, result);
		};
		check(0_deg, 0_deg, 0, 0);
		check(Angle(std::nextafter(1.5, 0.0)), Angle(std::nextafter(2.5, 0.0)), 0, 1);
		check(1.5_deg, 2.5_deg, 1, 2);
		check(5_deg, 6_deg, 3, 4);
	}

	TEST_F(ShiftGridTest, rejectsInvalidGeometryAndUnrepresentableExtents)
	{
		const Angle inf(std::numeric_limits<double>::infinity());
		const Angle nan(std::numeric_limits<double>::quiet_NaN());
		EXPECT_THROW((void) QuadraticGrid(0_deg, 0_deg, 1_deg, 1_deg, 2, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(0_deg, 0_deg, 1_deg, 1_deg, 3, 0), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(0_deg, 0_deg, 0_deg, 1_deg, 3, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(0_deg, 0_deg, 1_deg, -1_deg, 3, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(nan, 0_deg, 1_deg, 1_deg, 3, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(0_deg, inf, 1_deg, 1_deg, 3, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(0_deg, 0_deg, inf, 1_deg, 3, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(0_deg, 0_deg, 1_deg, nan, 3, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(40_deg, 230_deg, Angle(0x1.8p-48), 1_deg, 5, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(40_deg, 230_deg, 1.0e-20_deg, 1_deg, 3, 3), std::invalid_argument);
		EXPECT_THROW((void) QuadraticGrid(0_deg, 0_deg, 1_deg, 1_deg, (std::numeric_limits<std::size_t>::max)(), 3), std::invalid_argument);
	}

	TEST_F(ShiftGridTest, rejectsOutsideQueriesBeforeSamplingAndDoesNotWrap)
	{
		std::size_t reads = 0;
		const auto  read  = [&](std::size_t, std::size_t)
		{
			++reads;
			return 0.0;
		};
		const Angle nan(std::numeric_limits<double>::quiet_NaN());
		const Angle inf(std::numeric_limits<double>::infinity());
		EXPECT_THROW((void) grid.interpolate(nan, 230_deg, read), std::invalid_argument);
		EXPECT_THROW((void) grid.interpolate(40_deg, inf, read), std::invalid_argument);
		EXPECT_THROW((void) grid.interpolate(Angle(std::nextafter(40.0, 0.0)), 230_deg, read), std::out_of_range);
		EXPECT_THROW((void) grid.interpolate(Angle(std::nextafter(42.0, 43.0)), 230_deg, read), std::out_of_range);
		EXPECT_THROW((void) grid.interpolate(40_deg, -130_deg, read), std::out_of_range);
		EXPECT_THROW((void) grid.interpolate(40_deg, Angle(std::nextafter(231.5, 232.0)), read), std::out_of_range);
		EXPECT_EQ(0u, reads);
	}

	TEST_F(ShiftGridTest, preservesMissingSampleErrors)
	{
		const auto missing = [](std::size_t, std::size_t) -> double
		{
			throw std::domain_error("Unavailable grid node");
		};
		EXPECT_THROW((void) grid.interpolate(41_deg, 231_deg, missing), std::domain_error);
	}
}    // namespace coordinates

#endif    // shiftGridTest_h
