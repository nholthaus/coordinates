// SPDX-License-Identifier: MIT
#include "projection.h"
#include <gtest/gtest.h>

namespace
{
	using namespace coordinates;
	using namespace units::angle;
	using namespace units::length;

	// PROJ via pyproj 3.8.0. Test the independent forward and inverse controls
	// separately. WGS84 ellipsoid unless +R=6378137 is stated.
	template<class Projection>
	void checkHobart(const Projection& projection, double east, double north)
	{
		const PositionGeodetic<WGS84_G1674> hobart(-42.88_deg, 147.33_deg, 300.0_m);
		const auto                          xy = projection.project(hobart);
		EXPECT_NEAR(xy.easting().value(), east, 1e-4);
		EXPECT_NEAR(xy.northing().value(), north, 1e-4);
		const auto p = projection.unproject(meters<>(east), meters<>(north));
		EXPECT_NEAR(p.latitude().template to<degrees<>>().value(), -42.88, 1e-8);
		EXPECT_NEAR(p.longitude().template to<degrees<>>().value(), 147.33, 1e-8);
	}

	TEST(Projection, Australia)
	{
		checkHobart(AzimuthalEquidistant(-27.0_deg, 134.0_deg), 1099707.850610016, -1830749.6548287272);
		checkHobart(Mercator(134.0_deg), 1483888.8122743377, -5264640.070291644);
		checkHobart(WebMercator(), 16400700.578572998, -5293724.4233221635);
		checkHobart(Equirectangular(), 16400700.578572998, -4773379.765215571);    // +proj=eqc +R=6378137
	}
	TEST(Projection, SphericalViews)
	{
		const Stereographic south(Hemisphere::South);
		const auto          pole = south.project(-90.0_deg, 0.0_deg);
		EXPECT_NEAR(pole.easting().value(), 0, 1e-8);
		EXPECT_NEAR(pole.northing().value(), 0, 1e-8);
		// +R=6378137 +lat_0=-27 +lon_0=134
		checkHobart(Orthographic(-27.0_deg, 134.0_deg), 1077581.9325658835, -1802374.3641554795);
		checkHobart(Gnomonic(-27.0_deg, 134.0_deg), 1141208.5218063714, -1908796.8364148638);
		checkHobart(Stereographic(-27.0_deg, 134.0_deg), 1108482.941203826, -1854059.7015877392);
		checkHobart(LambertAzimuthalEqualArea(-27.0_deg, 134.0_deg), 1092923.2315211957, -1828034.374883443);
	}
	TEST(Projection, RegionalGrids)
	{
		checkHobart(TransverseMercator(147.0_deg), 26960.836329134083, -4749441.728689998);
		checkHobart(UTM(55, Hemisphere::South), 526950.0519946045, 5252458.0480014775);
		checkHobart(LambertConformalConic(-27.0_deg, 134.0_deg, -18.0_deg, -36.0_deg), 1117739.158195865, -1822480.6584156307);
		checkHobart(AlbersEqualArea(-27.0_deg, 134.0_deg, -18.0_deg, -36.0_deg), 1121223.8645248981, -1818465.3294975192);
	}
	template<class Projection, class Point>
	concept CanUnproject = requires(const Projection& projection, const Point& p) { projection.unproject(p); };
	template<class Projection, class Point>
	concept CanProject = requires(const Projection& projection, const Point& p) { projection.project(p); };

	TEST(Projection, RejectsMismatchedContext)
	{
		static_assert(!CanUnproject<Mercator, WebMercator::Point>);
		static_assert(!CanProject<Mercator, PositionGeodetic<WGS84_G1674_MSL>>);
		const Mercator local(134.0_deg);
		const auto     p = local.project(0.0_deg, 134.0_deg);
		EXPECT_EQ(p.easting().value(), 0);
		EXPECT_EQ(p.northing().value(), 0);
		EXPECT_NO_THROW((void) Mercator(134.0_deg).unproject(p));
		EXPECT_THROW((void) Mercator().unproject(p), std::invalid_argument);
		const auto equator = UTM(55, Hemisphere::North).project(0.0_deg, 147.0_deg);
		EXPECT_THROW((void) UTM(55, Hemisphere::South).unproject(equator), std::invalid_argument);
		EXPECT_THROW((void) UTM(56, Hemisphere::North).unproject(equator), std::invalid_argument);
	}
	TEST(Projection, RejectsOutsideDomain)
	{
		EXPECT_THROW((void) Mercator().project(90.0_deg, 0.0_deg), std::domain_error);
		EXPECT_THROW((void) WebMercator().project(-90.0_deg, 0.0_deg), std::domain_error);
		EXPECT_THROW((void) Equirectangular().project(91.0_deg, 0.0_deg), std::domain_error);
		EXPECT_THROW((void) AzimuthalEquidistant(0.0_deg, 0.0_deg).project(0.0_deg, 180.0_deg), std::domain_error);
		EXPECT_THROW((void) UTM(61, Hemisphere::North), std::invalid_argument);
		EXPECT_THROW((void) UTM(55, Hemisphere::South).project(1.0_deg, 147.0_deg), std::domain_error);
		const Orthographic view(0.0_deg, 0.0_deg);
		EXPECT_TRUE(view.visible(0.0_deg, 90.0_deg));
		EXPECT_FALSE(view.visible(0.0_deg, 100.0_deg));
		EXPECT_THROW((void) view.project(0.0_deg, 100.0_deg), std::domain_error);
		EXPECT_THROW((void) view.unproject(6400000.0_m, 0.0_m), std::domain_error);
	}
	TEST(Projection, OriginAndSeam)
	{
		const PositionGeodetic<WGS84_G1674> hobart(-42.88_deg, 147.33_deg, 500.0_m);
		const AzimuthalEquidistant          projection(hobart);
		const auto                          p = projection.project(hobart);
		EXPECT_NEAR(p.easting().value(), 0, 1e-8);
		EXPECT_NEAR(p.northing().value(), 0, 1e-8);
		const auto center = projection.unproject(p);
		EXPECT_NEAR(center.latitude().to<degrees<>>().value(), -42.88, 1e-9);
		EXPECT_NEAR(center.longitude().to<degrees<>>().value(), 147.33, 1e-9);
		const auto east = Mercator(179.0_deg).project(0.0_deg, -179.0_deg);
		EXPECT_NEAR(east.easting().value(), 222638.981586547, 1e-5);
	}
}    // namespace
