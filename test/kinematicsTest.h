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

#ifndef kinematicsTest_h
#define kinematicsTest_h

//------------------------
//	INCLUDES
//------------------------

#include <gtest/gtest.h>

#include "gtest_units.h"
#include "kinematics.h"

inline namespace coordinates
{
	using namespace units::literals;

	//	----------------------------------------------------------------------------
	//	CLASS		KinematicsTest
	//  ----------------------------------------------------------------------------
	///	@brief		Unit tests for the frame-tagged kinematic-state vectors and Earth rotation.
	//  ----------------------------------------------------------------------------
	class KinematicsTest : public ::testing::Test
	{
	protected:
		using WgsH   = horizontalDatums::WGS84_G1674;
		using Wgs    = datums::WGS84_G1674;
		using EcefV  = VelocityVector<coordinateFrames::ECEFFrame<WgsH>>;
		using NedV   = VelocityVector<coordinateFrames::NEDFrame<Wgs>>;
		using EcefW  = AngularRateVector<coordinateFrames::ECEFFrame<WgsH>>;
	};

	TEST_F(KinematicsTest, stateVectorsAreVectors)
	{
		EXPECT_TRUE((coordinates::traits::is_vector<VelocityVector<coordinateFrames::ECEFFrame<WgsH>>>));
		EXPECT_TRUE((coordinates::traits::is_vector<AccelerationVector<coordinateFrames::NEDFrame<Wgs>>>));
		EXPECT_TRUE((coordinates::traits::is_vector<AngularRateVector<coordinateFrames::ENUFrame<Wgs>>>));
	}

	TEST_F(KinematicsTest, velocityAlgebra)
	{
		using mps = units::velocity::meters_per_second<>;
		EcefV v(mps(3.0), mps(4.0), mps(0.0));
		EXPECT_UNITS_EQ(mps(5.0), v.magnitude());

		EcefV w(mps(1.0), mps(0.0), mps(0.0));
		EXPECT_UNITS_EQ(mps(4.0), std::get<0>((v + w).vector()));
		EXPECT_UNITS_EQ(mps(6.0), std::get<0>((v * units::dimensionless<>(2.0)).vector()));
	}

	TEST_F(KinematicsTest, earthRate)
	{
		using rps = units::angular_velocity::radians_per_second<>;
		auto wie = earth::angularVelocity<WgsH>();
		EXPECT_UNITS_EQ(rps(0.0), std::get<0>(wie.vector()));
		EXPECT_UNITS_EQ(rps(0.0), std::get<1>(wie.vector()));
		EXPECT_UNITS_NEAR(rps(7.2921150e-5), std::get<2>(wie.vector()), rps(1.0e-15));
		// magnitude equals the scalar rotation rate
		EXPECT_UNITS_NEAR(rps(7.2921150e-5), wie.magnitude(), rps(1.0e-15));
	}

	TEST_F(KinematicsTest, velocityFrameConversionIsRotation)
	{
		// A velocity expressed in NED at an origin converts into ECEF by rotation only; magnitude is preserved.
		using mps = units::velocity::meters_per_second<>;
		PositionGeodetic<Wgs> origin(45.0_deg, 10.0_deg, 0.0_m);
		NedV                  nedVel(mps(10.0), mps(0.0), mps(0.0), origin);    // 10 m/s due North
		EcefV                 ecefVel(nedVel);
		EXPECT_UNITS_NEAR(mps(10.0), ecefVel.magnitude(), mps(1.0e-7));
	}

	TEST_F(KinematicsTest, transportRateAtEquatorEastward)
	{
		// At the equator (phi=0, h=0) moving East at vE: omega_en = [vE/N, 0, 0], with N = a (equatorial).
		using mps = units::velocity::meters_per_second<>;
		using rps = units::angular_velocity::radians_per_second<>;
		PositionGeodetic<Wgs> pos(0.0_deg, 0.0_deg, 0.0_m);
		NedV                  vNED(mps(0.0), mps(100.0), mps(0.0), pos);    // 100 m/s East

		auto omegaEN = transportRate(pos, vNED);
		using Ellipsoid = traits::horizontal_datum_traits<traits::datum_traits<Wgs>::horizontal_datum>::reference_ellipsoid;
		const double a  = Ellipsoid::a().value();    // N == a at the equator
		EXPECT_NEAR(std::get<0>(omegaEN.vector()).value(), 100.0 / a, 1e-15);    // vE/N
		EXPECT_NEAR(std::get<1>(omegaEN.vector()).value(), 0.0, 1e-18);          // -vN/M = 0
		EXPECT_NEAR(std::get<2>(omegaEN.vector()).value(), 0.0, 1e-18);          // -vE*tan(0)/N = 0
		(void)rps{};
	}

	TEST_F(KinematicsTest, transportRateUsesEllipsoidHeightAndKeepsLocalFrame)
	{
		struct RaisedGeoid
		{
			using reference_ellipsoid = ellipsoids::WGS84;
			static meters<> undulation(degrees<>, degrees<>) { return 32_m; }
		};
		using Raised = Datum<WgsH, RaisedGeoid>;
		const PositionGeodetic<Raised> pos(45_deg, 90_deg, 68_m, 2025.5_yr);
		const VelocityVector<coordinateFrames::NEDFrame<Raised>> velocity(50_mps, 100_mps, 0_mps, pos);
		const auto rate = transportRate(pos, velocity);

		// WGS84 radii of curvature at 45 degrees. The height is 100 m above the ellipsoid.
		const double north = 100.0 / (6388838.290121148 + 100.0);
		const double east  = -50.0 / (6367381.815619548 + 100.0);
		const auto [n, e, d] = rate.vector();
		EXPECT_NEAR(north, n.value(), 1e-15);
		EXPECT_NEAR(east, e.value(), 1e-15);
		EXPECT_NEAR(-north, d.value(), 1e-15);
		EXPECT_EQ(pos.point(), rate.frameData().origin);
		EXPECT_UNITS_EQ(pos.date(), rate.date());

		// At 90 degrees east the local east axis points along -X. The north and down terms combine along Z.
		const auto [x, y, z] = EcefW(rate).vector();
		EXPECT_NEAR(-east, x.value(), 1e-15);
		EXPECT_NEAR(0.0, y.value(), 1e-15);
		EXPECT_NEAR(std::sqrt(2.0) * north, z.value(), 1e-15);
	}

	TEST_F(KinematicsTest, coriolisTerm)
	{
		// omega = [0,0,W], v = [vx,0,0]  ->  2*(omega x v) = [0, 2*W*vx, 0].
		using mps  = units::velocity::meters_per_second<>;
		using rps  = units::angular_velocity::radians_per_second<>;
		using mps2 = units::acceleration::meters_per_second_squared<>;
		const double W  = 7.2921150e-5;
		const double vx = 200.0;
		EcefW omega(rps(0.0), rps(0.0), rps(W));
		EcefV v(mps(vx), mps(0.0), mps(0.0));

		auto acc = coriolisAcceleration(omega, v);
		EXPECT_NEAR(std::get<0>(acc.vector()).value(), 0.0, 1e-18);
		EXPECT_NEAR(std::get<1>(acc.vector()).value(), 2.0 * W * vx, 1e-15);
		EXPECT_NEAR(std::get<2>(acc.vector()).value(), 0.0, 1e-18);
		(void)mps2{};
	}

	template<class Rate, class V>
	concept rotatingOffset = requires(Rate w, V r) { tangentialVelocity(w, r); centrifugalAcceleration(w, r); };

	TEST_F(KinematicsTest, rotatingArmUsesTypedLengthsAndOutwardSign)
	{
		using Frame = coordinateFrames::ECEFFrame<WgsH>;
		using rps   = units::angular_velocity::radians_per_second<>;
		using km    = units::length::kilometers<>;
		static_assert(rotatingOffset<EcefW, Vector<Frame, km>>);
		static_assert(!rotatingOffset<EcefW, EcefV>);
		static_assert(!rotatingOffset<EcefW, Vector<coordinateFrames::NEDFrame<Wgs>>>);
		constexpr EcefW w(rps(0), rps(0), rps(2));
		constexpr Vector<Frame> r(3_m, 4_m, 20_m);
		constexpr auto v = tangentialVelocity(w, r);
		constexpr auto a = centrifugalAcceleration(w, r);
		static_assert(v.components().x().raw() == -8 && v.components().y().raw() == 6);
		static_assert(a.components().x().raw() == 12 && a.components().y().raw() == 16 && a.components().z().raw() == 0);
		constexpr auto c = coriolisAcceleration(w, v);
		static_assert(c.components().x().raw() == -24 && c.components().y().raw() == -32);

		const Vector<Frame, km> displaced(km(0.003), km(0.004), km(9));
		EXPECT_NEAR(centrifugalAcceleration(w, displaced).magnitude().raw(), 20.0, 1e-13);
		EXPECT_TRUE(centrifugalAcceleration(w, Vector<Frame>(0_m, 0_m, 20_m)).isNull());
		EXPECT_TRUE(centrifugalAcceleration(EcefW{}, r).isNull());
	}

	TEST_F(KinematicsTest, localRateTermsKeepTheirBasisAndRejectAnotherOrigin)
	{
		using Frame = coordinateFrames::NEDFrame<Wgs>;
		using rps   = units::angular_velocity::radians_per_second<>;
		const PositionGeodetic<Wgs> origin(43_deg, 8_deg, 50_m);
		const PositionGeodetic<Wgs> other(43_deg, 9_deg, 50_m);
		const AngularRateVector<Frame> w(rps(0), rps(0), rps(1), origin, 2022_yr);
		const Vector<Frame> arm(2_m, 0_m, 0_m, origin, 2022_yr);
		const auto v = tangentialVelocity(w, arm);
		EXPECT_EQ(v.frameData(), arm.frameData());
		EXPECT_EQ(coriolisAcceleration(w, v).frameData(), arm.frameData());
		EXPECT_EQ(centrifugalAcceleration(w, arm).frameData(), arm.frameData());
		const Vector<Frame> remote(2_m, 0_m, 0_m, other, 2022_yr);
		EXPECT_THROW((void)centrifugalAcceleration(w, remote), std::logic_error);
		auto displaced = v;
		displaced.setFrameData(remote.frameData());
		EXPECT_THROW((void)coriolisAcceleration(w, displaced), std::logic_error);
	}
}    // namespace coordinates

#endif    // kinematicsTest_h
