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

#ifndef stationMotionTest_h
#define stationMotionTest_h

#include <array>
#include <cmath>
#include <concepts>
#include <limits>
#include <tuple>

#include <gtest/gtest.h>

#include "gtest_units.h"
#include "stationMotion.h"

inline namespace coordinates
{
	using namespace units::literals;

	class StationMotionTest : public ::testing::Test
	{
	protected:
		using Position = PositionECEF<datums::ITRS2014>;
		using Frame    = Position::reference_frame;
		using Velocity = VelocityVector<Frame>;
		using Rate     = units::velocity::meters_per_second<>;
		using Span     = units::time::julian_years<>;
		using Sample   = HorizontalSample<Position>;

		template<class V, class Epoch, class P = Position>
		static constexpr bool canPropagate = requires(const P& p, P& station, V v, Epoch t) {
			{ propagate(p, v, t) } -> std::same_as<P>;
			{ p.propagated(v, t) } -> std::same_as<P>;
			{ p.displacement(v, t) } -> std::same_as<Vector<typename P::reference_frame, std::tuple_element_t<0, typename P::tuple_type>>>;
			{ station.propagate(v, t) } -> std::same_as<void>;
		};

		template<class V, class Epoch, class P = Position>
		static constexpr bool cannotPropagate = !requires(P p, V v, Epoch t) { propagate(p, v, t); } &&
		                                        !requires(P p, V v, Epoch t) { p.propagated(v, t); } &&
		                                        !requires(P p, V v, Epoch t) { p.displacement(v, t); } &&
		                                        !requires(P p, V v, Epoch t) { p.propagate(v, t); };

		template<class P>
		static constexpr bool canUpdate = requires(P&& p, Velocity v) { static_cast<P&&>(p).propagate(v, 2022_yr); };

		template<class V>
		static constexpr bool canFit = requires(std::array<Position, 2> history, V v) { fitHorizontalVelocity(history, Span(1), v); };

		template<class P>
		static constexpr bool canUseLocalAxes = requires(P p, std::array<P, 2> history, HorizontalVelocity v) {
			v.at(p);
			fitHorizontalVelocity(history, Span(1));
		};

		// At the equator and prime meridian, local east, north and up are +Y, +Z and +X.
		const Position site{6378137_m, 0_m, 0_m, 2020.5_yr};

		static Rate rate(double mmPerFiveYears)
		{
			return Rate(units::length::millimeters<>(mmPerFiveYears) / Span(5));
		}

		const HorizontalInterpolation options{.scale           = 50_km,
		                                      .radius          = 200_km,
		                                      .threshold       = rate(3),
		                                      .minimumDistance = 5_km,
		                                      .priorWeight     = 0.01,
		                                      .iterations      = 5};
	};

	TEST_F(StationMotionTest, requiresSameFrameVelocityAndDecimalEpoch)
	{
		using Other = VelocityVector<PositionECEF<datums::ITRS2000>::reference_frame>;
		using Epoch = units::time::years<>;
		using Bare  = Coordinate<ECEFFrame<horizontalDatums::ITRF2014>, CartesianTuple>;
		static_assert(canUseLocalAxes<Position> && !canUseLocalAxes<Bare>);
		static_assert(canPropagate<Velocity, Epoch> && canFit<Velocity>);
		static_assert(canPropagate<HorizontalVelocity, Epoch>);
		static_assert(canUpdate<Position&> && !canUpdate<const Position&> && !canUpdate<Position>);
		static_assert(cannotPropagate<HorizontalVelocity, Epoch, Bare>);
		static_assert(cannotPropagate<HorizontalVelocity, Span> && cannotPropagate<HorizontalVelocity, double>);
		static_assert(cannotPropagate<Other, Epoch>);
		static_assert(!canFit<Other>);
		using Local = VelocityVector<ENUFrame<datums::ITRS2014>>;
		static_assert(cannotPropagate<Local, Epoch> && !canFit<Local>);
		static_assert(cannotPropagate<Vector<Frame>, Epoch> && !canFit<Vector<Frame>>);
		static_assert(cannotPropagate<Velocity, Span> && cannotPropagate<Velocity, double>);
	}

	TEST_F(StationMotionTest, keepsDisplacementBelowTheResolutionOfThePosition)
	{
		// At Earth radius this motion rounds away when added to X.
		constexpr Position start(6378137_m, 0_m, 0_m, 2020_yr);
		constexpr Velocity drift(1.0e-18_mps, 0_mps, 0_mps);
		constexpr auto     delta = start.displacement(drift, 2021_yr);
		constexpr auto     later = start.propagated(drift, 2021_yr);
		static_assert(delta.x() > 0_m && later.x() == start.x());
		static_assert(delta.date() == 2020_yr && later.date() == 2021_yr);
		static_assert([] {
			Position p(1_m, 0_m, 0_m, 2020_yr);
			p.propagate(Velocity(1_mps, 0_mps, 0_mps), 2021_yr);
			return p.x() == 31557601_m && p.date() == 2021_yr;
		}());
		EXPECT_UNITS_NEAR(3.15576e-11_m, delta.x(), 1.0e-24_m);
	}

	TEST_F(StationMotionTest, propagatesHorizontalVelocityAtTheStartingStation)
	{
		// At 90 degrees east on the equator, east is -X and north is +Z.
		const Position           start(0_m, 6378137_m, 0_m, 2020.5_yr);
		const HorizontalVelocity drift{20_mm / Span(1), -10_mm / Span(1)};
		const auto               later = start.propagated(drift, 2022_yr);
		const auto               delta = start.displacement(drift, 2022_yr);
		EXPECT_EQ(start.frameData(), delta.frameData());
		EXPECT_UNITS_NEAR(-30_mm, delta.x(), 1.0e-12_m);
		EXPECT_UNITS_NEAR(0_mm, delta.y(), 1.0e-12_m);
		EXPECT_UNITS_NEAR(-15_mm, delta.z(), 1.0e-12_m);
		EXPECT_UNITS_NEAR(-30_mm, later.x(), 1.0e-12_m);
		EXPECT_UNITS_EQ(start.y(), later.y());
		EXPECT_UNITS_NEAR(-15_mm, later.z(), 1.0e-12_m);
		EXPECT_UNITS_EQ(2022_yr, later.date());
		EXPECT_EQ(propagate(start, drift.at(start), 2022_yr).point(), later.point());
		EXPECT_EQ(start.point(), propagate(start, HorizontalVelocity{}, 2022_yr).point());
		EXPECT_THROW((void)propagate(Position{}, drift, 2022_yr), std::invalid_argument);

		auto station = start;
		station.propagate(drift, 2022_yr);
		EXPECT_EQ(later.point(), station.point());
		EXPECT_EQ(later.frameData(), station.frameData());
	}

	TEST_F(StationMotionTest, invalidLocalAxesLeaveTheStationUnchanged)
	{
		Position                 centre(0_m, 0_m, 0_m, 2020_yr);
		const Position           before = centre;
		const HorizontalVelocity drift{1_mps, 2_mps};
		EXPECT_THROW((void)centre.displacement(drift, 2022_yr), std::invalid_argument);
		EXPECT_THROW((void)centre.propagated(drift, 2022_yr), std::invalid_argument);
		EXPECT_THROW(centre.propagate(drift, 2022_yr), std::invalid_argument);
		EXPECT_EQ(before.point(), centre.point());
		EXPECT_EQ(before.frameData(), centre.frameData());
	}

	TEST_F(StationMotionTest, propagatesOverJulianYearsAndRetainsFrameData)
	{
		Position  start  = site;
		FrameData data   = start.frameData();
		data.orientation = OrientationTuple(3_deg, 2_deg, 1_deg);
		start.setFrameData(data);

		const Velocity v(0_mps, 1.0e-9_mps, -2.0e-9_mps);
		const auto     same = propagate(start, v, start.date());
		EXPECT_EQ(start.point(), same.point());
		EXPECT_EQ(data, same.frameData());

		// 1.5 Julian years are 47,336,400 seconds.
		const auto later = start.propagated(v, 2022_yr);
		EXPECT_EQ(site.point(), start.point());
		EXPECT_EQ(data, start.frameData());
		EXPECT_EQ(data, start.displacement(v, 2022_yr).frameData());
		EXPECT_EQ(later.point(), propagate(start, v, 2022_yr).point());
		data.date        = 2022_yr;
		EXPECT_EQ(data, later.frameData());
		EXPECT_UNITS_NEAR(47.3364_mm, later.y(), 1.0e-12_m);
		EXPECT_UNITS_NEAR(-94.6728_mm, later.z(), 1.0e-12_m);
		EXPECT_UNITS_EQ(2020.5_yr, start.date());
		start.propagate(v, 2022_yr);
		EXPECT_EQ(later.point(), start.point());
		EXPECT_EQ(data, start.frameData());
		EXPECT_TRUE(start.displacement(v, 2022_yr).isNull());
		start.propagate(v, 2022_yr);
		EXPECT_EQ(later.point(), start.point());
		EXPECT_EQ(data, start.frameData());
	}

	TEST_F(StationMotionTest, propagatesBackwardsInTheOriginalLengthUnit)
	{
		using FeetPosition        = PositionECEF<datums::ITRS2014, units::length::feet>;
		using MetersPerJulianYear = decltype(1_m / Span(1));
		const FeetPosition                       start(20925646_ft, 1_ft, -2_ft, 2020.25_yr);
		const Vector<Frame, MetersPerJulianYear> v(0.3048_m / Span(1), 0.6096_m / Span(1), -0.9144_m / Span(1));
		const auto                               earlier = start.propagated(v, 2018.75_yr);
		const auto                               delta   = start.displacement(v, 2018.75_yr);
		static_assert(std::same_as<decltype(delta), const Vector<Frame, units::length::feet<>>>);
		EXPECT_EQ(start.frameData(), delta.frameData());
		EXPECT_UNITS_NEAR(-1.5_ft, delta.x(), 1.0e-12_ft);
		EXPECT_UNITS_NEAR(-3_ft, delta.y(), 1.0e-12_ft);
		EXPECT_UNITS_NEAR(4.5_ft, delta.z(), 1.0e-12_ft);
		static_assert(std::same_as<decltype(earlier), const FeetPosition>);
		EXPECT_UNITS_EQ(2018.75_yr, earlier.date());
		EXPECT_UNITS_NEAR(20925644.5_ft, earlier.x(), 1.0e-8_ft);
		EXPECT_UNITS_NEAR(-2_ft, earlier.y(), 1.0e-12_ft);
		EXPECT_UNITS_NEAR(2.5_ft, earlier.z(), 1.0e-12_ft);
	}

	TEST_F(StationMotionTest, rotatesHorizontalComponentsWithoutChangingUp)
	{
		const Position p(PositionGeodetic<datums::ITRS2014>(45_deg, 90_deg, 100_m, 2023.5_yr));
		const auto     correction = HorizontalVelocity{3_mps, 4_mps}.at(p);
		static_assert(std::same_as<decltype(correction), const Velocity>);
		EXPECT_UNITS_EQ(p.date(), correction.date());

		// East is -X. North is (-Y + Z)/sqrt(2) and up is (Y + Z)/sqrt(2).
		const Velocity baseline(0_mps, 2_mps, 2_mps);
		const auto [x, y, z] = (baseline + correction).vector();
		EXPECT_NEAR(-3.0, x.raw(), 1e-12);
		EXPECT_NEAR(2.0 - std::sqrt(8.0), y.raw(), 1e-11);
		EXPECT_NEAR(2.0 + std::sqrt(8.0), z.raw(), 1e-11);
		EXPECT_NEAR(4.0, (y + z).raw(), 1e-11);
	}

	TEST_F(StationMotionTest, localAxesUseTheLastStationsDatumHeightAndDate)
	{
		using FeetPosition = PositionECEF<datums::ITRS2014, units::length::feet>;
		const PositionGeodetic<datums::ITRS2014> origin(45_deg, 90_deg, 123.5_m, 2024.25_yr);
		const FeetPosition anchor(origin);
		const auto axes = motion_detail::localAxes(anchor);
		const auto [latitude, longitude, height] = axes.origin;
		EXPECT_UNITS_NEAR(45_deg, latitude, 1e-10_deg);
		EXPECT_UNITS_NEAR(90_deg, longitude, 1e-10_deg);
		EXPECT_UNITS_NEAR(123.5_m, height, 1e-7_m);
		EXPECT_EQ(axes.date, origin.date());

		// At 90 degrees east, decreasing ECEF X by a foot is a foot east.
		const FeetPosition first(anchor.x() + 1_ft, anchor.y(), anchor.z(), 2022.25_yr);
		const auto fit = fitHorizontalVelocity(std::array{first, anchor}, Span(2));
		ASSERT_TRUE(fit);
		EXPECT_UNITS_NEAR(0.3048_m, fit->velocity.east * Span(2), 1e-12_m);
		EXPECT_UNITS_NEAR(0_m, fit->velocity.north * Span(2), 1e-12_m);
	}

	TEST_F(StationMotionTest, fitsLongPairsAndMeasuresHorizontalScatter)
	{
		// Four pairs span at least 3.5 years. Their two middle east slopes are 10/7 and 2 mm/year.
		// Vertical excursions must not enter either the trend or the scatter at the last position.
		const std::array history{Position(6378136_m, -23_mm, 15.25_mm, 2015_yr),
		                         Position(6378138_m, -18_mm, 16.75_mm, 2016_yr),
		                         Position(6378134_m, -12_mm, 8.25_mm, 2017_yr),
		                         Position(6378139_m, -11_mm, 8_mm, 2018.5_yr),
		                         site};
		const Velocity   baseline(0_mps, rate(10), rate(-7.5));
		const auto       fit = fitHorizontalVelocity(history, Span(3.5), baseline);
		ASSERT_TRUE(fit);
		EXPECT_NEAR(12.0 / 7, units::length::millimeters<>(fit->velocity.east * Span(1)).raw(), 1e-10);
		EXPECT_NEAR(-82.0 / 77, units::length::millimeters<>(fit->velocity.north * Span(1)).raw(), 1e-10);
		EXPECT_UNITS_NEAR(2.864953903695228_mm, fit->scatter, 1.0e-12_m);

		const auto full = fitHorizontalVelocity(history, Span(3.5));
		ASSERT_TRUE(full);
		EXPECT_UNITS_NEAR(fit->velocity.east + rate(10), full->velocity.east, 1.0e-20_mps);
		EXPECT_UNITS_NEAR(fit->velocity.north + rate(-7.5), full->velocity.north, 1.0e-20_mps);
		EXPECT_UNITS_NEAR(fit->scatter, full->scatter, 1.0e-12_m);
	}

	TEST_F(StationMotionTest, includesTheExactDecimalSpan)
	{
		const std::array history{Position(6378137_m, -1_mm, 0_m, 2020.0_yr), Position(6378137_m, 0_m, 0_m, 2020.1_yr)};
		const auto       fit = fitHorizontalVelocity(history, Span(0.1));
		ASSERT_TRUE(fit);
		EXPECT_UNITS_NEAR(10_mm, fit->velocity.east * Span(1), 1.0e-12_m);
		EXPECT_FALSE(fitHorizontalVelocity(history, Span(0.100001)));
	}

	TEST_F(StationMotionTest, rejectsInsufficientUnorderedOrNonfiniteHistory)
	{
		const double     nan = std::numeric_limits<double>::quiet_NaN();
		const Position   first(6378137_m, -3_mm, 4_mm, 2017_yr);
		const std::array pair{first, site};
		EXPECT_TRUE(fitHorizontalVelocity(pair, Span(3.5)));
		EXPECT_FALSE(fitHorizontalVelocity(pair, Span(3.501)));
		EXPECT_FALSE(fitHorizontalVelocity(pair, Span(0)));
		EXPECT_FALSE(fitHorizontalVelocity(pair, Span(nan)));
		EXPECT_FALSE(fitHorizontalVelocity(std::array{site}, Span(1)));
		EXPECT_FALSE(fitHorizontalVelocity(std::array{first, first, site}, Span(1)));
		EXPECT_FALSE(fitHorizontalVelocity(std::array{site, first}, Span(1)));
		const Position bad(units::length::meters<>(nan), 1_m, 0_m, 2018_yr);
		EXPECT_FALSE(fitHorizontalVelocity(std::array{first, bad, site}, Span(1)));
		EXPECT_FALSE(fitHorizontalVelocity(pair, Span(1), Velocity(0_mps, Rate(nan), 0_mps)));
	}

	TEST_F(StationMotionTest, reweightsBothComponentsTogetherFromTheOriginalWeights)
	{
		// At one scale length each original weight is (8/9)/4 = 2/9. A single small
		// sample retains 200/209 of its velocity after the zero-velocity prior.
		const Sample a{Position(6428137_m, 0_m, 0_m), {rate(2), rate(-1)}, 8.0 / 9};
		const Sample b{Position(6328137_m, 0_m, 0_m), {rate(8), rate(6)}, 8.0 / 9};
		const auto   single = interpolateHorizontalVelocity(site, std::array{a}, options);
		ASSERT_TRUE(single);
		EXPECT_UNITS_NEAR(rate(400.0 / 209), single->velocity.east, 1.0e-22_mps);
		EXPECT_UNITS_NEAR(rate(-200.0 / 209), single->velocity.north, 1.0e-22_mps);

		// Signed displacements in millimetres after five passes, starting from zero.
		const auto both = interpolateHorizontalVelocity(site, std::array{a, b}, options);
		ASSERT_TRUE(both);
		EXPECT_EQ(2u, both->count);
		EXPECT_UNITS_NEAR(3.799705980203245_mm, both->velocity.east * Span(5), 1.0e-12_m);
		EXPECT_UNITS_NEAR(1.198720515106539_mm, both->velocity.north * Span(5), 1.0e-12_m);
	}

	TEST_F(StationMotionTest, excludesInnerBoundaryIncludesOuterBoundaryAndSkipsZeroWeights)
	{
		const HorizontalVelocity v{rate(2), rate(-1)};
		const Sample             inner{Position(6383137_m, 0_m, 0_m), v};
		const Sample             edge{Position(6578137_m, 0_m, 0_m), v, 8.0 / 9};
		const Sample             beyond{Position(6578137.001_m, 0_m, 0_m), v};
		const Sample             zero{Position(6378137_m, 20000_m, 0_m), v, 0.0};
		EXPECT_FALSE(interpolateHorizontalVelocity(site, std::array{inner, beyond, zero}, options));
		const auto est = interpolateHorizontalVelocity(site, std::array{inner, edge, beyond, zero}, options);
		ASSERT_TRUE(est);
		EXPECT_EQ(1u, est->count);
		EXPECT_UNITS_NEAR(rate(0.470449867685975), est->velocity.east, 1.0e-22_mps);
		EXPECT_UNITS_NEAR(rate(-0.235224933842987), est->velocity.north, 1.0e-22_mps);

		auto local = options;
		local.minimumDistance.reset();
		EXPECT_TRUE(interpolateHorizontalVelocity(site, std::array{Sample{site, v}}, local));
	}

	TEST_F(StationMotionTest, transfersLocalComponentsUsingChordDistance)
	{
		// The equatorial chord at 90 degrees spans sqrt(2) scale lengths. Only the arc
		// exceeds the radius. The spatial weight 1/9 and prior 1/100 give a factor 100/109.
		const Sample                  sample{Position(0_m, 6378137_m, 0_m), {3_mps, -4_mps}};
		const HorizontalInterpolation field{.scale = 6378137_m, .radius = 9500_km, .threshold = 6_mps, .priorWeight = 0.01};
		const auto                    estimate = interpolateHorizontalVelocity(site, std::array{sample}, field);
		ASSERT_TRUE(estimate);
		EXPECT_NEAR(300.0 / 109, estimate->velocity.east.raw(), 1e-12);
		EXPECT_NEAR(-400.0 / 109, estimate->velocity.north.raw(), 1e-12);
	}

	TEST_F(StationMotionTest, rejectsInvalidInterpolationInputs)
	{
		const double   nan = std::numeric_limits<double>::quiet_NaN();
		const Position p(6428137_m, 0_m, 0_m);
		const Sample   valid{p, {rate(2), rate(-1)}};
		const Sample   negative{p, {rate(1), rate(1)}, -1.0};
		const Sample   invalid{p, {Rate(nan), rate(1)}};
		EXPECT_FALSE(interpolateHorizontalVelocity(site, std::array{valid, negative}, options));
		EXPECT_FALSE(interpolateHorizontalVelocity(site, std::array{valid, invalid}, options));
		const std::array samples{valid};
		auto             config = options;
		config.iterations       = 0;
		EXPECT_FALSE(interpolateHorizontalVelocity(site, samples, config));
		config       = options;
		config.scale = 0_m;
		EXPECT_FALSE(interpolateHorizontalVelocity(site, samples, config));
		config           = options;
		config.threshold = Rate(nan);
		EXPECT_FALSE(interpolateHorizontalVelocity(site, samples, config));
		config             = options;
		config.priorWeight = -1.0;
		EXPECT_FALSE(interpolateHorizontalVelocity(site, samples, config));
	}
}    // namespace coordinates

#endif    // stationMotionTest_h
