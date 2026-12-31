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
#include <numbers>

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

	TEST_F(KinematicsTest, rotatingFrameTermsUseTheRateAsReceiver)
	{
		constexpr EcefW spin({}, {}, 1_rad / 1_s);
		constexpr Vector<ECEFFrame<WgsH>> offset(2_m, 0_m, 0_m);
		constexpr EcefV speed(3_mps, 0_mps, 0_mps);
		static_assert(spin.tangentialVelocity(offset).y() == 2_mps);
		static_assert(spin.centrifugalAcceleration(offset).x() == 2_mps / 1_s);
		static_assert(spin.coriolisAcceleration(speed).y() == 6_mps / 1_s);
		const PositionGeodetic<Wgs> site(42_deg, -71_deg, 0_m);
		const NedV north(1_mps, 0_mps, 0_mps, site);
		EXPECT_EQ(site.transportRate(north).vector(), transportRate(site, north).vector());
	}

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

	TEST_F(KinematicsTest, transportNeedsTheSitesLocalAxes)
	{
		const PositionGeodetic<Wgs> site(0_deg, -90_deg, 0_m, 2024.25_yr);
		const PositionGeodetic<Wgs> other(0_deg, 90_deg, 0_m, site.date());
		const NedV east(0_mps, 100_mps, 0_mps, other, other.date());
		EXPECT_THROW((void)transportRate(site, east), std::invalid_argument);
		EXPECT_THROW((void)site.transportRate(east), std::invalid_argument);

		// East at 90 E points along -X in ECEF, which is west at 90 W.
		const EcefV earth = east;
		EXPECT_NEAR(-100, earth.x().raw(), 1e-13);
		NedV local(0_mps, 100_mps, 0_mps, site, site.date());
		EXPECT_NEAR(100.0 / 6378137, site.transportRate(local).north().raw(), 1e-18);
		local = earth;
		const auto rate = site.transportRate(local);
		EXPECT_NEAR(-100.0 / 6378137, rate.north().raw(), 1e-18);
		EXPECT_EQ(rate.vector(), transportRate(site, local).vector());
		EXPECT_EQ(rate.frameData(), local.frameData());

		const PositionGeodetic<Wgs> differentLatitude(1_deg, -90_deg, 0_m, site.date());
		EXPECT_THROW((void)differentLatitude.transportRate(local), std::invalid_argument);
	}

	TEST_F(KinematicsTest, transportDistinguishesOmittedAndExplicitMetadata)
	{
		const PositionGeodetic<Wgs> site(0_deg, 0_deg, 0_m, 2024.25_yr);
		const NedV current(0_mps, 100_mps, 0_mps, site);
		EXPECT_EQ(site.date(), current.date());
		EXPECT_EQ(site.date(), site.transportRate(current).date());
		const NedV earlier(0_mps, 100_mps, 0_mps, site, Wgs::epoch());
		EXPECT_EQ(Wgs::epoch(), earlier.date());
		EXPECT_THROW((void)transportRate(site, earlier), std::invalid_argument);
		EXPECT_THROW((void)site.transportRate(earlier), std::invalid_argument);

		// A real (0, 0, 0) origin at the datum epoch must work, even though
		// its numeric frame data also describe a default-constructed vector.
		const PositionGeodetic<Wgs> zero(0_deg, 0_deg, 0_m, Wgs::epoch());
		const NedV anchored(0_mps, 100_mps, 0_mps, zero);
		NedV components(0_mps, 100_mps, 0_mps);
		EXPECT_EQ(anchored.frameData(), components.frameData());
		EXPECT_THROW((void)zero.transportRate(components), std::invalid_argument);
		EXPECT_THROW((void)zero.transportRate(NedV{}), std::invalid_argument);
		components.setFrameData(anchored.frameData());
		EXPECT_EQ(zero.transportRate(anchored).vector(), zero.transportRate(components).vector());
	}

	TEST_F(KinematicsTest, velocityAnchorSurvivesChangesOfAxesAndUnits)
	{
		using Millimetres = Vector<ENUFrame<Wgs>, decltype(1_mm / 1_s)>;
		const PositionGeodetic<Wgs> zero(0_deg, 0_deg, 0_m);
		const NedV anchored(0_mps, 1_mps, 0_mps, zero);
		const NedV blank(0_mps, 1_mps, 0_mps);
		const Vector<NEDFrame<Wgs>, units::dimensionless<>> axis(0., 0., 1.);
		EXPECT_THROW((void)(anchored + blank), std::logic_error);
		EXPECT_THROW((void)(blank - anchored), std::logic_error);

		for (const NedV& source : {anchored, blank})
		{
			EXPECT_EQ(source.hasOrigin(), source.cross(axis).hasOrigin());
			EXPECT_EQ(source.hasOrigin(), axis.cross(source).hasOrigin());
			const EcefV earth = source;
			const Millimetres local = earth;
			const NedV back = local;
			const auto reversed = (back + source) * units::dimensionless<>(-0.5);
			EXPECT_EQ(source.hasOrigin(), reversed.hasOrigin());
			EXPECT_EQ(-1_mps, reversed.east());
			if (source.hasOrigin())
			{
				EXPECT_NEAR(-1.0 / 6378137, zero.transportRate(reversed).north().raw(), 1e-18);
			}
			else
			{
				EXPECT_THROW((void)zero.transportRate(reversed), std::invalid_argument);
			}
		}

		// Only velocities inherit an omitted observation date from the site.
		const PositionGeodetic<Wgs> dated(32_deg, 154_deg, 100_m, 2024.25_yr);
		const Vector<NEDFrame<Wgs>> offset(0_m, 1_m, 0_m, dated);
		EXPECT_EQ(Wgs::epoch(), offset.date());
	}

	TEST_F(KinematicsTest, transportUsesSiteHeightAndPolarMeridian)
	{
		const PositionGeodetic<Wgs> origin(0_deg, -180_deg, 25_m);
		const PositionGeodetic<Wgs> site(0_deg, 180_deg, 100_m);
		const NedV east(0_mps, 100_mps, 0_mps, origin);
		const auto rate = site.transportRate(east);
		EXPECT_NEAR(100.0 / (6378137 + 100), rate.north().raw(), 1e-18);
		EXPECT_EQ(site.point(), rate.frameData().origin);

		const PositionGeodetic<Wgs> pole(90_deg, 45_deg, 0_m);
		const PositionGeodetic<Wgs> other(90_deg, 135_deg, 0_m);
		const NedV north(1_mps, 0_mps, 0_mps, other);
		EXPECT_THROW((void)pole.transportRate(north), std::invalid_argument);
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

	TEST_F(KinematicsTest, localAxesMatchIndependentComponents)
	{
		// ECEF (2, -3, 5) projected onto the geodetic axes. At a pole the supplied
		// longitude selects the meridian, so these axes still have a definite orientation.
		constexpr double q = std::numbers::sqrt2 / 2;
		struct Control { degrees<> latitude, longitude; double north, east, down, cosLat, sinLat; };
		constexpr Control controls[]{
			{0_deg, 0_deg, 5, -3, -2, 1, 0},
			{45_deg, 90_deg, 8 * q, -2, -2 * q, q, q},
			{-45_deg, -90_deg, 8 * q, 2, 2 * q, q, -q},
			{90_deg, 0_deg, -2, -3, -5, 0, 1},
			{-90_deg, 90_deg, -3, -2, 5, 0, -1}
		};
		for (const auto& p : controls)
		{
			SCOPED_TRACE(p.latitude.raw());
			const PositionGeodetic<Wgs> site(p.latitude, p.longitude, 450_m, 2026.25_yr);
			const FrameData frame(site.point(), site.date());
			const auto check = [&]<class Unit>(Unit) {
				using Ecef = Vector<ECEFFrame<WgsH>, Unit>;
				using Ned  = Vector<NEDFrame<Wgs>, Unit>;
				using Enu  = Vector<ENUFrame<Wgs>, Unit>;
				Ecef input(Unit(2), Unit(-3), Unit(5));
				input.setFrameData(frame);
				const Ned ned(input);
				const Enu enu(input);
				EXPECT_NEAR(p.north, ned.components().x().raw(), 1e-14);
				EXPECT_NEAR(p.east, ned.components().y().raw(), 1e-14);
				EXPECT_NEAR(p.down, ned.components().z().raw(), 1e-14);
				EXPECT_NEAR(p.east, enu.components().x().raw(), 1e-14);
				EXPECT_NEAR(p.north, enu.components().y().raw(), 1e-14);
				EXPECT_NEAR(-p.down, enu.components().z().raw(), 1e-14);
				EXPECT_EQ(frame, ned.frameData());
				EXPECT_EQ(frame, enu.frameData());
				for (const Ecef& back : {Ecef(ned), Ecef(enu), Ecef(Enu(ned)), Ecef(Ned(enu))})
				{
					EXPECT_NEAR(2, back.components().x().raw(), 1e-14);
					EXPECT_NEAR(-3, back.components().y().raw(), 1e-14);
					EXPECT_NEAR(5, back.components().z().raw(), 1e-14);
					EXPECT_EQ(frame, back.frameData());
				}
			};
			check(units::velocity::meters_per_second<>{});
			check(units::acceleration::meters_per_second_squared<>{});

			AngularRateVector<NEDFrame<Wgs>> rate;
			rate.setFrameData(frame);
			rate = earth::angularVelocity<WgsH>();
			constexpr double omega = 7.292115e-5;
			EXPECT_NEAR(omega * p.cosLat, rate.components().x().raw(), 1e-18);
			EXPECT_NEAR(0, rate.components().y().raw(), 1e-18);
			EXPECT_NEAR(-omega * p.sinLat, rate.components().z().raw(), 1e-18);
			EXPECT_EQ(frame, rate.frameData());

			// The positive 2 omega x v term for a due-east velocity. In a rotating
			// observer's equations its negative gives the apparent acceleration.
			const NedV east(0_mps, 100_mps, 0_mps, site, site.date());
			const auto acceleration = coriolisAcceleration(rate, east);
			EXPECT_NEAR(200 * omega * p.sinLat, acceleration.components().x().raw(), 1e-16);
			EXPECT_NEAR(0, acceleration.components().y().raw(), 1e-16);
			EXPECT_NEAR(200 * omega * p.cosLat, acceleration.components().z().raw(), 1e-16);
			EXPECT_EQ(frame, acceleration.frameData());
		}
	}

	template<class Point, class Velocity>
	concept transportInputs = requires(Point point, Velocity velocity) { transportRate(point, velocity); };

	TEST_F(KinematicsTest, mixedUnitsAndSouthernTransport)
	{
		const PositionGeodetic<Wgs, radians, feet> site(radians<>(-45_deg), radians<>(90_deg), 100_ft, 2019.25_yr);
		const PositionGeodetic<Wgs> origin(-45_deg, 90_deg, 30.48_m, 2019.25_yr);
		const NedV v(50_mps, 100_mps, 25_mps, origin, origin.date());
		static_assert(transportInputs<decltype(site), NedV>);
		static_assert(!transportInputs<PositionAER<Wgs>, NedV>); // angle, angle, length is also a look direction
		const auto rate = transportRate(site, v);
		const double north = 100 / (6388838.290121148 + 30.48);
		EXPECT_NEAR(north, rate.components().x().raw(), 1e-15);
		EXPECT_NEAR(-50 / (6367381.815619548 + 30.48), rate.components().y().raw(), 1e-15);
		EXPECT_NEAR(north, rate.components().z().raw(), 1e-15);
		EXPECT_NEAR(-45, std::get<0>(rate.frameData().origin).raw(), 1e-12);
		EXPECT_NEAR(90, std::get<1>(rate.frameData().origin).raw(), 1e-12);
		EXPECT_NEAR(30.48, std::get<2>(rate.frameData().origin).raw(), 1e-12);
		EXPECT_EQ(site.date(), rate.date());
	}

	TEST_F(KinematicsTest, polarTransport)
	{
		const PositionGeodetic<Wgs> nearby(89.999_deg, 45_deg, 15_m);
		const NedV nearbyEast(0_mps, 10_mps, 0_mps, nearby);
		// The 89.999-degree parallel has a radius of about 111.694 m.
		EXPECT_NEAR(-0.08953013, transportRate(nearby, nearbyEast).components().z().raw(), 1e-8);
		for (auto latitude : {90_deg, -90_deg})
		{
			const PositionGeodetic<Wgs> site(latitude, 45_deg, 15_m, 2023_yr);
			const NedV meridian(10_mps, 0_mps, 0_mps, site, site.date());
			const auto rate = transportRate(site, meridian);
			EXPECT_DOUBLE_EQ(0, rate.components().x().raw());
			EXPECT_NEAR(-10 / (6399593.625758493 + 15), rate.components().y().raw(), 1e-15);
			EXPECT_DOUBLE_EQ(0, rate.components().z().raw());
			EXPECT_EQ(meridian.frameData(), rate.frameData());
			const NedV east(0_mps, 10_mps, 0_mps, site, site.date());
			EXPECT_THROW((void)transportRate(site, east), std::domain_error);
		}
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
