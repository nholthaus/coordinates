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

#ifndef motionPredictionTest_h
#define motionPredictionTest_h

#include <chrono>
#include <concepts>
#include <limits>
#include <stdexcept>

#include <gtest/gtest.h>

#include "gtest_units.h"
#include "motionPrediction.h"

inline namespace coordinates
{
	using namespace units::literals;

	class MotionPredictionTest : public ::testing::Test
	{
	protected:
		using Position = PositionECEF<datums::ITRS2014>;
		using Frame    = Position::reference_frame;
		using Velocity = VelocityVector<Frame>;
		using Epoch    = units::time::years<>;
		using Date     = std::chrono::year_month_day;

		// Save both model inputs alongside the velocity so the caller can inspect the actual query.
		template<class V>
		struct ConstantField
		{
			using datum_type = datums::ITRS2014;
			struct Estimate
			{
				V        velocity;
				Position site;
				Epoch    target;
			};

			V        rate{};
			Estimate operator()(const Position& site, Epoch target) const
			{
				return {rate, site, target};
			}
		};

		using Model = ConstantField<Velocity>;

		template<class P, class M = Model, class Start = Epoch, class End = Start>
		static constexpr bool canPredict = requires(P p, Start start, End finish, const M& model) { predictMotion(p, start, finish, model); };

		const Position origin{6378137_m, 0_m, 0_m, 2010_yr};
	};

	TEST_F(MotionPredictionTest, requiresGlobalPositionMatchingVelocityAndConsistentDates)
	{
		using Other = VelocityVector<PositionECEF<datums::ITRS2000>::reference_frame>;
		using Local = VelocityVector<ENUFrame<datums::ITRS2014>>;
		using Bare  = Coordinate<ECEFFrame<horizontalDatums::ITRF2014>, CartesianTuple>;
		static_assert(canPredict<Position> && canPredict<PositionGeodetic<datums::ITRS2014>, Model, Date>);
		static_assert(!canPredict<PositionENU<datums::ITRS2014>> && !canPredict<Bare>);
		static_assert(!canPredict<Position, ConstantField<Other>> && !canPredict<Position, ConstantField<Local>>);
		static_assert(!canPredict<Position, ConstantField<Vector<Frame>>>);
		static_assert(!canPredict<Position, Model, Epoch, Date> && !canPredict<Position, Model, Date, Epoch>);
		static_assert(!canPredict<Position, Model, units::time::julian_years<>> && !canPredict<Position, Model, double>);
	}

	TEST_F(MotionPredictionTest, usesExplicitEpochsAndReturnsModelDiagnostics)
	{
		const Model model{Velocity(1.0e-9_mps, -2.0e-9_mps, 3.0e-9_mps)};
		const auto  result = predictMotion(origin, 2020.25_yr, 2021.75_yr, model);
		static_assert(std::same_as<decltype(result.position), Position>);
		static_assert(std::same_as<decltype(result.estimate), Model::Estimate>);
		static_assert(std::same_as<decltype(result.east), units::length::meters<>>);
		EXPECT_UNITS_EQ(2010_yr, origin.date());
		EXPECT_UNITS_EQ(2020.25_yr, result.estimate.site.date());
		EXPECT_UNITS_EQ(2021.75_yr, result.estimate.target);
		EXPECT_UNITS_EQ(2021.75_yr, result.position.date());
		EXPECT_EQ(model.rate.vector(), result.estimate.velocity.vector());

		// 1.5 Julian years = 47,336,400 s. At this site east, north, up are +Y, +Z, +X.
		EXPECT_UNITS_NEAR(-94.6728_mm, result.east, 1.0e-12_m);
		EXPECT_UNITS_NEAR(142.0092_mm, result.north, 1.0e-12_m);
		EXPECT_UNITS_NEAR(47.3364_mm, result.up, 1.0e-12_m);
		EXPECT_UNITS_NEAR(6378137.0473364_m, result.position.x(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(-94.6728_mm, result.position.y(), 1.0e-12_m);
		EXPECT_UNITS_NEAR(142.0092_mm, result.position.z(), 1.0e-12_m);
	}

	TEST_F(MotionPredictionTest, equalEpochsKeepComponentsAndRelabelTheObservation)
	{
		const PositionGeodetic<datums::GDA2020> site(-35_deg, 149_deg, 567.89_m, 2011_yr);
		const auto                              same = predictMotion(site, 2024_yr, 2024_yr, Model{Velocity(1_mps, 2_mps, 3_mps)});
		EXPECT_EQ(site.point(), same.position.point());
		EXPECT_UNITS_EQ(2024_yr, same.position.date());
		EXPECT_UNITS_EQ(2024_yr, same.estimate.site.date());
		EXPECT_UNITS_EQ(0_m, same.east);
		EXPECT_UNITS_EQ(0_m, same.north);
		EXPECT_UNITS_EQ(0_m, same.up);
	}

	TEST_F(MotionPredictionTest, reversesInStartingAxesAndPreservesGeodeticStorage)
	{
		using Geodetic = PositionGeodetic<datums::ITRS2014, units::angle::radians, units::length::feet>;
		const Geodetic site(0_deg, 90_deg, 10_ft);
		EXPECT_UNITS_NEAR(0_deg, std::get<0>(site.point()), 1.0e-12_deg);
		EXPECT_UNITS_NEAR(90_deg, std::get<1>(site.point()), 1.0e-12_deg);
		const Position initial(site);
		EXPECT_UNITS_NEAR(0_m, initial.x(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(6378137_m + 10_ft, initial.y(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(0_m, initial.z(), 1.0e-8_m);
		const auto     year = units::time::julian_years<>(1);
		const Model    model{Velocity(100_ft / year, 0.5_ft / year, -5_ft / year)};
		const auto     result = predictMotion(site, 2022_yr, 2020_yr, model);
		static_assert(std::same_as<decltype(result.position), Geodetic>);
		EXPECT_UNITS_NEAR(0_m, result.estimate.site.x(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(6378137_m + 10_ft, result.estimate.site.y(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(0_m, result.estimate.site.z(), 1.0e-8_m);
		EXPECT_UNITS_EQ(2020_yr, result.position.date());

		// At 90 degrees east on the equator, the starting axes are -X, +Z, +Y.
		// The change in ellipsoid height includes curvature over the 200 ft eastward step.
		EXPECT_UNITS_NEAR(200_ft, result.east, 1.0e-8_m);
		EXPECT_UNITS_NEAR(10_ft, result.north, 1.0e-8_m);
		EXPECT_UNITS_NEAR(-1_ft, result.up, 1.0e-8_m);
		const Position finalPoint(result.position);
		EXPECT_UNITS_NEAR(-200_ft, finalPoint.x(), 1.0e-7_m);
		EXPECT_UNITS_NEAR(6378137_m + 9_ft, finalPoint.y(), 1.0e-7_m);
		EXPECT_UNITS_NEAR(10_ft, finalPoint.z(), 1.0e-7_m);
	}

	TEST_F(MotionPredictionTest, civilDatesUseElapsedDaysAndFractionalCalendarLabels)
	{
		const Date  start  = std::chrono::year{2020} / std::chrono::February / 29;
		const Date  finish = std::chrono::year{2021} / std::chrono::March / 1;
		const Model model{Velocity(0_mps, 1.0e-6_mps, 0_mps)};
		const auto  result = predictMotion(origin, start, finish, model);
		// Each date is 59 days into its year. The elapsed time is 366 complete days.
		EXPECT_NEAR(2020.0 + 59.0 / 366, result.estimate.site.date().raw(), 1.0e-12);
		EXPECT_NEAR(2021.0 + 59.0 / 365, result.estimate.target.raw(), 1.0e-12);
		EXPECT_UNITS_EQ(result.estimate.target, result.position.date());
		EXPECT_UNITS_NEAR(31.6224_m, result.east, 1.0e-10_m);
		EXPECT_UNITS_NEAR(31.6224_m, result.position.y(), 1.0e-10_m);
		const auto reverse = predictMotion(origin, finish, start, model);
		EXPECT_UNITS_NEAR(-31.6224_m, reverse.east, 1.0e-10_m);
	}

	TEST_F(MotionPredictionTest, appliesTheDatumTieAtBothEpochsEvenForZeroModelVelocity)
	{
		// EPSG:8049 control from PositionECEFTest.GDA2020_truthData_PROJ. The rotation is
		// zero in 2020 and linear in time, so the 2010 offset is the negative of the 2030 offset.
		using Australian = PositionECEF<datums::GDA2020>;
		const Australian site(-4052052.156882655_m, 4212836.150107591_m, -2545105.484870272_m, 2020_yr);
		const auto       result = predictMotion(site, 2010_yr, 2030_yr, Model{});
		static_assert(std::same_as<decltype(result.position), Australian>);
		const auto& start = result.estimate.site;
		EXPECT_UNITS_EQ(2010_yr, start.date());
		EXPECT_UNITS_NEAR(-4052051.7643_m, start.x(), 0.1_mm);
		EXPECT_UNITS_NEAR(4212836.2017_m, start.y(), 0.1_mm);
		EXPECT_UNITS_NEAR(-2545106.0245_m, start.z(), 0.1_mm);
		EXPECT_UNITS_EQ(2030_yr, result.position.date());
		EXPECT_UNITS_NEAR(-4052051.3717_m, result.position.x(), 0.1_mm);
		EXPECT_UNITS_NEAR(4212836.2533_m, result.position.y(), 0.1_mm);
		EXPECT_UNITS_NEAR(-2545106.5641_m, result.position.z(), 0.1_mm);

		// Project twice the 2030 offset onto east, north and up at the 2010 Australian position.
		EXPECT_UNITS_NEAR(-0.63741909_m, result.east, 0.1_mm);
		EXPECT_UNITS_NEAR(-1.17712410_m, result.north, 0.1_mm);
		EXPECT_UNITS_NEAR(0.00290020_m, result.up, 0.1_mm);
	}

	TEST_F(MotionPredictionTest, rejectsInvalidEpochsAndCivilDates)
	{
		const Epoch nan(std::numeric_limits<double>::quiet_NaN());
		const Date  invalid = std::chrono::year{2021} / std::chrono::February / 29;
		const Date  valid   = std::chrono::year{2021} / std::chrono::March / 1;
		EXPECT_THROW((void) predictMotion(origin, nan, 2024_yr, Model{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(origin, 2024_yr, nan, Model{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(origin, 0_yr, 2024_yr, Model{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(origin, 2024_yr, -1_yr, Model{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(origin, invalid, valid, Model{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(origin, valid, invalid, Model{}), std::invalid_argument);
	}

	TEST_F(MotionPredictionTest, rejectsBadCoordinatesAndVelocitiesAndPreservesCoverageErrors)
	{
		struct OutsideCoverage : Model
		{
			Estimate operator()(const Position&, Epoch) const
			{
				throw std::out_of_range("Outside coverage");
			}
		};
		const double                             inf = std::numeric_limits<double>::infinity();
		const Position                           bad(units::length::meters<>(inf), 0_m, 0_m);
		const PositionGeodetic<datums::ITRS2014> invalidLatitude(91_deg, 0_deg, 10_m);
		const Model                              invalidRate{Velocity(0_mps, units::velocity::meters_per_second<>(inf), 0_mps)};
		EXPECT_THROW((void) predictMotion(bad, 2020_yr, 2021_yr, Model{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(invalidLatitude, 2020_yr, 2021_yr, Model{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(origin, 2020_yr, 2021_yr, invalidRate), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(origin, 2020_yr, 2021_yr, OutsideCoverage{}), std::out_of_range);

		// Reject a missing ECEF fix before consulting a model, even for a zero interval.
		EXPECT_THROW((void) predictMotion(Position{}, 2020_yr, 2021_yr, OutsideCoverage{}), std::invalid_argument);
		EXPECT_THROW((void) predictMotion(Position{}, 2020_yr, 2020_yr, OutsideCoverage{}), std::invalid_argument);

		// Zero latitude, longitude and height describe a real site on the equator.
		const PositionGeodetic<datums::ITRS2014> equator(0_deg, 0_deg, 0_m);
		const auto                               result = predictMotion(equator, 2020_yr, 2021_yr, Model{});
		EXPECT_UNITS_EQ(origin.x(), result.estimate.site.x());
		EXPECT_UNITS_EQ(origin.y(), result.estimate.site.y());
		EXPECT_UNITS_EQ(origin.z(), result.estimate.site.z());
	}
}    // namespace coordinates

#endif    // motionPredictionTest_h
