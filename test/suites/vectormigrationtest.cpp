// SPDX-License-Identifier: MIT
#include <coordinates.h>
#include <gtest/gtest.h>

namespace
{
	using namespace units::literals;
	using EastNorthUp   = Vector<ENU::reference_frame>;
	using NorthEastDown = Vector<NED::reference_frame>;
	using Earth         = Vector<ECEF::reference_frame>;

	TEST(VectorMigration, LocalOffsetsKeepThePointFrame)
	{
		const LLA         site(42_deg, -71_deg, 23_m, 2024.5_yr);
		const ENU         start(10_m, 20_m, 30_m, site, site.date());
		const ENU         end(13_m, 24_m, 42_m, site, site.date());
		const VecENU      old        = end - start;
		const EastNorthUp step       = old;
		const auto [east, north, up] = step.vector();
		EXPECT_EQ(old.east(), east);
		EXPECT_EQ(old.north(), north);
		EXPECT_EQ(old.up(), up);
		EXPECT_EQ(step.frameData(), start.frameData());
		EXPECT_EQ(step.date(), site.date());
		EXPECT_EQ(step.magnitude(), 13_m);
		auto moved = start;
		moved += step;
		EXPECT_EQ(moved.point(), (start + old).point());
		EXPECT_EQ(moved.point(), end.point());
		moved -= step;
		EXPECT_EQ(moved.point(), start.point());
		EXPECT_EQ(moved.frameData(), start.frameData());

		const NED           a(20_m, 10_m, -30_m, site, site.date()), b(24_m, 13_m, -42_m, site, site.date());
		const VecNED        delta   = b - a;
		const NorthEastDown ned     = delta;
		const NorthEastDown rotated = step;
		EXPECT_EQ(ned.components().x(), delta.north());
		EXPECT_EQ(ned.components().y(), delta.east());
		EXPECT_EQ(ned.components().z(), delta.down());
		EXPECT_EQ(ned.vector(), rotated.vector());
		EXPECT_EQ(ned.frameData(), a.frameData());
		auto next = a;
		next += ned;
		EXPECT_EQ(next.point(), (a + delta).point());
		EXPECT_EQ(next.point(), b.point());
		next -= ned;
		EXPECT_EQ(next.point(), a.point());
		EXPECT_EQ(next.frameData(), a.frameData());
	}

	TEST(VectorMigration, EarthOffsetsRetainTheObservationDate)
	{
		const ECEF  start(6378137_m, 0_m, 0_m, 2024.5_yr);
		const ECEF  end(6378137.001_m, 3_m, -4_m, 2024.5_yr);
		const auto  delta = end - start;
		const Earth step  = delta;
		EXPECT_EQ(delta.frameData(), end.frameData());
		EXPECT_EQ(step.date(), end.date());
		EXPECT_NEAR(step.components().x().raw(), 0.001, 1e-9);
		EXPECT_EQ(step.components().y(), 3_m);
		EXPECT_EQ(step.components().z(), -4_m);
		const auto moved = start + VecECEF(step.vector());
		EXPECT_EQ(moved.point(), end.point());
		EXPECT_EQ(moved.frameData(), start.frameData());
		EXPECT_EQ((moved - VecECEF(step.vector())).point(), start.point());
	}

	TEST(VectorMigration, FeetAreConvertedOnceInAllThreeFrames)
	{
		using D = datums::WGS84_G1674;
		using units::length::feet;
		const LLA                                   site(0_deg, 0_deg, 75_m, 2024.5_yr);
		const VectorENU<D, feet>                    old(10_ft, 20_ft, 30_ft, site, site.date());
		const VectorNED<D, feet>                    down(old);
		const VectorECEF<D, feet>                   fixed(old);
		const Vector<ENU::reference_frame, feet<>>  enu   = old;
		const Vector<NED::reference_frame, feet<>>  ned   = down;
		const Vector<ECEF::reference_frame, feet<>> earth = fixed;
		static_assert(std::same_as<decltype(old.vector()), CartesianTuple>);
		static_assert(std::same_as<decltype(old.east()), feet<>>);
		static_assert(std::same_as<decltype(enu.vector()), std::tuple<feet<>, feet<>, feet<>>>);
		EXPECT_NEAR(old.vector().x().raw(), 3.048, 1e-12);
		EXPECT_NEAR(enu.components().x().raw(), 10, 1e-12);
		EXPECT_NEAR(ned.components().x().raw(), 20, 1e-12);
		EXPECT_NEAR(ned.components().z().raw(), -30, 1e-12);
		// At latitude and longitude zero, up, east and north are ECEF x, y and z.
		EXPECT_NEAR(earth.components().x().raw(), 30, 1e-12);
		EXPECT_NEAR(earth.components().y().raw(), 10, 1e-12);
		EXPECT_NEAR(earth.components().z().raw(), 20, 1e-12);
		const Earth rotated = enu;
		EXPECT_NEAR(rotated.components().x().raw(), 9.144, 1e-12);
		EXPECT_NEAR(rotated.components().y().raw(), 3.048, 1e-12);
		EXPECT_NEAR(rotated.components().z().raw(), 6.096, 1e-12);
		EXPECT_EQ((enu * 2).frameData(), old.frameData());
		EXPECT_EQ((ned / 2).frameData(), old.frameData());
		EXPECT_EQ(earth.frameData(), old.frameData());
		EXPECT_EQ(rotated.frameData(), old.frameData());
	}

	TEST(VectorMigration, LocalOffsetsRequireMatchingOriginAndDate)
	{
		const LLA         site(42_deg, -71_deg, 23_m, 2024.5_yr), other(42_deg, -72_deg, 23_m, 2024.5_yr);
		const VecENU      a(3_m, 4_m, 12_m, site, site.date());
		const EastNorthUp here = a;
		const EastNorthUp elsewhere(3_m, 4_m, 12_m, other, other.date());
		const EastNorthUp later(3_m, 4_m, 12_m, site, 2025.5_yr);
		EXPECT_THROW((void) (here + elsewhere), std::logic_error);
		EXPECT_THROW((void) (here + later), std::logic_error);
		// A mismatched point offset also asserts when assertions are enabled.
#ifdef NDEBUG
		ENU origin(site, site.date());
		EXPECT_THROW(origin += elsewhere, std::logic_error);
		EXPECT_THROW(origin -= later, std::logic_error);
#endif
	}
}    // namespace
