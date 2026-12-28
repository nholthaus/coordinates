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
//
// Estimate motion at a site with only one observation. All positions are synthetic.
//
//--------------------------------------------------------------------------------------------------

#include <array>
#include <iomanip>
#include <iostream>

#include "stationMotion.h"

using namespace coordinates;
using namespace units::literals;

int main()
{
	using Station     = PositionECEF<datums::ITRS2014>;
	using Sample      = HorizontalSample<Station>;
	using Millimeters = units::length::millimeters<>;

	// Synthetic ECEF observations. At the last epoch both stations lie on the equator,
	// exactly 5 km from the query by chord distance. Only these two sites have histories.
	constexpr std::array west{Station(6378137_m, -5000.024_m, 12_mm, 2020_yr),
	                          Station(6378137_m, -5000.012_m, 6_mm, 2021_yr),
	                          Station(6378137_m, -5000.000_m, 0_mm, 2022_yr)};
	constexpr std::array east{Station(6378137_m, 4999.960_m, 4_mm, 2020_yr),
	                          Station(6378137_m, 4999.980_m, 2_mm, 2021_yr),
	                          Station(6378137_m, 5000.000_m, 0_mm, 2022_yr)};
	constexpr Station    query(6378137_m, 0_m, 0_m, 2022_yr);

	const auto year    = units::time::julian_years<>(1);
	const auto westFit = fitHorizontalVelocity(west, year);
	const auto eastFit = fitHorizontalVelocity(east, year);
	if (!westFit || !eastFit)
	{
		std::cerr << "Each station needs two valid observations at least one year apart.\n";
		return 1;
	}

	// The threshold exceeds both speeds, so the two equidistant sites have equal weight.
	const std::array              samples{Sample{west.back(), westFit->velocity}, Sample{east.back(), eastFit->velocity}};
	const HorizontalInterpolation options{.scale = 5_km, .radius = 10_km, .threshold = 30_mm / year};
	const auto                    estimate = interpolateHorizontalVelocity(query, samples, options);
	if (!estimate)
	{
		std::cerr << "Could not estimate motion from the nearby stations.\n";
		return 1;
	}

	const auto predicted = propagate(query, estimate->velocity.at(query), 2025_yr);
	// At the query, +Y points east and +Z points north.
	const Millimeters eastShift(predicted.y() - query.y());
	const Millimeters northShift(predicted.z() - query.z());

	std::cout << "Synthetic ITRS2014 observations, 2020-2022\n" << std::fixed << std::setprecision(3);
	const auto printRate = [&year](const char* site, const HorizontalVelocity& v)
	{
		std::cout << site << "   east " << Millimeters(v.east * year).raw() << "   north " << Millimeters(v.north * year).raw() << " mm per Julian year\n";
	};
	printRate("West station", westFit->velocity);
	printRate("East station", eastFit->velocity);
	printRate("Query site  ", estimate->velocity);
	std::cout << "Query displacement from 2022 to 2025   east " << eastShift.raw() << " mm   north " << northShift.raw() << " mm\n";

	// By hand, the mean annual Y and Z changes are (12 + 20)/2 and (-6 - 2)/2 mm.
	// Over three years the slight tilt of each station's east axis changes the answer by less than 0.001 mm.
	if (estimate->count != 2 || predicted.date() != 2025_yr || !(abs(eastShift - 48_mm) < 0.001_mm && abs(northShift + 12_mm) < 0.001_mm))
	{
		std::cerr << "Expected 48 mm east and 12 mm south at the query site in 2025.\n";
		return 1;
	}
	return 0;
}
