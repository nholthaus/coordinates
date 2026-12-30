// SPDX-License-Identifier: MIT
#include "map.h"
#include "dtedTile.h"
#include "shoreline.h"
#include <gtest/gtest.h>

namespace
{
	using namespace units::literals;

	template<class P>
	void checkWorld(const P& projection, double x, double y, double tolerance = 0.01)
	{
		const LLA  hobart(-42.88_deg, 147.33_deg, 0.0_m);
		const auto point = projection.project(hobart);
		EXPECT_NEAR(point.easting().value(), x, tolerance);
		EXPECT_NEAR(point.northing().value(), y, tolerance);
		for (int lat = -80; lat <= 80; lat += 10)
			for (int lon = -175; lon <= 175; lon += 25)
			{
				const auto result = projection.unproject(projection.project(degrees<>(lat), degrees<>(lon)));
				EXPECT_NEAR(result.latitude().template to<degrees<>>().value(), lat, 1e-8);
				EXPECT_NEAR(result.longitude().template to<degrees<>>().value(), lon, 1e-8);
			}
		EXPECT_THROW((void) projection.unproject(0.0_m, 30000000.0_m), std::domain_error);
	}

	TEST(WorldMaps, IndependentControlsAndRoundTrips)
	{
		// PROJ +R=6378137, with Winkel Tripel lat_1 = acos(2/pi). Robinson interpolation varies by implementation.
		checkWorld(Sinusoidal{}, 12018113.08752, -4773379.76522);
		checkWorld(Mollweide{}, 12169246.60734, -5108701.11984);
		checkWorld(EqualEarth{}, 12290563.23768, -5258262.73819);
		checkWorld(WinkelTripel{}, 11468803.1833, -5409829.822, 0.1);
		checkWorld(Robinson{}, 12630022.82597, -4581578.20843, 2000);
	}

	TEST(MapDrawing, NoFalseLineAcrossTheDateLine)
	{
		const std::array track{LLA(0.0_deg, 179.0_deg, 0.0_m), LLA(0.0_deg, -179.0_deg, 0.0_m)};
		Map              map(Equirectangular{});
		const auto&      p = map.projection();
		map.fit(p.project(-25.0_deg, -180.0_deg), p.project(25.0_deg, 180.0_deg));
		map.draw(track, Color::Red);
		const auto image = map.image(721, 101);
		const auto green = [&](int col)
		{
			return image.rgb()[3 * (50 * 721 + col) + 1];
		};
		EXPECT_EQ(green(0), 0);
		EXPECT_EQ(green(360), 255);
		EXPECT_EQ(green(720), 0);
		Map pacific(Equirectangular(180.0_deg));
		pacific.draw(track);
		EXPECT_EQ(pacific.image(101, 101).rgb()[3 * (50 * 101 + 50)], 0);
	}

	TEST(MapDrawing, OverlayLeavesExtentFixed)
	{
		const std::array track{LLA(-1.0_deg, -1.0_deg, 0.0_m), LLA(1.0_deg, 1.0_deg, 0.0_m)};
		Map              map(Equirectangular{});
		map.draw(track);
		const auto before = map.image(101, 101);
		map.draw(std::array{LLA(40.0_deg, 30.0_deg, 0.0_m), LLA(80.0_deg, 100.0_deg, 0.0_m)}, Color::Red);
		EXPECT_EQ(before.rgb(), map.image(101, 101).rgb());
		EXPECT_THROW((void) map.image(-1, 1), std::invalid_argument);
		const auto other = Equirectangular(20.0_deg);
		EXPECT_THROW(map.fit(other.project(track[0]), other.project(track[1])), std::invalid_argument);
	}

	TEST(MapDrawing, ViewportKeepsTheDrawnExtent)
	{
		Map map(Equirectangular{});
		EXPECT_THROW((void) map.viewport(101, 101), std::logic_error);
		const auto& p = map.projection();
		map.fit(p.project(-1.0_deg, -2.0_deg), p.project(1.0_deg, 2.0_deg));
		const LLA site(0.4_deg, 1.0_deg, 3.0_m);
		map.draw(std::array{site}, Color::Red);
		const auto view = map.viewport(101, 101);
		const auto pixel = view.project(site);
		EXPECT_EQ(pixel.row, 40);
		EXPECT_EQ(pixel.column, 75);
		const auto image = map.image(101, 101);
		EXPECT_EQ(image.rgb()[3 * (pixel.row * 101 + pixel.column) + 1], 0);
		map.fit(p.project(-1.0_deg, 5.0_deg), p.project(1.0_deg, 7.0_deg));
		EXPECT_EQ(view.project(site).column, 75);
		EXPECT_THROW((void) map.viewport(101, 101).project(site), std::out_of_range);
	}

	TEST(MapDrawing, ClipAtHorizon)
	{
		Map         map(Orthographic(0.0_deg, 0.0_deg));
		const auto& p = map.projection();
		map.fit(p.project(-45.0_deg, 0.0_deg), p.project(45.0_deg, 90.0_deg));
		map.draw(std::array{LLA(0.0_deg, 0.0_deg, 0.0_m), LLA(0.0_deg, 140.0_deg, 0.0_m)});
		const auto image = map.image(101, 101);
		EXPECT_EQ(image.rgb()[3 * (50 * 101 + 50)], 0);
	}

#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
	TEST(MapDrawing, TerrainAndVectorSharePixel)
	{
		DTEDTile tile("resources/w115_n37.dt2");
		ASSERT_TRUE(tile.load());
		const HillshadeCanvas terrain(&tile, 120.0_arcsec);
		Map                   map(Equirectangular{});
		const auto&           p = map.projection();
		map.fit(p.project(37.0_deg, -115.0_deg), p.project(38.0_deg, -114.0_deg));
		const auto raster   = map.image(101, 101, terrain);
		const auto midpoint = terrain.project(37.5_deg, -114.5_deg);
		const auto offset   = 3 * (midpoint.row * terrain.columns() + midpoint.column);
		for (int i = 0; i < 3; ++i)
			EXPECT_EQ(raster.rgb()[3 * 5100 + i], terrain.base().rgb()[offset + i]);
		map.draw(std::array{LLA(37.5_deg, -114.5_deg, 0.0_m)}, Color::Red);
		const auto overlay = map.image(101, 101, terrain);
		EXPECT_EQ(overlay.rgb()[3 * 5100], 255);
		EXPECT_EQ(overlay.rgb()[3 * 5100 + 1], 0);
	}
	// Compare every pixel with the original scalar inverse, including off-tile pixels
	// and letterboxing. A point round trip alone cannot detect axis mix-ups here.
	template<class P>
	void compareTerrain(const P& projection, const HillshadeCanvas& terrain)
	{
		const auto                sw = projection.project(36.9_deg, -115.1_deg);
		const auto                ne = projection.project(38.1_deg, -113.9_deg);
		const cartography::Bounds bounds{sw.easting().value(), sw.northing().value(), ne.easting().value(), ne.northing().value()};
		constexpr int             width = 325, height = 229;
		const cartography::Page   page(bounds, width - 1, height - 1, 0);
		Map                       map(projection);
		map.fit(sw, ne);
		const auto  actual = map.image(width, height, terrain);
		Image       expected(height, width);
		const auto& rgb = terrain.base().rgb();
		for (int row = 0; row < height; ++row)
			for (int col = 0; col < width; ++col)
			{
				const cartography::Offset xy{(col - page.x) / page.scale, (page.height - row - page.y) / page.scale};
				if (!bounds.contains(xy))
					continue;
				const auto pixel = terrain.project(projection.unproject(meters<>(xy.east), meters<>(xy.north)));
				if (pixel.row < 0 || pixel.row >= terrain.rows() || pixel.column < 0 || pixel.column >= terrain.columns())
					continue;
				const auto offset = 3 * (pixel.row * terrain.columns() + pixel.column);
				expected.plot({row, col}, {rgb[offset], rgb[offset + 1], rgb[offset + 2]});
			}
		EXPECT_EQ(actual.rgb(), expected.rgb());
	}
	TEST(MapDrawing, ParallelTerrainMatchesScalarInverse)
	{
		DTEDTile tile("resources/w115_n37.dt2");
		ASSERT_TRUE(tile.load());
		const HillshadeCanvas terrain(&tile, 60.0_arcsec);
		compareTerrain(Mercator(35.0_deg), terrain);
		compareTerrain(WebMercator(-114.5_deg), terrain);
		compareTerrain(Equirectangular(-114.0_deg, 37.0_deg), terrain);
		compareTerrain(Orthographic(37.5_deg, -114.5_deg), terrain);
	}

#endif
}    // namespace
