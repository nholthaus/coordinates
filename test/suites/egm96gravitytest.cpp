// SPDX-License-Identifier: MIT
#include <egm96gravity.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <concepts>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <tuple>

namespace
{
	namespace fs = std::filesystem;
	using namespace units::literals;
	using units::angle::degrees;
	using units::angle::radians;
	using units::length::feet;
	using units::length::meters;
	using Wgs  = datums::WGS84_G1674;
	using Site = PositionGeodetic<Wgs>;

	class GravityCoefficients : public ::testing::Test
	{
	protected:
		fs::path file;

		void SetUp() override
		{
			const auto name = "coordinates-egm96-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
			const auto directory = fs::temp_directory_path() / name;
			ASSERT_TRUE(fs::create_directory(directory));
			file = directory / "synthetic.gfc";
		}

		void TearDown() override
		{
			if (file.empty())
				return;
			fs::remove(file);
			fs::remove(file.parent_path());
		}

		// Synthetic fully normalized field, with the same header and absent degree one as ICGEM EGM96.
		// Keep degree two and the last harmonic so a truncated evaluation cannot pass the equator check.
		void write(bool omitOne = false) const
		{
			std::ofstream out(file);
			out.exceptions(std::ios::badbit | std::ios::failbit);
			out << R"(product_type                gravity_field
modelname                   EGM96
earth_gravity_constant      0.3986004415E+15
radius                      0.6378136300E+07
max_degree                     360
errors                      formal
tide_system                 tide_free

key    L    M         C                   S              sigma C         sigma S
end_of_head =========================================================================
gfc 0 0 1 0 0 0
gfc 2 0 -4e-4 0 0 0
gfc 2 1 3e-6 -5e-6 0 0
gfc 2 2 -2e-6 7e-6 0 0
)";
			for (int n = 3; n <= 360; ++n)
				for (int m = 0; m <= n; ++m)
				{
					if (omitOne && n == 123 && m == 7)
						continue;
					out << "gfc " << n << ' ' << m << (m == 360 ? " 1e-9 -2e-9 0 0\n" : " 0 0 0 0\n");
				}
			out.close();
		}
	};

	TEST_F(GravityCoefficients, rejectsMissingFile)
	{
		EXPECT_THROW((void)EGM96Gravity{file}, std::runtime_error);
	}

	TEST_F(GravityCoefficients, rejectsAnOmittedInteriorHarmonic)
	{
		write(true);
		EXPECT_THROW((void)EGM96Gravity{file}, std::runtime_error);
	}

	TEST_F(GravityCoefficients, normalizedFieldAtEquatorAndPoles)
	{
		write();
		const EGM96Gravity model{file};
		constexpr double gm = 398600441500000.0, radius = 6378136.3, omega = 7.292115e-5;
		constexpr double a = 6378137.0, b = a * (1 - 1 / 298.257223563);
		constexpr double c20 = -4e-4, c21 = 3e-6, s21 = -5e-6, c22 = -2e-6, s22 = 7e-6;
		constexpr double c360 = 1e-9, s360 = -2e-9;
		constexpr double tolerance = 1e-10; // m/s²

		// At zero latitude Pbar(n,n)² = 2(2n+1) (2n-1)!! / (2n)!!. This finite product
		// avoids factorial overflow and uses no associated Legendre recurrence.
		double squared = 2 * (2 * 360 + 1);
		for (int n = 1; n <= 360; ++n)
			squared *= (2.0 * n - 1) / (2.0 * n);

		const PositionGeodetic<Wgs, radians, feet> site(0_rad, 0_rad, 100_ft, 2024.25_yr);
		const auto local = site.gravityVector(model);
		EXPECT_EQ(local.vector(), gravityVector(site, model).vector());
		static_assert(std::same_as<decltype(local), const AccelerationVector<NEDFrame<Wgs>>>);
		const auto [north, east, down] = local.vector();
		const double r = a + 30.48;
		const double g = gm / (r * r);
		const double g2 = g * std::pow(radius / r, 2);
		const double last = g * std::pow(radius / r, 360) * std::sqrt(squared);
		// Differentiate the explicit degree-two polynomial at x=r, y=z=0.
		EXPECT_NEAR(std::sqrt(15.0) * g2 * c21, north.raw(), tolerance);
		EXPECT_NEAR(std::sqrt(15.0) * g2 * s22 + 360 * last * s360, east.raw(), tolerance);
		EXPECT_NEAR(g - omega * omega * r + 1.5 * g2 * (std::sqrt(15.0) * c22 - std::sqrt(5.0) * c20)
		            + 361 * last * c360, down.raw(), tolerance);
		EXPECT_NEAR(30.48, std::get<2>(local.frameData().origin).raw(), 1e-12);
		EXPECT_EQ(site.date(), local.date());

#if defined(COORDINATES_ENABLE_EGM96) && COORDINATES_ENABLE_EGM96
		// EGM96 undulation at (0°, 0°) is +17.162 m. The 100 ft ellipsoidal site is 13.318 m MSL.
		const PositionGeodetic<datums::WGS84_G1674_MSL> msl(0_deg, 0_deg, 13.318_m, site.date());
		const auto corrected = gravityVector(msl, model);
		EXPECT_NEAR(north.raw(), corrected.components().x().raw(), tolerance);
		EXPECT_NEAR(east.raw(), corrected.components().y().raw(), tolerance);
		EXPECT_NEAR(down.raw(), corrected.components().z().raw(), tolerance);
		EXPECT_EQ(FrameData(msl.point(), msl.date()), corrected.frameData());
#endif

		// Differentiate the degree-two Cartesian potential at 45 N, 30 E, 100 ft.
		// The final order is negligible here (cos(geocentric latitude)^360 < 1e-52).
		const auto oblique = gravityVector(PositionGeodetic<Wgs, radians, feet>(radians<>(45_deg), radians<>(30_deg), 100_ft), model);
		EXPECT_NEAR(0.002678736702094, oblique.components().x().raw(), tolerance);
		EXPECT_NEAR(-0.000015152243231, oblique.components().y().raw(), tolerance);
		EXPECT_NEAR(9.807658442930151, oblique.components().z().raw(), tolerance);

		// At longitude zero the order-one terms survive in the horizontal gradient
		// at each pole. Only the east component changes sign across the poles.
		const double polar = gm / (b * b);
		const double polar2 = polar * std::pow(radius / b, 2);
		for (double sign : {-1.0, 1.0})
		{
			SCOPED_TRACE(sign);
			const auto pole = gravityVector(Site(degrees<>(sign * 90), 0_deg, 0_m), model);
			const auto [n, e, d] = pole.vector();
			EXPECT_NEAR(-std::sqrt(15.0) * polar2 * c21, n.raw(), tolerance);
			EXPECT_NEAR(sign * std::sqrt(15.0) * polar2 * s21, e.raw(), tolerance);
			EXPECT_NEAR(polar + 3 * std::sqrt(5.0) * polar2 * c20, d.raw(), tolerance);
		}
	}

#if defined(COORDINATES_TEST_EGM96_FILE)
	TEST(Egm96Gravity, geographicLibControls)
	{
		// GeographicLib 2.5 Gravity, EGM96 degree/order 360, model GM 398600441500000 m³/s²
		// and radius 6378136.3 m to match ICGEM. Retain ENU order and upward sign here.
		struct Control { double lat, lon, height, east, north, up; };
		constexpr Control controls[]{
			{       0,         0,        0, -0.0000181421081202,  0.0000077544686159, -9.7803686705204527},
			{       0,        90,        0,  0.0004131875439269, -0.0001952978296308, -9.7798883444713756},
			{       0,       180,        0, -0.0000758306198823, -0.0000760640914634, -9.7804682695243823},
			{       0,       -90,     1000,  0.0000353435150948,  0.0001082340281746, -9.7772960099862569},
			{   0.001,   179.999,       10, -0.0000759465369486, -0.0000764496268795, -9.7804373025792035},
			{      10,        20,      100, -0.0001521730095244,  0.0002436295583248, -9.7814730275687598},
			{ 27.9881,    86.925,     8848, -0.0002092131950149,  0.0008381117725351, -9.7664457533940663},
			{      40,       -75,        0,  0.0001038632834784, -0.0000522235844578, -9.8016761508938313},
			{ 42.3601,  -71.0589,       50,  0.0001277571732388,  0.0001979778178995, -9.8036425321681850},
			{      45,         0,        0,  0.0001413687839045, -0.0000034926502481, -9.8060850122152594},
			{      45,        45,     1000, -0.0003538946928567, -0.0000188500683640, -9.8028379448235476},
			{      45,        90,    10000,  0.0002074209464748,  0.0003744482756298, -9.7747118205021906},
			{     -45,       120,     2500, -0.0000050418339317, -0.0000669028594089, -9.7983452557540698},
			{-33.8688,  151.2093,      100, -0.0001621582939708,  0.0003583017141553, -9.7965738243824880},
			{     -42,       147,  1009.53, -0.0001408069768463,  0.0000881352645559, -9.8007316313035933},
			{     -30,       -60,     -300, -0.0001135305076163,  0.0000718737359975, -9.7942315379335962},
			{      60,       120,   100000,  0.0002611766235487, -0.0007683716444058, -9.5176392723912429},
			{  89.999,       120,       20, -0.0000166903868556,  0.0000932856302367, -9.8320200565751623},
			{      90,         0,        0, -0.0000727427144884, -0.0000612153062166, -9.8320815448832395},
			{      90,        90,     1000, -0.0000631264476612,  0.0000723120393326, -9.8290042748731103},
			{     -90,         0,        0,  0.0000101968573064,  0.0000911190134290, -9.8320373516380695},
			{     -90,      -120,      100,  0.0000738528254167, -0.0000545560862894, -9.8317276013400257},
			{       0,         0,   400000, -0.0000244559535468,  0.0000286050529806, -8.6524676219314891},
			{      30,        60, 20200000, -0.0000002331825275, -0.0608620007010183, -0.4584933835097590},
		};
		const EGM96Gravity model{fs::path{COORDINATES_TEST_EGM96_FILE}};
		for (const auto& p : controls)
		{
			SCOPED_TRACE(::testing::Message() << p.lat << ", " << p.lon << ", " << p.height);
			const Site site(degrees<>(p.lat), degrees<>(p.lon), meters<>(p.height), 2025.5_yr);
			const auto local = site.gravityVector(model);
			const auto [n, e, d] = local.vector();
			EXPECT_NEAR(p.north, n.raw(), 1e-10);
			EXPECT_NEAR(p.east, e.raw(), 1e-10);
			EXPECT_NEAR(-p.up, d.raw(), 1e-10);
			EXPECT_EQ(FrameData(site.point(), site.date()), local.frameData());

			const PositionGeodetic<Wgs, radians, feet> mixed(radians<>(degrees<>(p.lat)), radians<>(degrees<>(p.lon)),
			                                                 feet<>(meters<>(p.height)), site.date());
			const auto converted = gravityVector(mixed, model);
			EXPECT_NEAR(p.north, converted.components().x().raw(), 1e-10);
			EXPECT_NEAR(p.east, converted.components().y().raw(), 1e-10);
			EXPECT_NEAR(-p.up, converted.components().z().raw(), 1e-10);
			EXPECT_NEAR(p.lat, std::get<0>(converted.frameData().origin).raw(), 1e-12);
			EXPECT_NEAR(p.lon, std::get<1>(converted.frameData().origin).raw(), 1e-12);
		}
	}
#endif
}
