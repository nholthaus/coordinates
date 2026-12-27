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

#ifndef vectorFirstClassTest_h
#define vectorFirstClassTest_h

//------------------------
//	INCLUDES
//------------------------

#include <ratio>
#include <type_traits>

#include <gtest/gtest.h>

#include "gtest_units.h"
#include "vector.h"
#include "vector3.h"

inline namespace coordinates
{
	using namespace units::literals;
	using namespace units::length;
	using namespace units::area;
	using units::dimensionless;

	//	----------------------------------------------------------------------------
	//	CLASS		VectorFirstClassTest
	//  ----------------------------------------------------------------------------
	///	@brief		Unit tests for the frame-agnostic `Vector3` and the frame-tagged `Vector<Frame>`.
	//  ----------------------------------------------------------------------------
	class VectorFirstClassTest : public ::testing::Test
	{
	protected:
		using WgsHoriz = horizontalDatums::WGS84_G1674;
		using Wgs      = datums::WGS84_G1674;
		using VecECEF  = Vector<coordinateFrames::ECEFFrame<WgsHoriz>>;
		using VecENU   = Vector<coordinateFrames::ENUFrame<Wgs>>;
		using VecNED   = Vector<coordinateFrames::NEDFrame<Wgs>>;

		// Including the legacy ECEF overloads must not make unrelated quantities appear addable.
		template<class L, class R>
		static consteval bool rejectsArithmetic()
		{
			return !requires(L l, R r) { l + r; } && !requires(L l, R r) { l - r; } && !requires(L l, R r) { l += r; } && !requires(L l, R r) { l -= r; };
		}

		// Every pair in this list is a different physical dimension. Check both directions.
		template<class First, class... Rest>
		static consteval bool disjointDimensions()
		{
			if constexpr (sizeof...(Rest) == 0)
				return true;
			else
				return ((!std::is_constructible_v<First, const Rest&> && !std::is_assignable_v<First&, const Rest&> &&
				         !std::is_constructible_v<Rest, const First&> && !std::is_assignable_v<Rest&, const First&> && rejectsArithmetic<First, Rest>() &&
				         rejectsArithmetic<Rest, First>()) &&
				        ...) &&
				       disjointDimensions<Rest...>();
		}

		// Compare the actual constructor and assignment with an independent rational specification.
		// Each axis visits every signed 8-bit value once, in different orders to catch permutations.
		// The products below are small exact integers. Only the final division needs rounding.
		template<class From, class To, class Factor>
		static consteval bool convertsComponents()
		{
			using Source = Vector<VecECEF::reference_frame, From>;
			using Target = Vector<VecECEF::reference_frame, To>;
			using A      = typename From::conversion_factor;
			using B      = typename To::conversion_factor;
			static_assert(std::ratio_equal_v<std::ratio_divide<typename A::conversion_ratio, typename B::conversion_ratio>, Factor>);
			static_assert(std::ratio_equal_v<typename A::pi_exponent_ratio, typename B::pi_exponent_ratio>);
			static_assert(A::translation_ratio::num == 0 && B::translation_ratio::num == 0);
			for (int i = 0; i < 256; ++i)
			{
				const double x = i - 128;
				const double y = 127 - i;
				const double z = (i + 64) % 256 - 128;
				const Source source{From(x), From(y), From(z)};
				const Target constructed = source;
				Target       assigned;
				assigned           = source;
				const auto correct = [=](const auto& v)
				{
					return v.x().raw() == x * Factor::num / Factor::den && v.y().raw() == y * Factor::num / Factor::den &&
					       v.z().raw() == z * Factor::num / Factor::den;
				};
				if (!correct(constructed.components()) || !correct(assigned.components()))
					return false;
			}
			return true;
		}
	};

	//======================================================
	//	Vector3 -- frame-agnostic algebra
	//======================================================

	TEST_F(VectorFirstClassTest, vector3_algebra)
	{
		Vector3<meters<>> a(3.0_m, 4.0_m, 0.0_m);
		Vector3<meters<>> b(1.0_m, 0.0_m, 0.0_m);

		EXPECT_UNITS_EQ(5.0_m, a.magnitude());
		EXPECT_UNITS_EQ(square_meters<>(25.0), a.magnitudeSquared());
		EXPECT_UNITS_EQ(4.0_m, (a + b).x());
		EXPECT_UNITS_EQ(2.0_m, (a - b).x());
		EXPECT_UNITS_EQ(6.0_m, (a * dimensionless<>(2.0)).x());
		EXPECT_TRUE(Vector3<meters<>>{}.isNull());
		EXPECT_FALSE(a.isNull());

		// dot: (3,4,0).(1,0,0) = 3 m^2
		EXPECT_UNITS_EQ(square_meters<>(3.0), a.dot(b));

		// cross: (1,0,0) x (0,1,0) = (0,0,1)
		Vector3<meters<>> ex(1.0_m, 0.0_m, 0.0_m);
		Vector3<meters<>> ey(0.0_m, 1.0_m, 0.0_m);
		auto                   ez = ex.cross(ey);
		EXPECT_UNITS_EQ(square_meters<>(0.0), ez.x());
		EXPECT_UNITS_EQ(square_meters<>(0.0), ez.y());
		EXPECT_UNITS_EQ(square_meters<>(1.0), ez.z());

		// normalize
		auto n = a.normalized();
		EXPECT_NEAR(n.magnitude().value(), 1.0, 1e-12);
		EXPECT_NEAR(n.x().value(), 0.6, 1e-12);
		EXPECT_NEAR(n.y().value(), 0.8, 1e-12);
	}

	TEST_F(VectorFirstClassTest, vector3_constexpr)
	{
		constexpr Vector3<meters<>> a(1.0_m, 2.0_m, 2.0_m);
		constexpr auto                   d = a.dot(a);
		static_assert(d == square_meters<>(9.0), "constexpr dot product");
		constexpr auto s = (a + Vector3<meters<>>(1.0_m, 0.0_m, 0.0_m)).x();
		static_assert(s == 2.0_m, "constexpr addition");
		SUCCEED();
	}

	//======================================================
	//	Vector<Frame> -- concept classification
	//======================================================

	TEST_F(VectorFirstClassTest, isVectorConcept)
	{
		EXPECT_TRUE((coordinates::traits::is_vector<VecECEF>));
		EXPECT_TRUE((coordinates::traits::is_vector<VecENU>));
		EXPECT_TRUE((coordinates::traits::is_vector<VecNED>));

		// a vector is NOT a point, and a point is NOT a vector
		EXPECT_FALSE((coordinates::traits::is_point<VecECEF>));
		EXPECT_FALSE((coordinates::traits::is_vector<PositionECEF<Wgs>>));
	}

	//======================================================
	//	Vector<Frame> -- algebra
	//======================================================

	TEST_F(VectorFirstClassTest, frameVectorAlgebra)
	{
		VecECEF a(3.0_m, 4.0_m, 0.0_m);
		VecECEF b(1.0_m, 0.0_m, 0.0_m);

		EXPECT_UNITS_EQ(5.0_m, a.magnitude());
		EXPECT_UNITS_EQ(4.0_m, std::get<0>((a + b).vector()));
		EXPECT_UNITS_EQ(2.0_m, std::get<0>((a - b).vector()));
		EXPECT_UNITS_EQ(square_meters<>(3.0), a.dot(b));

		VecECEF ex(1.0_m, 0.0_m, 0.0_m);
		VecECEF ey(0.0_m, 1.0_m, 0.0_m);
		auto    ez = ex.cross(ey);    // Vector<ECEF, square_meters>
		EXPECT_UNITS_EQ(square_meters<>(1.0), std::get<2>(ez.vector()));
	}

	//======================================================
	//	Vector<Frame> -- frame conversion is ROTATION ONLY
	//======================================================

	TEST_F(VectorFirstClassTest, conversionContract)
	{
		using Kph  = units::velocity::kilometers_per_hour<>;
		using Mps  = units::velocity::meters_per_second<>;
		using Mph  = units::velocity::miles_per_hour<>;
		using Foot = std::ratio<3048, 10000>;
		using Mile = std::ratio_multiply<Foot, std::ratio<5280>>;
		static_assert(convertsComponents<centimeters<>, meters<>, std::ratio<1, 100>>());
		static_assert(convertsComponents<meters<>, centimeters<>, std::ratio<100>>());
		static_assert(convertsComponents<feet<>, meters<>, Foot>());
		static_assert(convertsComponents<Kph, Mps, std::ratio<1000, 3600>>());
		static_assert(convertsComponents<Mph, Mps, std::ratio_divide<Mile, std::ratio<3600>>>());
		static_assert(convertsComponents<Mps, Kph, std::ratio<3600, 1000>>());

		using Speed        = Vector<VecECEF::reference_frame, Mps>;
		using Rate         = Vector<VecNED::reference_frame, units::angular_velocity::degrees_per_second<>>;
		using Count        = Vector<VecECEF::reference_frame, meters<int>>;
		using Force        = Vector<VecECEF::reference_frame, units::force::newtons<>>;
		using Time         = Vector<VecECEF::reference_frame, units::time::seconds<>>;
		using Acceleration = Vector<VecENU::reference_frame, units::acceleration::meters_per_second_squared<>>;
		static_assert(disjointDimensions<VecECEF, Speed, Rate, Force, Time, Acceleration>());
		static_assert(!std::is_constructible_v<Count, VecECEF>);
		static_assert(std::is_copy_constructible_v<Count>);
		static_assert(rejectsArithmetic<PositionECEF<Wgs>, Speed>());
		SUCCEED();
	}

	TEST_F(VectorFirstClassTest, unitConversionPreservesLocalAxes)
	{
		using Cm = Vector<VecENU::reference_frame, centimeters<>>;
		const PositionGeodetic<Wgs> origin(0.0_deg, 90.0_deg, 0.0_m);
		const Cm                    east(100.0_cm, 0.0_cm, 0.0_cm, origin);
		const VecENU                metres = east;
		EXPECT_EQ(east.frameData(), metres.frameData());
		EXPECT_UNITS_EQ(1.0_m, metres.components().x());

		// The same east vector points down at the prime meridian.
		const PositionGeodetic<Wgs> meridian(0.0_deg, 0.0_deg, 0.0_m);
		VecENU                      target(0.0_m, 0.0_m, 0.0_m, meridian);
		const auto                  frame = target.frameData();
		target                            = east;
		EXPECT_EQ(frame, target.frameData());
		EXPECT_UNITS_NEAR(0.0_m, target.components().x(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(0.0_m, target.components().y(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(-1.0_m, target.components().z(), 1.0e-8_m);

		// An ENU-to-NED axis swap alone is valid only at the same origin.
		const VecNED local(east);
		EXPECT_EQ(east.frameData(), local.frameData());
		EXPECT_UNITS_EQ(1.0_m, local.components().y());
		VecNED remote(0.0_m, 0.0_m, 0.0_m, meridian);
		remote = east;
		EXPECT_UNITS_NEAR(0.0_m, remote.components().y(), 1.0e-8_m);
		EXPECT_UNITS_NEAR(1.0_m, remote.components().z(), 1.0e-8_m);
	}

	TEST_F(VectorFirstClassTest, legacyUnitConversion)
	{
		const VectorECEF<WgsHoriz, feet> legacy(1.0_ft, 0.0_ft, 0.0_ft);
		const VecECEF                    metres = legacy;
		EXPECT_UNITS_EQ(0.3048_m, metres.components().x());
	}

	TEST_F(VectorFirstClassTest, unitConversion)
	{
		using Frame = VecECEF::reference_frame;
		using Cm    = Vector<Frame, centimeters<>>;
		using Kph   = Vector<Frame, units::velocity::kilometers_per_hour<>>;
		using Mps   = Vector<Frame, units::velocity::meters_per_second<>>;

		const Cm      offset(100.0_cm, -25.0_cm, 250.0_cm);
		const VecECEF metres = offset;
		EXPECT_UNITS_EQ(1.0_m, metres.components().x());
		EXPECT_UNITS_EQ(-0.25_m, metres.components().y());
		EXPECT_UNITS_EQ(2.5_m, metres.components().z());

		Mps speed;
		speed = Kph(36.0_kph, 0.0_kph, -18.0_kph);
		EXPECT_UNITS_EQ(10.0_mps, speed.components().x());
		EXPECT_UNITS_EQ(-5.0_mps, speed.components().z());
	}

	TEST_F(VectorFirstClassTest, convertUnitsAndRotate)
	{
		using Kph = Vector<VecENU::reference_frame, units::velocity::kilometers_per_hour<>>;
		using Mps = Vector<VecECEF::reference_frame, units::velocity::meters_per_second<>>;

		// At the equator and prime meridian, east points along ECEF +Y.
		const PositionGeodetic<Wgs> origin(0.0_deg, 0.0_deg, 0.0_m);
		const Kph                   east(36.0_kph, 0.0_kph, 0.0_kph, origin);
		const Mps                   ecef(east);
		EXPECT_UNITS_NEAR(0.0_mps, ecef.components().x(), 1.0e-7_mps);
		EXPECT_UNITS_NEAR(10.0_mps, ecef.components().y(), 1.0e-7_mps);
		EXPECT_UNITS_NEAR(0.0_mps, ecef.components().z(), 1.0e-7_mps);
	}

	TEST_F(VectorFirstClassTest, rotateDimensionlessScale)
	{
		using Percent    = units::concentration::percent<>;
		using Direction  = Vector<VecENU::reference_frame, units::dimensionless<>>;
		using Percentage = Vector<VecECEF::reference_frame, Percent>;
		const PositionGeodetic<Wgs> origin(0.0_deg, 0.0_deg, 0.0_m);
		const Direction             east(0.5, 0.0, 0.0, origin);
		const Percentage            ecef = east;
		EXPECT_NEAR(50.0, ecef.components().y().raw(), 1.0e-8);

		const Vector<VecENU::reference_frame, Percent>                 half(Percent(50.0), Percent(0.0), Percent(0.0), origin);
		const Vector<VecECEF::reference_frame, units::dimensionless<>> ratio = half;
		EXPECT_NEAR(0.5, ratio.components().y().raw(), 1.0e-8);
	}

	TEST_F(VectorFirstClassTest, enuToEcefRotationOnly)
	{
		// East unit vector at origin (lat=34, lon=-118): in ECEF this is (-sin lon, cos lon, 0).
		PositionGeodetic<Wgs> origin(34.0_deg, -118.0_deg, 0.0_m);
		VecENU                enuEast(1.0_m, 0.0_m, 0.0_m, origin);
		VecECEF               ecef(enuEast);

		// The tip-minus-origin realization rotates through the ellipsoidal geodetic<->ECEF transform, so a
		// 1 m local offset maps to an ECEF chord that differs from unit length by the local curvature over
		// that metre (~1e-10). The tolerance reflects that geometry, not a translation leak.
		EXPECT_UNITS_NEAR(1.0_m, ecef.magnitude(), 1.0e-8_m);

		// East axis in ECEF: (-sin(-118), cos(-118), 0).
		const double lon = -118.0 * 3.14159265358979323846 / 180.0;
		EXPECT_NEAR(std::get<0>(ecef.vector()).value(), -std::sin(lon), 1e-8);
		EXPECT_NEAR(std::get<1>(ecef.vector()).value(), std::cos(lon), 1e-8);
		EXPECT_NEAR(std::get<2>(ecef.vector()).value(), 0.0, 1e-8);
	}

	TEST_F(VectorFirstClassTest, upVectorToEcefIsRadial)
	{
		// Up unit vector at (lat, lon): in ECEF this is the geodetic radial
		// (cos lat cos lon, cos lat sin lon, sin lat).
		const double         latd = 45.0, lond = 10.0;
		PositionGeodetic<Wgs> origin(degrees<>(latd), degrees<>(lond), 0.0_m);
		VecENU                up(0.0_m, 0.0_m, 1.0_m, origin);
		VecECEF               ecef(up);

		EXPECT_UNITS_NEAR(1.0_m, ecef.magnitude(), 1.0e-8_m);
		const double lat = latd * 3.14159265358979323846 / 180.0;
		const double lon = lond * 3.14159265358979323846 / 180.0;
		EXPECT_NEAR(std::get<0>(ecef.vector()).value(), std::cos(lat) * std::cos(lon), 1e-8);
		EXPECT_NEAR(std::get<1>(ecef.vector()).value(), std::cos(lat) * std::sin(lon), 1e-8);
		EXPECT_NEAR(std::get<2>(ecef.vector()).value(), std::sin(lat), 1e-8);
	}

	//======================================================
	//	Eigen interoperability (opt-in; runs only when <Eigen/Core> is available)
	//======================================================

#ifdef VECTOR3_HAS_EIGEN
	TEST_F(VectorFirstClassTest, eigenRoundTrip)
	{
		Vector3<meters<>>      a(1.0_m, 2.0_m, 3.0_m);
		Eigen::Matrix<meters<>, 3, 1> e = a.toEigen();
		EXPECT_UNITS_EQ(2.0_m, e(1));
		auto b = Vector3<meters<>>::fromEigen(e);
		EXPECT_TRUE(a == b);

		// scaling by a plain scalar preserves dimension through Eigen
		Eigen::Matrix<meters<>, 3, 1> scaled = e * 2.0;
		EXPECT_UNITS_EQ(4.0_m, scaled(1));
	}
#endif
}    // namespace coordinates

#endif    // vectorFirstClassTest_h
