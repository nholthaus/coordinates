// SPDX-License-Identifier: MIT
#include "mapcanvas.h"
#include <gtest/gtest.h>
#include <tuple>
#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
#	include "dtedTile.h"
#	include "hillshadeCanvas.h"
#endif

namespace
{
	using namespace units::literals;
	using Site = GeographicLocation<WGS84_G1674>;

	// A north-up test tile with one-degree posting, including both date-line columns.
	struct Global
	{
		Image blank() const
		{
			return Image(181, 361);
		}
		Pixel project(degrees<> lat, degrees<> lon) const
		{
			return {90 - static_cast<int>(std::lround(lat.value())), 180 + static_cast<int>(std::lround(lon.value()))};
		}
	};

	static_assert(!std::constructible_from<MapCanvas<Global>, Global&&>);

	bool red(const Image& image, int row, int column)
	{
		const auto* p = image.rgb().data() + 3 * (row * image.columns() + column);
		return p[0] == 255 && p[1] == 0 && p[2] == 0;
	}

	TEST(MapCanvas, GeographicOverlaysAndSeams)
	{
		const Global tile;
		MapCanvas    frame(tile);
		const Site   a(10.0_deg, -20.0_deg), b(10.0_deg, 0.0_deg), c(-15.0_deg, 0.0_deg);
		frame.plot(a, Color::Red);
		EXPECT_TRUE(red(frame.image(), 80, 160));
		EXPECT_FALSE(red(frame.image(), 80, 161));
		frame.marker(b, 2, Color::Red);
		EXPECT_TRUE(red(frame.image(), 82, 180));
		EXPECT_FALSE(red(frame.image(), 83, 180));
		frame.drawTrack(std::array{a, b, c}, Color::Red);
		EXPECT_TRUE(red(frame.image(), 80, 170));
		EXPECT_TRUE(red(frame.image(), 104, 180));
		EXPECT_FALSE(red(frame.image(), 93, 170));
		frame.drawRay(Site(0.0_deg, 179.0_deg), Site(0.0_deg, -179.0_deg), Color::Red);
		EXPECT_TRUE(red(frame.image(), 90, 0));
		EXPECT_TRUE(red(frame.image(), 90, 360));
		EXPECT_FALSE(red(frame.image(), 90, 50));
		EXPECT_THROW(frame.marker(a, -1, Color::Red), std::invalid_argument);
		EXPECT_THROW(frame.plot(Site(95.0_deg, 0.0_deg), Color::Red), std::invalid_argument);
	}

	TEST(MapCanvas, WingIndicatesSignedBankAndNoseFollowsHeading)
	{
		const Global tile;
		const Site   centre(0.0_deg, 0.0_deg);
		// A 14 px right wing rotates clockwise from horizontal. Compare independently
		// rounded endpoints. The nose must stay pointed north as the bank changes.
		for (auto [bank, row, col] :
		     std::array{std::tuple{-30.0_deg, 83, 192}, std::tuple{0.0_deg, 90, 194}, std::tuple{5.0_deg, 91, 194}, std::tuple{30.0_deg, 97, 192}})
		{
			MapCanvas frame(tile);
			frame.drawAircraft(centre, 0.0_deg, bank, Color::Red);
			EXPECT_TRUE(red(frame.image(), row, col));
			EXPECT_FALSE(red(frame.image(), row + 1, col));
			EXPECT_TRUE(red(frame.image(), 74, 182));
			EXPECT_FALSE(red(frame.image(), 106, 180));
		}
		MapCanvas east(tile);
		east.drawAircraft(centre, 90.0_deg, 0.0_deg, Color::Red);
		EXPECT_TRUE(red(east.image(), 92, 196));
		EXPECT_TRUE(red(east.image(), 104, 180));
		EXPECT_FALSE(red(east.image(), 90, 164));
	}

#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
	TEST(MapCanvas, TerrainRenderingIsRepeatableAndFramesAreIndependent)
	{
		DTEDTile tile("resources/w115_n37.dt2");
		ASSERT_TRUE(tile.load());
		const HillshadeCanvas terrain(&tile, 120.0_arcsec), repeat(&tile, 120.0_arcsec);
		ASSERT_EQ(terrain.base().rgb(), repeat.base().rgb());
		MapCanvas   frame(terrain);
		const Site  centre(37.5_deg, -114.5_deg);
		const Pixel middle{(terrain.rows() - 1) / 2, (terrain.columns() - 1) / 2};
		frame.drawRay(Site(37.5_deg, -116.0_deg), Site(37.5_deg, -113.0_deg), Color::Red);
		EXPECT_TRUE(red(frame.image(), middle.row, middle.column));
		EXPECT_TRUE(red(frame.image(), middle.row, 0));
		EXPECT_TRUE(red(frame.image(), middle.row, terrain.columns() - 1));
		EXPECT_FALSE(red(terrain.base(), middle.row, middle.column));
		auto next = frame;
		next.marker(centre, 2, Color::Red);
		EXPECT_TRUE(red(next.image(), middle.row - 2, middle.column));
		EXPECT_FALSE(red(frame.image(), middle.row - 2, middle.column));
	}
#endif
}    // namespace
