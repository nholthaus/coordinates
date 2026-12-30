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

#include "bodyFrame.h"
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

		template<class V, class Azimuth, class Elevation>
		static consteval bool acceptsLookAngles()
		{
			return requires(Azimuth az, Elevation el, const PositionGeodetic<Wgs>& site) { V::fromAER(az, el, site); };
		}

		// Including the legacy ECEF overloads must not make unrelated quantities appear addable.
		template<class L, class R>
		static consteval bool rejectsArithmetic()
		{
			return !requires(L l, R r) { l + r; } && !requires(L l, R r) { l - r; } && !requires(L l, R r) { l += r; } && !requires(L l, R r) { l -= r; };
		}

		template<class L, class R>
		static consteval bool rejectsProducts()
		{
			return !requires(L l, R r) { l.dot(r); } && !requires(L l, R r) { l.cross(r); };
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

	TEST_F(VectorFirstClassTest, directionFromAER)
	{
		static_assert(acceptsLookAngles<VecENU, angles::Azimuth, angles::Elevation>());
		static_assert(!acceptsLookAngles<VecENU, angles::Elevation, angles::Azimuth>());
		static_assert(!acceptsLookAngles<VecECEF, degrees<>, degrees<>>());
		static_assert(!acceptsLookAngles<Vector<VecENU::reference_frame, units::velocity::meters_per_second<>>, degrees<>, degrees<>>());
		const PositionGeodetic<Wgs> site(0_deg, 0_deg, 50_m, 2022.5_yr);
		const auto east = VecENU::fromAER(90_deg, 0_deg, site);
		EXPECT_UNITS_NEAR(1_m, east.components().x(), 1e-12_m);
		EXPECT_UNITS_NEAR(0_m, east.components().y(), 1e-12_m);
		EXPECT_UNITS_NEAR(0_m, east.components().z(), 1e-12_m);
		EXPECT_EQ(east.frameData(), FrameData(site.point(), site.date()));
		using Horizontal = Vector<coordinateFrames::ENUFrame<WgsHoriz>>;
		const auto north = Horizontal::fromAER(0_rad, 0_deg, site);
		EXPECT_UNITS_NEAR(1_m, north.components().y(), 1e-12_m);
		EXPECT_EQ(north.frameData(), east.frameData());
		const auto half = east / dimensionless<>(2);
		EXPECT_EQ(half.frameData(), east.frameData());
		EXPECT_UNITS_NEAR(0.5_m, half.magnitude(), 1e-12_m);
	}

	TEST_F(VectorFirstClassTest, directionFromMixedUnits)
	{
		using Local = Vector<VecENU::reference_frame, feet<>>;
		const PositionGeodetic<Wgs, radians, feet> site(0.5_rad, -1_rad, 100_ft, 2021.5_yr);
		const auto direction = Local::fromAER(90_deg, radians<>(30_deg), site);
		const auto tagged = Local::fromAER(angles::Azimuth(90_deg), angles::Elevation(30_deg), site);
		EXPECT_UNITS_NEAR(meters<>(std::sqrt(3.0) / 2), direction.components().x(), 1e-12_m);
		EXPECT_UNITS_NEAR(0_m, direction.components().y(), 1e-12_m);
		EXPECT_UNITS_NEAR(0.5_m, direction.components().z(), 1e-12_m);
		EXPECT_UNITS_NEAR(1_m, direction.magnitude(), 1e-12_m);
		EXPECT_UNITS_NEAR(0.5_m, tagged.components().z(), 1e-12_m);
		EXPECT_UNITS_NEAR(0.5_rad, std::get<0>(direction.frameData().origin), 1e-12_rad);
		EXPECT_UNITS_NEAR(-1_rad, std::get<1>(direction.frameData().origin), 1e-12_rad);
		EXPECT_UNITS_NEAR(100_ft, std::get<2>(direction.frameData().origin), 1e-12_ft);
		EXPECT_EQ(site.date(), direction.date());
		const auto legacy = VectorENU<Wgs, feet>::fromAER(90_deg, 30_deg, site);
		EXPECT_UNITS_NEAR(direction.components().x(), legacy.east(), 1e-12_m);
		EXPECT_EQ(legacy.frameData(), direction.frameData());
	}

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

	TEST_F(VectorFirstClassTest, mountInheritsItsLocalOrigin)
	{
		using Mount = BodyFrame<ENUFrame<Wgs>, Offset<0_m, 0_m, 0_m>>;
		static_assert(traits::detail::usesLocalOrigin<Mount>());
		const PositionGeodetic<Wgs> a(0_deg, 0_deg, 0_m), b(0_deg, 90_deg, 0_m);
		Vector<Mount> east(1_m, 0_m, 0_m);
		east.setFrameData(FrameData(b.point(), 2024_yr));
		Vector<Mount, centimeters<>> atA;
		atA.setFrameData(FrameData(a.point(), 2024_yr));
		atA = east;
		EXPECT_UNITS_NEAR(0_cm, atA.x(), 1e-5_cm);
		EXPECT_UNITS_NEAR(-100_cm, atA.z(), 1e-5_cm);
		const Vector<Mount, centimeters<>> atB = east;
		EXPECT_EQ(atB.x(), 100_cm);
		EXPECT_EQ(atB.frameData(), east.frameData());
		EXPECT_THROW((void) (atA + atB), std::logic_error);
	}

	TEST_F(VectorFirstClassTest, smallVelocityOnARotatedMount)
	{
		using Mount = BodyFrame<ENUFrame<Wgs>, BodyTransform<23_m, -7_m, 3_m, 90_deg, 0_deg, 0_deg>>;
		using Speed = units::velocity::meters_per_second<>;
		constexpr auto drift = 1.0e-10_mps;    // About 3 mm/year, below one double spacing at Earth radius.

		// At 90 degrees east, mount -Y is local east, ECEF -X and straight down at longitude zero.
		Vector<Mount, Speed> sensor(0_mps, -drift, 0_mps);
		sensor.setFrameData(FrameData(SphericalTuple(0_deg, 90_deg, 10_m), 2024_yr));
		const Vector<VecECEF::reference_frame, Speed> earth = sensor;
		EXPECT_EQ(earth.frameData(), sensor.frameData());
		EXPECT_UNITS_NEAR(-drift, earth.x(), 1.0e-24_mps);
		EXPECT_UNITS_NEAR(0_mps, earth.y(), 1.0e-24_mps);
		EXPECT_UNITS_NEAR(0_mps, earth.z(), 1.0e-24_mps);
		const Vector<Mount, Speed> back = earth;
		EXPECT_EQ(back.frameData(), sensor.frameData());
		EXPECT_UNITS_NEAR(-drift, back.y(), 1.0e-24_mps);

		Vector<Mount, decltype(1_ft / 1_s)> remote;
		const FrameData axes(SphericalTuple(0_deg, 0_deg, 50_m), 2025_yr);
		remote.setFrameData(axes);
		remote = sensor;
		EXPECT_EQ(axes, remote.frameData());
		EXPECT_UNITS_NEAR(-drift, remote.z(), 1.0e-24_mps);
	}

	TEST_F(VectorFirstClassTest, smallVelocityAcrossDatums)
	{
		using Mount = BodyFrame<ENUFrame<Wgs>, Offset<23_m, -7_m, 3_m>>;
		using Speed = units::velocity::meters_per_second<>;
		using Nad   = Vector<ECEFFrame<horizontalDatums::NAD83>, Speed>;
		Vector<Mount, Speed> up(0_mps, 0_mps, 1.0e-10_mps);
		up.setFrameData(FrameData(SphericalTuple(42_deg, -71_deg, 0_m), 2024_yr));
		const Vector<VecECEF::reference_frame, Speed> earth = up;
		const Vector<Mount, decltype(1_mm / 1_s)>    scaled = up;

		// Apply the 2024 NAD83 scale and position-vector rotations to the geodetic normal
		// (cos(lat) cos(lon), cos(lat) sin(lon), sin(lat)). No translation or station motion.
		const auto check = [](const auto& source)
		{
			Nad target;
			target.setFrameData(FrameData(2024_yr));
			target = source;
			EXPECT_UNITS_NEAR(2.419442900443969e-11_mps, target.x(), 1.0e-24_mps);
			EXPECT_UNITS_NEAR(-7.026571581916176e-11_mps, target.y(), 1.0e-24_mps);
			EXPECT_UNITS_NEAR(6.691306871445557e-11_mps, target.z(), 1.0e-24_mps);
		};
		check(up);
		check(earth);
		check(scaled);
	}

	TEST_F(VectorFirstClassTest, datumEdgesUseTheirOwnObservationDates)
	{
		// East at 90 degrees east is down at longitude zero. The ties through ITRF2008
		// have scale only after dropping translations, -2.94 ppb ascending and -0.58 ppb descending.
		struct Source final : horizontalDatums::ITRS2000 {};
		Vector<ENUFrame<Source>> east(1.0e-12_m, 0_m, 0_m);
		east.setFrameData(FrameData(SphericalTuple(0_deg, 90_deg, 50_m), 2020_yr));
		Vector<NEDFrame<datums::ITRS2014>> local;
		const FrameData axes(SphericalTuple(0_deg, 0_deg, 20_m), 2030_yr);
		local.setFrameData(axes);
		local = east;
		EXPECT_EQ(axes, local.frameData());
		EXPECT_UNITS_NEAR(0_m, local.north(), 1.0e-26_m);
		EXPECT_UNITS_NEAR(0_m, local.east(), 1.0e-26_m);
		EXPECT_UNITS_NEAR(1.0e-12_m * (1 - 2.94e-9) * (1 - 0.58e-9), local.down(), 1.0e-26_m);
	}

	TEST_F(VectorFirstClassTest, siblingMountsStopAtTheirSharedParent)
	{
		using Parent = BodyFrame<ENUFrame<Wgs>, Attitude<37_deg, 12_deg, 43_deg>>;
		using Left   = BodyFrame<Parent, Offset<-4_m, 2_m, 0_m>>;
		using Right  = BodyFrame<Parent, Offset<4_m, 2_m, 0_m>>;
		constexpr Vector<Left>  left(1.0e-12_m, 2.0e-12_m, 3.0e-12_m);
		constexpr Vector<Right> right = left;
		static_assert(left.x() == right.x() && left.y() == right.y() && left.z() == right.z());
	}

	// A user-defined child with a local ancestor exercises the generic conversion graph.
	struct LocalVectorFrame : BodyFrame<ENUFrame<datums::WGS84_G1674>, Offset<0.0_m, 0.0_m, 0.0_m>> {};
	inline namespace traits
	{
		template<>
		inline constexpr bool is_local_frame<LocalVectorFrame> = true;
	}

	TEST_F(VectorFirstClassTest, customFrameAtADifferentAnchor)
	{
		const PositionGeodetic<Wgs> a(0.0_deg, 0.0_deg, 0.0_m);
		const PositionGeodetic<Wgs> b(0.0_deg, 90.0_deg, 0.0_m);
		const Vector<LocalVectorFrame> east(1.0_m, 0.0_m, 0.0_m, b);
		VecENU local(0.0_m, 0.0_m, 0.0_m, a);
		local = east;
		EXPECT_UNITS_NEAR(-1.0_m, local.components().z(), 1.0e-8_m);
		Vector<LocalVectorFrame, centimeters<>> other(0.0_cm, 0.0_cm, 0.0_cm, a);
		other = east;
		EXPECT_UNITS_NEAR(-100.0_cm, other.components().z(), 1.0e-6_cm);
	}

	TEST_F(VectorFirstClassTest, preserveAnchorThroughEcef)
	{
		const PositionGeodetic<Wgs> origin(30.0_deg, 90.0_deg, 12.0_m);
		const VecENU                east(1.0_m, 0.0_m, 0.0_m, origin, 2025.0_yr);
		const VecECEF               world(east);
		const VecNED                back(world);
		EXPECT_EQ(east.frameData(), world.frameData());
		EXPECT_EQ(east.frameData(), back.frameData());
		EXPECT_UNITS_NEAR(-1.0_m, world.components().x(), 1.0e-15_m);
		EXPECT_UNITS_NEAR(1.0_m, back.components().y(), 1.0e-15_m);
	}

	TEST_F(VectorFirstClassTest, sameHorizontalDatumOnlyChangesBasis)
	{
		// A full datum and its horizontal component share axes. Changing the destination
		// date does not propagate a free vector via an unrelated reference frame.
		using Local = Vector<ENUFrame<datums::NAD83>>;
		using Earth = Vector<ECEFFrame<horizontalDatums::NAD83>>;
		Local east(1.0_m, 0.0_m, 0.0_m);
		east.setFrameData(FrameData(SphericalTuple(43.0_deg, 90.0_deg, 120.0_m), 2010.0_yr));
		Earth world;
		world.setFrameData(FrameData(2030.0_yr));
		world = east;
		EXPECT_UNITS_EQ(2030.0_yr, world.date());
		EXPECT_UNITS_NEAR(-1.0_m, world.components().x(), 1.0e-15_m);
		EXPECT_UNITS_NEAR(0.0_m, world.components().y(), 1.0e-15_m);
		EXPECT_UNITS_NEAR(0.0_m, world.components().z(), 1.0e-15_m);
	}

	TEST_F(VectorFirstClassTest, subNanometreDisplacement)
	{
		// Below one double spacing at the Earth's surface. Adding an origin would erase it.
		const PositionGeodetic<Wgs> origin(0.0_deg, 0.0_deg, 0.0_m);
		const meters<>               tiny(0x1p-34);
		const VecENU                 up(0.0_m, 0.0_m, tiny, origin);
		const VecECEF                world(up);
		EXPECT_EQ(tiny.raw(), world.components().x().raw());

		VecNED local(0.0_m, 0.0_m, 0.0_m, origin);
		local = world;
		EXPECT_EQ(-tiny.raw(), local.components().z().raw());

		const VectorENU<Wgs>  legacy(0.0_m, 0.0_m, tiny, origin);
		const VectorECEF<Wgs> ecef(legacy);
		EXPECT_EQ(tiny.raw(), ecef.x().raw());
		EXPECT_EQ(-tiny.raw(), VectorNED<Wgs>(ecef).down().raw());
	}

	TEST_F(VectorFirstClassTest, verticalDatumCannotTranslateAFreeVector)
	{
		struct RaisedGeoid
		{
			using reference_ellipsoid = ellipsoids::WGS84;
			static meters<> undulation(degrees<>, degrees<>) { return 32.0_m; }
		};
		using Raised = Datum<WgsHoriz, RaisedGeoid>;
		const PositionGeodetic<Raised> origin(41.0_deg, -88.0_deg, 0.0_m);
		const VectorENU<Raised>        enu(0.0_m, 0.0_m, 0.0_m, origin);
		const VectorNED<Raised>        ned(0.0_m, 0.0_m, 0.0_m, origin);
		VectorECEF<Raised>             ecef;
		ecef.setFrameData(enu.frameData());
		const auto checkZero = [](const auto& v)
		{
			const auto [x, y, z] = v.vector();
			EXPECT_EQ(0.0, x.raw());
			EXPECT_EQ(0.0, y.raw());
			EXPECT_EQ(0.0, z.raw());
		};
		checkZero(VectorECEF<Raised>(enu));
		checkZero(VectorECEF<Raised>(ned));
		checkZero(VectorENU<Raised>(ecef));
		checkZero(VectorNED<Raised>(ecef));
	}

	TEST_F(VectorFirstClassTest, localArithmeticRequiresMatchingFrames)
	{
		// These east vectors are perpendicular in ECEF.
		const PositionGeodetic<Wgs> a(0.0_deg, 0.0_deg, 0.0_m);
		const PositionGeodetic<Wgs> b(0.0_deg, 90.0_deg, 0.0_m);
		VecENU                      here(1.0_m, 0.0_m, 0.0_m, a);
		const VecENU                there(1.0_m, 0.0_m, 0.0_m, b);
		EXPECT_THROW((void)(here + there), std::logic_error);
		EXPECT_THROW((void)(here - there), std::logic_error);
		EXPECT_THROW((void)here.dot(there), std::logic_error);
		EXPECT_THROW((void)here.cross(there), std::logic_error);
		EXPECT_THROW(here += there, std::logic_error);
		EXPECT_EQ(1.0, here.components().x().raw());
		EXPECT_THROW(here -= there, std::logic_error);
		EXPECT_EQ(1.0, here.components().x().raw());

		const VecENU later(1.0_m, 0.0_m, 0.0_m, a, here.date() + years<>(1));
		EXPECT_THROW(here += later, std::logic_error);
		EXPECT_EQ(2.0, (here + here).components().x().raw());
	}

	TEST_F(VectorFirstClassTest, productsPreserveDimensions)
	{
		using Force = Vector<VecECEF::reference_frame, units::force::newtons<>>;
		using Speed = Vector<VecECEF::reference_frame, units::velocity::kilometers_per_hour<>>;
		constexpr Force   force(0.0_N, 4.0_N, 0.0_N);
		constexpr Speed   speed(0.0_kph, 36.0_kph, 0.0_kph);
		constexpr VecECEF arm(2.0_m, 0.0_m, 0.0_m);
		static_assert(units::power::watts<>(force.dot(speed)).raw() == 40.0);
		static_assert(units::energy::joules<>(arm.cross(force).components().z()).raw() == 8.0);
		static_assert(units::energy::joules<>(force.cross(arm).components().z()).raw() == -8.0);
		EXPECT_EQ(arm.frameData(), arm.cross(force).frameData());

		using Celsius = Vector<VecECEF::reference_frame, units::temperature::celsius<>>;
		static_assert(rejectsProducts<VecECEF, Celsius>() && rejectsProducts<Celsius, VecECEF>());
		static_assert(rejectsProducts<VecECEF, VecENU>());

		const VectorECEF<Wgs>                                 legacy(1.0_m, 2.0_m, 3.0_m);
		const Vector<VecECEF::reference_frame, centimeters<>> x(100.0_cm, 0.0_cm, 0.0_cm);
		EXPECT_EQ(10000.0, x.dot(legacy).raw());
		EXPECT_EQ(-30000.0, x.cross(legacy).components().y().raw());
	}

	TEST_F(VectorFirstClassTest, enuToEcefRotationOnly)
	{
		// East unit vector at origin (lat=34, lon=-118): in ECEF this is (-sin lon, cos lon, 0).
		PositionGeodetic<Wgs> origin(34.0_deg, -118.0_deg, 0.0_m);
		VecENU                enuEast(1.0_m, 0.0_m, 0.0_m, origin);
		VecECEF               ecef(enuEast);

		// An orthogonal change of basis preserves the norm to rounding error.
		EXPECT_UNITS_NEAR(1.0_m, ecef.magnitude(), 1.0e-15_m);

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
