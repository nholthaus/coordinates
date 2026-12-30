// SPDX-License-Identifier: MIT
#include "fields.h"

#include <gtest/gtest.h>
#include <limits>

namespace
{
	using namespace units::literals;
	using units::angle::degrees;
	using units::angle::radians;
	using units::length::meters;
	using units::length::feet;
	using heights::Geometric;
	using heights::Geopotential;
	using Wgs = datums::WGS84_G1674;
	using Site = PositionGeodetic<Wgs>;

	template<class T>
	concept HasGravity = requires(T site) { normalGravity(site); gravityVector(site); };

	template<class T>
	concept HasAtmosphere = requires(T altitude) { standardAtmosphere(altitude); };

	static_assert(HasGravity<Site> && !HasGravity<PositionGeodetic<datums::NAD83>> && !HasGravity<PositionECEF<Wgs>>);
	static_assert(HasAtmosphere<Geometric> && HasAtmosphere<Geopotential>);
	static_assert(!HasAtmosphere<double> && !HasAtmosphere<meters<>>);
	static_assert(!HasAtmosphere<heights::Ellipsoidal> && !HasAtmosphere<heights::Orthometric>);
	template<class P>
	concept MemberGravity = requires(const P& p) { p.normalGravity(); p.gravityVector(); };
	static_assert(MemberGravity<Site> && !MemberGravity<PositionECEF<Wgs>>);
	static_assert(Site{}.normalGravity() == normalGravity(Site{}));
	static_assert(Site{}.gravityVector().down() == normalGravity(Site{}));
	static_assert(std::same_as<decltype(normalGravity(Site{})), units::acceleration::meters_per_second_squared<>>);
	static_assert(std::same_as<decltype(gravityVector(Site{})), AccelerationVector<NEDFrame<Wgs>>>);

	TEST(Fields, normalGravityOnEllipsoid)
	{
		// NGA.STND.0036, table 3.6. Independent surface and 1 km checks at 50 degrees from AHRS WGS.
		constexpr Site equator(0_deg, 0_deg, 0_m);
		constexpr auto down = gravityVector(equator);
		static_assert(down.components().z().raw() == 9.7803253359);
		constexpr auto elevated = normalGravity(Site(50_deg, 4_deg, 1_km));
		static_assert(elevated.raw() > 9.8076176838 && elevated.raw() < 9.8076176840);
		EXPECT_NEAR(9.7803253359, normalGravity(equator).raw(), 1e-10);
		EXPECT_NEAR(9.8321849379, normalGravity(Site(90_deg, 0_deg, 0_m)).raw(), 1e-10);
		EXPECT_NEAR(9.8321849379, normalGravity(Site(-90_deg, 90_deg, 0_m)).raw(), 1e-10);
		EXPECT_NEAR(9.8107021356, normalGravity(Site(50_deg, 4_deg, 0_m)).raw(), 1e-10);
		EXPECT_NEAR(9.8076176839, normalGravity(Site(-50_deg, 4_deg, 1_km)).raw(), 1e-10);
		EXPECT_GT(normalGravity(Site(0_deg, 0_deg, -100_m)).raw(), normalGravity(equator).raw());
	}

	TEST(Fields, gravityVectorUsesLocalDown)
	{
		const PositionGeodetic<Wgs, radians, feet> site(0_rad, radians<>(90_deg), 100_ft, 2023.5_yr);
		const auto down = gravityVector(site);
		EXPECT_DOUBLE_EQ(0, down.components().x().raw());
		EXPECT_DOUBLE_EQ(0, down.components().y().raw());
		EXPECT_NEAR(normalGravity(Site(0_deg, 90_deg, 30.48_m)).raw(), down.components().z().raw(), 1e-12);
		EXPECT_EQ(site.date(), down.date());
		EXPECT_NEAR(90, std::get<1>(down.frameData().origin).raw(), 1e-12);
		EXPECT_NEAR(30.48, std::get<2>(down.frameData().origin).raw(), 1e-12);
		const AccelerationVector<ECEFFrame<horizontalDatums::WGS84_G1674>> ecef = down;
		EXPECT_NEAR(0, ecef.components().x().raw(), 1e-12);
		EXPECT_NEAR(-down.components().z().raw(), ecef.components().y().raw(), 1e-12);
		EXPECT_NEAR(0, ecef.components().z().raw(), 1e-12);
		EXPECT_EQ(site.date(), ecef.date());
	}

	TEST(Fields, orthometricHeightConvertedOnlyForGravity)
	{
		struct RaisedGeoid
		{
			using reference_ellipsoid = ellipsoids::WGS84;
			static meters<> undulation(degrees<>, degrees<>) { return 32_m; }
		};
		using Raised = Datum<horizontalDatums::WGS84_G1674, RaisedGeoid>;
		const PositionGeodetic<Raised> site(50_deg, 0_deg, 968_m, 2024_yr);
		const auto down = gravityVector(site);
		EXPECT_NEAR(9.8076176839, down.components().z().raw(), 1e-10);
		EXPECT_EQ(site.point(), down.frameData().origin);
		EXPECT_EQ(site.date(), down.date());
	}

	TEST(Fields, altitudeConventions)
	{
		constexpr auto top = geopotentialAltitude(Geometric{86_km});
		static_assert(top.raw() > 84852.04 && top.raw() < 84852.05);
		EXPECT_NEAR(86000, geometricAltitude(top).raw(), 1e-9);
		EXPECT_NEAR(11019.07, geometricAltitude(Geopotential{11_km}).raw(), 0.01);
		EXPECT_NEAR(216.65, standardAtmosphere(Geopotential{11_km}).temperature.raw(), 1e-10);
		EXPECT_NEAR(216.774, standardAtmosphere(Geometric{11_km}).temperature.raw(), 0.001);
		EXPECT_NEAR(216.65, standardAtmosphere(Geometric{40000_ft}).temperature.raw(), 1e-10);
	}

	TEST(Fields, seaLevel)
	{
		constexpr auto air = standardAtmosphere(Geometric{0_m});
		static_assert(air.temperature.raw() == 288.15 && air.pressure.raw() == 101325);
		EXPECT_NEAR(1.225, air.density.raw(), 1e-6);
		EXPECT_NEAR(340.294, air.speedOfSound.raw(), 1e-3);
	}

	TEST(Fields, geopotentialLayerPressures)
	{
		// NASA 20050207438, standard-atmosphere base pressures plus the 30 km stratosphere check.
		struct Reference { double h, temperature, pressure; };
		constexpr Reference controls[]{
			{11000, 216.65, 22632.06}, {20000, 216.65, 5474.89}, {30000, 226.65, 1171.87},
			{32000, 228.65, 868.02}, {47000, 270.65, 110.91}, {51000, 270.65, 66.94}, {71000, 214.65, 3.96}
		};
		for (auto [h, t, p] : controls)
		{
			SCOPED_TRACE(h);
			const auto air = standardAtmosphere(Geopotential(h));
			EXPECT_NEAR(t, air.temperature.raw(), 1e-10);
			EXPECT_NEAR(p, air.pressure.raw(), 0.005);
			const auto below = standardAtmosphere(Geopotential(h - 1e-5));
			const auto above = standardAtmosphere(Geopotential(h + 1e-5));
			EXPECT_NEAR(air.pressure.raw(), below.pressure.raw(), air.pressure.raw() * 2e-9);
			EXPECT_NEAR(air.pressure.raw(), above.pressure.raw(), air.pressure.raw() * 2e-9);
			EXPECT_GT(below.pressure.raw(), air.pressure.raw());
			EXPECT_LT(above.pressure.raw(), air.pressure.raw());
		}
	}

	TEST(Fields, geometricProfile)
	{
		// Independent SI data, PDAS "Table of the U.S. Standard Atmosphere 1976", table 1.
		struct Reference { double z, temperature, pressure, density, sound; };
		constexpr Reference controls[]{
			{5000, 255.676, 54048, 0.73643, 320.55}, {15000, 216.650, 12112, 0.19476, 295.07},
			{25000, 221.552, 2549.2, 0.040084, 298.39}, {40000, 250.350, 287.14, 0.0039957, 317.19},
			{50000, 270.650, 79.779, 0.0010269, 329.80}, {60000, 247.021, 21.959, 0.00030968, 315.07},
			{80000, 198.639, 1.0525, 1.8458e-5, 282.54}
		};
		for (auto [z, temperature, pressure, density, sound] : controls)
		{
			SCOPED_TRACE(z);
			const auto air = standardAtmosphere(Geometric(z));
			EXPECT_NEAR(temperature, air.temperature.raw(), 0.001);
			EXPECT_NEAR(pressure, air.pressure.raw(), pressure * 5e-5);
			EXPECT_NEAR(density, air.density.raw(), density * 5e-5);
			EXPECT_NEAR(sound, air.speedOfSound.raw(), 0.01);
		}
	}

	TEST(Fields, molecularWeightAtTheTop)
	{
		// USSA 1976 table 8. Pressure, density and sound use molecular-scale temperature.
		constexpr auto top = standardAtmosphere(Geometric{86_km});
		EXPECT_NEAR(186.8673, top.temperature.raw(), 0.0002);
		EXPECT_NEAR(0.37338, top.pressure.raw(), 0.00001);
		EXPECT_NEAR(6.958e-6, top.density.raw(), 1e-9);
		EXPECT_NEAR(274.10, top.speedOfSound.raw(), 0.01);
		const auto air = standardAtmosphere(Geometric{85250_m});
		const double tm = air.pressure.raw() / (air.density.raw() * (8314.32 / 28.9644));
		EXPECT_NEAR((0.999694 + 0.999641) / 2, air.temperature.raw() / tm, 1e-12);
	}

	TEST(Fields, constantEvaluationAgreesWithRuntime)
	{
		constexpr std::array heights{1.0, 11000.0, 18000.0, 31000.0, 46000.0, 50000.0, 70000.0, 80500.0, 86000.0};
		constexpr auto samples = []<std::size_t N>(const std::array<double, N>& z) {
			std::array<Atmosphere, N> results{};
			for (std::size_t i = 0; i < z.size(); ++i)
				results[i] = standardAtmosphere(Geometric(z[i]));
			return results;
		}(heights);
		for (std::size_t i = 0; i < heights.size(); ++i)
		{
			SCOPED_TRACE(heights[i]);
			const auto air = standardAtmosphere(Geometric(heights[i]));
			EXPECT_NEAR(samples[i].temperature.raw(), air.temperature.raw(), 1e-10);
			EXPECT_NEAR(samples[i].pressure.raw(), air.pressure.raw(), air.pressure.raw() * 1e-13);
			EXPECT_NEAR(samples[i].density.raw(), air.density.raw(), air.density.raw() * 1e-13);
			EXPECT_NEAR(samples[i].speedOfSound.raw(), air.speedOfSound.raw(), 1e-10);
		}
	}

	TEST(Fields, rejectsInvalidInputs)
	{
		constexpr double nan = std::numeric_limits<double>::quiet_NaN();
		constexpr double inf = std::numeric_limits<double>::infinity();
		EXPECT_THROW((void)standardAtmosphere(Geometric{-1_m}), std::out_of_range);
		EXPECT_THROW((void)standardAtmosphere(Geometric{86001_m}), std::out_of_range);
		EXPECT_THROW((void)standardAtmosphere(Geopotential{86_km}), std::out_of_range);
		EXPECT_THROW((void)standardAtmosphere(Geopotential(nan)), std::out_of_range);
		EXPECT_THROW((void)standardAtmosphere(Geometric(inf)), std::out_of_range);
		EXPECT_THROW((void)geometricAltitude(Geopotential{6356766_m}), std::out_of_range);
		EXPECT_THROW((void)geopotentialAltitude(Geometric{-6356766_m}), std::out_of_range);
		EXPECT_THROW((void)normalGravity(Site(91_deg, 0_deg, 0_m)), std::out_of_range);
		EXPECT_THROW((void)normalGravity(Site(0_deg, degrees<>(nan), 0_m)), std::out_of_range);
		EXPECT_THROW((void)normalGravity(Site(0_deg, 0_deg, meters<>(nan))), std::out_of_range);
	}
}
