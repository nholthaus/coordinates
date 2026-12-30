// SPDX-License-Identifier: MIT
#include "inertial.h"

#include <gtest/gtest.h>
#include <limits>

namespace
{
	using namespace coordinates;
	using namespace units::literals;
	using Fixed    = ECEFFrame<horizontalDatums::WGS84_G1674>;
	using Inertial = ECIFrame<horizontalDatums::WGS84_G1674>;
	using Surface  = Geodetic3DFrame<datums::WGS84_G1674>;
	using Days     = units::time::days<>;

	template<class From, class To>
	concept undatedRotation = requires(CartesianTuple p) { convert<From, To>(p); };

	static_assert(!undatedRotation<Fixed, Inertial> && !undatedRotation<Inertial, Fixed>);
	static_assert(std::same_as<coordinates::traits::least_common_ancestor<Surface, Inertial>::type, Fixed>);
	static_assert(!std::default_initializable<EarthRotation>);

	TEST(Inertial, rotationAngleMatchesUT1Reference)
	{
		// IAU 2000 B1.8, evaluated in decimal arithmetic on both sides of J2000.
		constexpr auto atEpoch = earth::rotationAngle(Days(0));
		static_assert(atEpoch.raw() > 4.89496121282375 && atEpoch.raw() < 4.89496121282376);
		EXPECT_NEAR(earth::rotationAngle(Days(-10000.75)).raw(), 4.0770634463487636, 1e-12);
		EXPECT_NEAR(earth::rotationAngle(Days(10000.25)).raw(), 2.5626652359213351, 1e-12);
		// ERFA t_era00, UT1 MJD 54388.0.
		EXPECT_NEAR(earth::rotationAngle(Days(2843.5)).raw(), 0.40228372400281581, 1e-12);
		EXPECT_THROW((void)EarthRotation(Days(std::numeric_limits<double>::quiet_NaN())), std::domain_error);
		EXPECT_THROW((void)earth::rotationAngle(Days(std::numeric_limits<double>::infinity())), std::domain_error);
	}

	TEST(Inertial, fixedXAxisRotatesEastAndNorthPoleStaysFixed)
	{
		constexpr EarthRotation atEpoch(Days(0));
		constexpr CartesianTuple x(1_m, 0_m, 0_m);
		constexpr auto axis = convert<Fixed, Inertial>(x, atEpoch);
		static_assert(axis.x().raw() > 0.18155965 && axis.y().raw() < -0.98337993);
		constexpr auto spin = Inertial::angularVelocity();
		static_assert(spin.components().z().raw() == 7.292115e-5);

		const auto result = convert<Fixed, Inertial>(x, FrameData{}, atEpoch);
		EXPECT_NEAR(result.x().raw(), 0.181559653033243, 1e-14);
		EXPECT_NEAR(result.y().raw(), -0.983379932879682, 1e-14);
		for (const double days : {-10.75, 0.0, 2843.5})
		{
			const EarthRotation epoch{Days(days)};
			const CartesianTuple p(3_m, 4_m, -1_m);
			const auto rotated = convert<Fixed, Inertial>(p, FrameData{}, epoch);
			const auto back = convert<Inertial, Fixed>(rotated, epoch);
			EXPECT_NEAR(rotated.z().raw(), -1, 1e-14);
			EXPECT_NEAR(back.x().raw(), 3, 1e-14);
			EXPECT_NEAR(back.y().raw(), 4, 1e-14);
		}
	}

	template<class Velocity, class Radius>
	concept CanChangeToInertial = requires(Velocity v, Radius r) { relativeTo<Inertial>(v, r); };

	template<class Velocity, class Radius>
	concept HasInertialObserver = requires(Velocity v, Radius r) { v.template relativeTo<Inertial>(r); };

	template<class Velocity, class Axes>
	concept CanExpressIn = requires(Velocity v, EarthRotation at) { v.template expressedIn<Axes>(at); };

	TEST(Inertial, memberQueriesKeepObserverAndAxesSeparate)
	{
		constexpr RelativeVelocity<Fixed> parked{};
		constexpr Vector<Fixed, units::length::feet<>> radius(10000_ft, 0_ft, 0_ft);
		constexpr EarthRotation at(6_hr);
		constexpr auto moving = parked.relativeTo<Inertial>(radius);
		constexpr auto orbit = moving.expressedIn<Inertial>(at);
		static_assert(std::same_as<decltype(moving), const RelativeVelocity<Inertial, Fixed>>);
		static_assert(std::same_as<decltype(orbit), const RelativeVelocity<Inertial>>);
		static_assert(std::same_as<decltype(orbit.speed()), units::velocity::meters_per_second<>>);
		static_assert(!HasInertialObserver<decltype(moving), Vector<Fixed>>);
		static_assert(!HasInertialObserver<decltype(parked), Vector<Inertial>>);
		static_assert(!HasInertialObserver<decltype(parked), VelocityVector<Fixed>>);
		static_assert(!CanExpressIn<decltype(moving), Fixed>);
		static_assert(!CanExpressIn<decltype(moving), ECIFrame<horizontalDatums::ITRF2014>>);
		static_assert(moving.value.components() == relativeTo<Inertial>(parked, radius).value.components());
		static_assert(orbit.value.components() == expressedIn<Inertial>(moving, at).value.components());

		// A radius of 10,000 international feet is 3048 metres.
		EXPECT_EQ(parked.speed(), 0_mps);
		EXPECT_NEAR(moving.speed().raw(), 3048.0 * 7.2921150e-5, 1e-13);
		EXPECT_NEAR(orbit.speed().raw(), moving.speed().raw(), 1e-13);
	}

	TEST(Inertial, parkedAtEquatorChangesSpeedOnlyWithObserver)
	{
		constexpr Vector<Fixed> site(6378137_m, 0_m, 0_m);
		constexpr RelativeVelocity<Fixed> parked{};
		constexpr auto moving = relativeTo<Inertial>(parked, site);
		constexpr EarthRotation at(Days(0));
		constexpr auto rotated = expressedIn<Inertial>(parked, at);
		static_assert(sizeof(parked) == sizeof(VelocityVector<Fixed>));
		static_assert(!CanChangeToInertial<decltype(moving), Vector<Fixed>>);
		static_assert(!CanChangeToInertial<decltype(parked), Vector<Inertial>>);
		static_assert(!CanChangeToInertial<decltype(parked), VelocityVector<Fixed>>);
		static_assert(std::same_as<decltype(moving), const RelativeVelocity<Inertial, Fixed>>);
		static_assert(std::same_as<decltype(rotated), const RelativeVelocity<Fixed, Inertial>>);
		static_assert(rotated.value.isNull());
		static_assert(moving.value.components().y().raw() > 465.1);
		EXPECT_NEAR(moving.value.components().y().raw(), 465.10108489755, 1e-10);
		const auto orbit = expressedIn<Inertial>(moving, at);
		EXPECT_NEAR(orbit.value.components().x().raw(), 465.10108489755 * 0.983379932879682, 1e-10);
		EXPECT_NEAR(orbit.value.components().y().raw(), 465.10108489755 * 0.181559653033243, 1e-10);
		const Vector<Inertial> radius(at.fixedToInertial().rotate(site.components()));
		EXPECT_NEAR(relativeTo<Fixed>(orbit, radius).value.magnitude().raw(), 0, 1e-10);
		EXPECT_NEAR(expressedIn<Fixed>(orbit, at).value.components().y().raw(), 465.10108489755, 1e-10);
	}

	TEST(Inertial, changeOfObserverRequiresOneObservationDate)
	{
		Vector<Fixed> site(6378137_m, 0_m, 0_m);
		site.setFrameData(FrameData(2024.5_yr));
		RelativeVelocity<Fixed> parked{};
		EXPECT_THROW((void)relativeTo<Inertial>(parked, site), std::invalid_argument);
		EXPECT_THROW((void)parked.relativeTo<Inertial>(site), std::invalid_argument);
		parked.value.setFrameData(site.frameData());
		const auto moving = parked.relativeTo<Inertial>(site);
		EXPECT_EQ(moving.value.date(), site.date());
		const auto orbit = moving.expressedIn<Inertial>(EarthRotation(6_hr));
		EXPECT_EQ(orbit.value.date(), site.date());
	}

	TEST(Inertial, reachesGeodeticThroughEarthFixed)
	{
		// At zero ERA, the prime meridian on the equator lies on both X axes.
		const EarthRotation aligned{Days(-0.7790572732640 / 1.00273781191135448)};
		const SphericalTuple site(0_deg, 0_deg, 100_m);
		const auto p = convert<Surface, Inertial>(site, FrameData{}, aligned);
		EXPECT_NEAR(p.x().raw(), 6378237.0, 1e-7);
		EXPECT_NEAR(p.y().raw(), 0.0, 1e-7);
		EXPECT_NEAR(p.z().raw(), 0.0, 1e-7);
		const auto [lat, lon, height] = convert<Inertial, Surface>(p, aligned, FrameData{});
		EXPECT_NEAR(lat.raw(), 0.0, 1e-12);
		EXPECT_NEAR(lon.raw(), 0.0, 1e-12);
		EXPECT_NEAR(height.raw(), 100.0, 1e-7);
	}
}
