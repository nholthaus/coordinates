// SPDX-License-Identifier: MIT
// Independent of coordinates.h, geodesic solvers, the renderer and terrain.
#include "viewport.h"
#include <gtest/gtest.h>

namespace
{
	using namespace units::literals;

	static_assert(MapProjection<Equirectangular> && MapProjection<Mercator> && MapProjection<Orthographic> && MapProjection<Gnomonic>);
	static_assert(!MapProjection<int>);
	static_assert(Equirectangular(15.0_deg).project(0.0_deg, 15.0_deg).easting() == 0.0_m);
	static_assert(Equirectangular().unproject(0.0_m, 0.0_m).latitude().raw() == 0);

	template<class T>
	concept Swappable = requires(const T& viewport, angles::Longitude lon, angles::Latitude lat) { viewport.project(lon, lat); };
	static_assert(!Swappable<Viewport<Equirectangular>>);

	TEST(Viewport, PixelCentresAndLetterboxing)
	{
		const Equirectangular p;
		const Viewport        view(p, p.project(-1.0_deg, -2.0_deg), p.project(1.0_deg, 2.0_deg), 13, 5);
		const auto            nw = view.project(1.0_deg, -2.0_deg);
		const auto            se = view.project(-1.0_deg, 2.0_deg);
		EXPECT_EQ(nw.row, 0);
		EXPECT_EQ(nw.column, 2);
		EXPECT_EQ(se.row, 4);
		EXPECT_EQ(se.column, 10);
		const auto location = view.unproject({1, 5});
		EXPECT_NEAR(location.latitude().raw(), 0.5, 1e-12);
		EXPECT_NEAR(location.longitude().raw(), -0.5, 1e-12);
		for (int row = 0; row < 5; ++row)
			for (int column = 2; column <= 10; ++column)
			{
				const auto pixel = view.project(view.unproject({row, column}));
				EXPECT_EQ(pixel.row, row);
				EXPECT_EQ(pixel.column, column);
			}
		EXPECT_THROW((void) view.unproject({3, 1}), std::out_of_range);
		EXPECT_THROW((void) view.unproject({5, 3}), std::out_of_range);
		EXPECT_THROW((void) view.project(0.0_deg, 3.0_deg), std::out_of_range);
	}

	TEST(Viewport, PreservesProjectionAndRejectsInvalidBounds)
	{
		const Mercator p(180.0_deg);
		const auto     sw = p.project(-20.0_deg, 179.0_deg), ne = p.project(20.0_deg, -179.0_deg);
		const Viewport view(p, ne, sw, 301, 301);
		const auto     centre = view.unproject({150, 150});
		EXPECT_NEAR(centre.latitude().raw(), 0, 1e-12);
		EXPECT_NEAR(std::abs(centre.longitude().raw()), 180, 1e-12);
		EXPECT_EQ(view.project(0.0_deg, -180.0_deg).column, 150);
		EXPECT_THROW((void) Viewport(p, sw, ne, 1, 20), std::invalid_argument);
		EXPECT_THROW((void) Viewport(p, sw, sw, 20, 20), std::invalid_argument);
		EXPECT_THROW((void) Viewport(Mercator{}, sw, ne, 20, 20), std::invalid_argument);
		EXPECT_THROW((void) view.project(90.0_deg, 0.0_deg), std::domain_error);
	}
}    // namespace
