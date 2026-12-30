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

#ifndef reconciliationTest_h
#define reconciliationTest_h

#include <concepts>
#include <limits>
#include <stdexcept>
#include <tuple>

#include <gtest/gtest.h>

#include "gtest_units.h"
#include "reconciliation.h"

inline namespace coordinates
{
	using namespace units::literals;

	class ReconciliationTest : public ::testing::Test
	{
	protected:
		using Epoch     = units::time::years<>;
		using Metres    = units::length::meters<>;
		using Datum2011 = datums::NAD83;
		using Position  = PositionECEF<Datum2011>;
		using Geodetic  = PositionGeodetic<Datum2011, units::angle::radians, units::length::feet>;
		using Other     = PositionECEF<datums::ITRS2008>;

		template<class D, class V = VelocityVector<typename PositionECEF<D>::reference_frame>>
		struct ConstantField
		{
			using datum_type = D;
			struct Estimate
			{
				V velocity;
			};

			V        rate{};
			Estimate operator()(const PositionECEF<D>&, Epoch) const
			{
				return {rate};
			}
		};

		using Model = ConstantField<Datum2011>;

		struct OutsideCoverage : Model
		{
			Estimate operator()(const Position&, Epoch) const
			{
				throw std::out_of_range("Outside model coverage");
			}
		};

		template<class P, class... Dates>
		static constexpr bool canSurvey = requires(P p, Dates... dates) { SurveyPoint{p, dates...}; };

		template<class M>
		static constexpr bool canReconcile = requires(Position p, const M& model) { reconcile(SurveyPoint{p, 2010_yr}, SurveyPoint{p, 2020_yr}, model); };

		template<class R, class A, class B>
		static constexpr bool canRebase =
		        requires(R rover, A before, B after) { rebase(SurveyPoint{rover, 2010_yr}, SurveyPoint{before, 2010_yr}, SurveyPoint{after, 2010_yr}); };

		const Position origin{6378137_m, 0_m, 0_m};
	};

	TEST_F(ReconciliationTest, requiresExplicitEpochsAndCompatibleFrames)
	{
		static_assert(canSurvey<Position, Epoch> && canSurvey<Geodetic, Epoch>);
		static_assert(!canSurvey<Position> && !canSurvey<Position, double>);
		static_assert(!canSurvey<Position, units::time::julian_years<>>);
		static_assert(!canSurvey<PositionENU<Datum2011>, Epoch>);
		static_assert(!std::constructible_from<SurveyPoint<Position>, PositionENU<Datum2011>, Epoch>);
		static_assert(!std::constructible_from<SurveyPoint<Position>, PositionGeodetic<datums::NAD83_NAVD88>, Epoch>);
		static_assert(!canSurvey<PositionGeodetic<datums::NAD83_NAVD88>, Epoch>);
		static_assert(canReconcile<Model>);
		static_assert(!canReconcile<ConstantField<Datum2011, VelocityVector<Other::reference_frame>>>);
		static_assert(!canReconcile<ConstantField<Datum2011, VelocityVector<ENUFrame<Datum2011>>>>);
		static_assert(!canReconcile<ConstantField<Datum2011, Vector<Position::reference_frame>>>);
		static_assert(canRebase<Position, Geodetic, Position>);
		static_assert(!canRebase<Other, Position, Position> && !canRebase<Position, Other, Position> && !canRebase<Position, Position, Other>);
	}

	TEST_F(ReconciliationTest, datesACopyAndRejectsContradictions)
	{
		const SurveyPoint point{origin, 2010_yr};
		static_assert(std::same_as<decltype(point.position()), const Position&>);
		EXPECT_UNITS_EQ(1997_yr, origin.date());
		EXPECT_UNITS_EQ(2010_yr, point.position().date());
		EXPECT_EQ(origin.point(), point.position().point());
		EXPECT_THROW(((void) SurveyPoint{point.position(), 2011_yr}), std::invalid_argument);

		const double inf = std::numeric_limits<double>::infinity();
		const Epoch  nan(std::numeric_limits<double>::quiet_NaN());
		EXPECT_THROW(((void) SurveyPoint{origin, nan}), std::invalid_argument);
		EXPECT_THROW(((void) SurveyPoint{origin, Epoch(inf)}), std::invalid_argument);
		EXPECT_THROW(((void) SurveyPoint{origin, 0_yr}), std::invalid_argument);
		EXPECT_THROW(((void) SurveyPoint{origin, -1_yr}), std::invalid_argument);
		EXPECT_THROW(((void) SurveyPoint{Position(6378137_m, Metres(inf), 0_m), 2010_yr}), std::invalid_argument);
		EXPECT_THROW(((void) SurveyPoint{Geodetic(91_deg, 0_deg, 0_m), 2010_yr}), std::invalid_argument);
	}

	TEST_F(ReconciliationTest, rejectsTheOriginBeforeFrameTranslationAndAfterABaseRevision)
	{
		EXPECT_THROW(((void) SurveyPoint{Other(0_m, 0_m, 0_m), 2010_yr}), std::invalid_argument);
		const SurveyPoint rover{origin, 2010_yr};
		const SurveyPoint oldBase{Position(6378137_m, 6378137_m, 0_m), 2010_yr};
		const SurveyPoint newBase{Position(0_m, 6378137_m, 0_m), 2010_yr};
		EXPECT_THROW((void) rebase(rover, oldBase, newBase), std::invalid_argument);
	}

	TEST_F(ReconciliationTest, measuresObservedMinusExpectedAlongExpectedAxes)
	{
		// At the equator and 90 degrees east, east, north and up point along -X, +Z and +Y.
		const SurveyPoint reference{Geodetic(0_deg, 90_deg, 10_ft), 2010_yr};
		const SurveyPoint observed{Position(-3_m, 6378128.048_m, -4_m), 2010_yr};
		const auto        result = reconcile(reference, observed);
		static_assert(std::same_as<decltype(result.expected), Position>);
		static_assert(std::same_as<decltype(result.east), Metres> && std::same_as<decltype(result.north), Metres> && std::same_as<decltype(result.up), Metres>);
		static_assert(std::same_as<decltype(result.horizontal()), Metres> && std::same_as<decltype(result.distance()), Metres>);
		EXPECT_UNITS_NEAR(6378140.048_m, result.expected.y(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(3_m, result.east, 1.0e-8_m);
		EXPECT_UNITS_NEAR(-4_m, result.north, 1.0e-8_m);
		EXPECT_UNITS_NEAR(-12_m, result.up, 1.0e-8_m);
		EXPECT_UNITS_NEAR(5_m, result.horizontal(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(13_m, result.distance(), 1.0e-8_m);
	}

	TEST_F(ReconciliationTest, advancesInBothDirectionsAndKeepsObservationStorage)
	{
		const SurveyPoint first{origin, 2021.5_yr};
		const SurveyPoint last{Geodetic(0_deg, 0_deg, 10_ft), 2023.5_yr};
		const auto        year = units::time::julian_years<>(1);
		const Model       model{VelocityVector<Position::reference_frame>(1.524_m / year, 0_mps, 0_mps)};
		EXPECT_THROW((void) reconcile(first, last), std::invalid_argument);
		EXPECT_THROW((void) reconcile(first, last, OutsideCoverage{}), std::out_of_range);
		const auto forward = reconcile(first, last, model);
		ASSERT_TRUE(forward.motion.has_value());
		EXPECT_UNITS_NEAR(3.048_m, forward.motion->up, 1.0e-9_m);
		static_assert(std::same_as<decltype(forward.expected), Geodetic>);
		EXPECT_UNITS_EQ(2023.5_yr, forward.expected.date());
		EXPECT_UNITS_NEAR(10_ft, std::get<2>(forward.expected.point()), 1.0e-7_ft);
		EXPECT_UNITS_NEAR(0_m, forward.distance(), 1.0e-8_m);
		const auto backward = reconcile(last, first, model);
		EXPECT_UNITS_EQ(2021.5_yr, backward.expected.date());
		EXPECT_UNITS_NEAR(6378137_m, backward.expected.x(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(0_m, backward.distance(), 1.0e-8_m);
	}

	TEST_F(ReconciliationTest, changesRealizationWithoutApplyingMotionAtTheSameEpoch)
	{
		// EPSG:7807, independent 2010.0 output from PROJ in PositionECEFTest.NAD83_truthData_PROJ_freshPoint.
		const SurveyPoint source{Other(-2100000_m, -4500000_m, 3900000_m), 2010_yr};
		const SurveyPoint target{Position(-2099999.2277_m, -4500001.2952_m, 3900000.0461_m), 2010_yr};
		const auto        result = reconcile(source, target, OutsideCoverage{});
		EXPECT_FALSE(result.motion.has_value());
		static_assert(std::same_as<decltype(result.expected), Position>);
		EXPECT_UNITS_EQ(2010_yr, result.expected.date());
		EXPECT_UNITS_NEAR(0_m, result.distance(), 0.1_mm);
	}

	TEST_F(ReconciliationTest, comparesNetworkRtkRepeatsAtTheirPublishedCoordinateEpoch)
	{
		// https://geodesy.noaa.gov/data/formats/GVX/sample_gvx.xml
		// BELL_TR_066B_01, V15 and V16, observed on 2018-03-07. Both NAD83(2011) endpoints
		// have epoch 2010.0000 and share a virtual origin and setup. This tests repeatability.
		const SurveyPoint v15{Position(1135664.80865576_m, -4792046.11915742_m, 4039585.55948962_m), 2010_yr};
		const SurveyPoint v16{Position(1135664.80381959_m, -4792046.11530900_m, 4039585.55013378_m), 2010_yr};
		const auto        result = reconcile(v15, v16);
		EXPECT_UNITS_NEAR(-3.818372_mm, result.east, 1.0e-8_m);
		EXPECT_UNITS_NEAR(-4.119536_mm, result.north, 1.0e-8_m);
		EXPECT_UNITS_NEAR(-9.704642_mm, result.up, 1.0e-8_m);
		EXPECT_UNITS_NEAR(5.616987_mm, result.horizontal(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(11.212967_mm, result.distance(), 1.0e-8_m);
	}

	TEST_F(ReconciliationTest, resolvesTheSecondNetworkPairWithoutApplyingObservationYearDrift)
	{
		// https://geodesy.noaa.gov/data/formats/GVX/054.jxl_1p0.gvx
		// BELL_TR_054A_01, observed 2018-02-23. Use endpoint coordinates in NAD83(2011).
		const SurveyPoint v7{Position(1135664.82028597_m, -4792046.13551229_m, 4039585.55250600_m), 2010_yr};
		const SurveyPoint v8{Position(1135664.81416980_m, -4792046.13434618_m, 4039585.56464904_m), 2010_yr};
		const auto        result = reconcile(v7, v8, OutsideCoverage{});
		EXPECT_FALSE(result.motion.has_value());
		EXPECT_UNITS_NEAR(-5.682420_mm, result.east, 1.0e-8_m);
		EXPECT_UNITS_NEAR(10.983770_mm, result.north, 1.0e-8_m);
		EXPECT_UNITS_NEAR(5.769546_mm, result.up, 1.0e-8_m);
		EXPECT_UNITS_NEAR(12.366613_mm, result.horizontal(), 1.0e-8_m);
	}

	TEST_F(ReconciliationTest, zeroVelocityInTheModelFrameStillRequiresBothEpochTies)
	{
		// EPSG:8049 control from MotionPredictionTest. Hold the ITRF2014 position fixed.
		using Australian = PositionECEF<datums::GDA2020>;
		const SurveyPoint source{Australian(-4052052.156882655_m, 4212836.150107591_m, -2545105.484870272_m), 2010_yr};
		const SurveyPoint target{Australian(-4052051.3717_m, 4212836.2533_m, -2545106.5641_m), 2030_yr};
		const auto        result = reconcile(source, target, ConstantField<datums::ITRS2014>{});
		EXPECT_TRUE(result.motion.has_value());
		EXPECT_UNITS_NEAR(0_m, result.distance(), 0.1_mm);
	}

	TEST_F(ReconciliationTest, advancesTheCosaAntennaBeforeChangingFrames)
	{
		// https://noaa-cors-pds.s3.amazonaws.com/coord/coord_08/cosa_08.coord.txt
		// NGS derived the NAD83(2011) position from IGS08. This checks the transformation
		// and station velocity for the antenna reference point AH3759, not field accuracy.
		using Global = PositionECEF<datums::IGS08>;
		const SurveyPoint                  source{Global(-1982826.934_m, -4936878.021_m, 3506904.128_m), 2005_yr};
		const SurveyPoint                  target{Position(-1982826.249_m, -4936879.362_m, 3506904.203_m), 2010_yr};
		const auto                         year = units::time::julian_years<>(1);
		const ConstantField<datums::IGS08> model{VelocityVector<Global::reference_frame>(-12.8_mm / year, 2.3_mm / year, -5.5_mm / year)};
		const auto                         result = reconcile(source, target, model);
		EXPECT_UNITS_EQ(2010_yr, result.expected.date());
		EXPECT_UNITS_NEAR(0.59_mm, result.distance(), 0.02_mm);

		// The L1 phase centre CQ6024 has the same published velocity but represents a different point.
		const SurveyPoint l1{Global(-1982826.950_m, -4936878.064_m, 3506904.160_m), 2005_yr};
		EXPECT_UNITS_NEAR(56.15_mm, reconcile(l1, target, model).distance(), 0.02_mm);
	}

	TEST_F(ReconciliationTest, rebasesAFixedBaselineInEcefAndPreservesRoverStorage)
	{
		using Feet = PositionECEF<Datum2011, units::length::feet>;
		const SurveyPoint rover{Feet(6378136_m, 12_m, -7_m), 2010_yr};
		const SurveyPoint before{Geodetic(0_deg, 0_deg, 0_ft), 2010_yr};
		const SurveyPoint after{Position(6378139_m, -4_m, 8_m), 2010_yr};
		const auto        moved = rebase(rover, before, after);
		static_assert(std::same_as<decltype(moved.position()), const Feet&>);
		EXPECT_UNITS_EQ(2010_yr, moved.position().date());
		EXPECT_UNITS_NEAR(6378138_m, moved.position().x(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(8_m, moved.position().y(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(1_m, moved.position().z(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(0_m, reconcile(rover, rebase(moved, after, before)).distance(), 1.0e-8_m);

		const SurveyPoint later{origin, 2020_yr};
		EXPECT_THROW((void) rebase(later, before, after), std::invalid_argument);
		EXPECT_THROW((void) rebase(rover, later, after), std::invalid_argument);
		EXPECT_THROW((void) rebase(rover, before, later), std::invalid_argument);
	}

	TEST_F(ReconciliationTest, separatesBaseRevisionFromTenYearsOfStationMotion)
	{
		// Synthetic equatorial site. The base log supplies the correction independently
		// of the rover observations. In these axes east is +Y and north is +Z.
		const SurveyPoint reference{origin, 2010_yr};
		const SurveyPoint oldBase{Position(6378137_m, 400_m, -300_m), 2020_yr};
		const SurveyPoint newBase{Position(6378137_m, 399.991_m, -299.988_m), 2020_yr};
		const SurveyPoint raw{Position(6378137_m, 37_mm, -33_mm), 2020_yr};
		const SurveyPoint adjusted{Position(6378137_m, 28_mm, -21_mm), 2020_yr};
		const auto        year = units::time::julian_years<>(1);
		const Model       model{VelocityVector<Position::reference_frame>(0_mps, 2.4_mm / year, -1.8_mm / year)};

		// Only the raw export needs the base revision. Comparing the two versions
		// at the same epoch requires no motion model.
		const auto revised = rebase(raw, oldBase, newBase);
		EXPECT_UNITS_NEAR(0_m, reconcile(revised, adjusted, OutsideCoverage{}).distance(), 1.0e-9_m);
		EXPECT_THROW((void) reconcile(reference, revised, OutsideCoverage{}), std::out_of_range);
		const auto result = reconcile(reference, revised, model);
		ASSERT_TRUE(result.motion.has_value());
		EXPECT_UNITS_NEAR(24_mm, result.motion->east, 1.0e-9_m);
		EXPECT_UNITS_NEAR(-18_mm, result.motion->north, 1.0e-9_m);
		EXPECT_UNITS_NEAR(4_mm, result.east, 1.0e-9_m);
		EXPECT_UNITS_NEAR(-3_mm, result.north, 1.0e-9_m);
		EXPECT_UNITS_NEAR(5_mm, result.horizontal(), 1.0e-9_m);

		// A second correction would move an already adjusted export the wrong way.
		const auto twice = reconcile(reference, rebase(adjusted, oldBase, newBase), model);
		EXPECT_UNITS_NEAR(-5_mm, twice.east, 1.0e-9_m);
		EXPECT_UNITS_NEAR(9_mm, twice.north, 1.0e-9_m);
	}

	TEST_F(ReconciliationTest, sharedBaseErrorCancelsBetweenRepeatsButChangesIndependentResiduals)
	{
		const SurveyPoint control{origin, 2010_yr};
		const SurveyPoint before{Position(6378137.012_m, -10.016_m, 20_m), 2010_yr};
		const SurveyPoint after{Position(6378137_m, -10_m, 20_m), 2010_yr};
		const SurveyPoint first{Position(6378137.012_m, -16_mm, 0_m), 2010_yr};
		const SurveyPoint second{Position(6378137.012_m, -13_mm, 4_mm), 2010_yr};
		const auto        a = rebase(first, before, after);
		const auto        b = rebase(second, before, after);

		// Both baselines inherit the same 20 mm error. Their 5 mm separation
		// survives the correction, even though the first now agrees with control.
		EXPECT_UNITS_NEAR(5_mm, reconcile(first, second).distance(), 1.0e-9_m);
		EXPECT_UNITS_NEAR(5_mm, reconcile(a, b).distance(), 1.0e-9_m);
		EXPECT_UNITS_NEAR(20_mm, reconcile(control, first).distance(), 1.0e-9_m);
		EXPECT_UNITS_NEAR(0_m, reconcile(control, a).distance(), 1.0e-9_m);
		EXPECT_UNITS_NEAR(3_mm, reconcile(control, b).east, 1.0e-9_m);
		EXPECT_UNITS_NEAR(4_mm, reconcile(control, b).north, 1.0e-9_m);
	}
}    // namespace coordinates

#endif    // reconciliationTest_h
