// SPDX-License-Identifier: MIT
#include "contours.h"
#include "map.h"
#include <gtest/gtest.h>

namespace
{
	using namespace units::literals;

	TEST(Contours, SignedLevelsInterpolateAtFractionalPostIndices)
	{
		int reads = 0;
		const ElevationGrid grid(3, 2, [&](int x, int)
		{
			++reads;
			return 10_ft * x - 11_ft;
		});
		std::vector<ContourSegment> lines;
		grid.contours(5_ft, [&](auto s) { lines.push_back(s); });
		EXPECT_EQ(6, reads);
		ASSERT_EQ(4u, lines.size());
		for (int i = 0; i < 4; ++i)
		{
			const auto& s = lines[i];
			EXPECT_NEAR(units::feet<>(s.level).raw(), 5 * (i - 2), 1e-12);
			EXPECT_NEAR(s.a.x, 0.1 + 0.5 * i, 1e-12);
			EXPECT_NEAR(s.b.x, s.a.x, 1e-12);
			EXPECT_EQ(s.a.y, 0);
			EXPECT_EQ(s.b.y, 1);
		}
	}

	TEST(Contours, ExactPostsAndFlatAreas)
	{
		const auto ramp = [](int x, int) { return (x - 1) * 1_m; };
		int count = 0;
		ElevationGrid(3, 3, ramp).contours(10_m, [&](auto s)
		{
			EXPECT_EQ(0_m, s.level);
			EXPECT_EQ(s.a.x, 1);
			EXPECT_EQ(s.b.x, 1);
			EXPECT_EQ(s.a.y, count);
			EXPECT_EQ(s.b.y, count + 1);
			++count;
		});
		EXPECT_EQ(2, count);
		const auto unexpected = [](auto) { ADD_FAILURE() << "Zero-length or spurious contour"; };
		ElevationGrid(2, 2, [](int, int) { return 0_m; }).contours(1_m, unexpected);
		ElevationGrid(3, 3, [](int x, int y) { return (x == 1 && y == 1) ? 0_m : -1_m; }).contours(1_m, unexpected);
	}

	TEST(Contours, DecimalLevelsMeetAtSharedPosts)
	{
		const double values[]{-0.31, -0.3, -0.29, 0.29, 0.3};
		const ElevationGrid grid(5, 2, [&](int x, int) { return meters<>(values[x]); });
		std::vector<ContourSegment> lines;
		grid.contours(0.1_m, [&](auto s) { lines.push_back(s); });
		ASSERT_EQ(7u, lines.size());
		EXPECT_EQ(lines.front().a.x, 1);
		EXPECT_EQ(lines.back().a.x, 4);
	}

	TEST(Contours, BilinearSaddleDeterminesConnection)
	{
		const auto saddle = [](double nw, double ne, double sw, double se)
		{
			const double heights[2][2]{{nw, ne}, {sw, se}};
			const ElevationGrid grid(2, 2, [&](int x, int y) { return meters<>(heights[y][x]); });
			std::vector<ContourSegment> lines;
			grid.contours(100_m, [&](auto s) { lines.push_back(s); });
			return lines;
		};
		// The arithmetic centre is positive, but the bilinear saddle is below zero.
		const auto negative = saddle(9, -4, -4, 1);
		ASSERT_EQ(2u, negative.size());
		EXPECT_EQ(negative[0].b.x, 0);
		EXPECT_EQ(negative[1].b.y, 1);
		const auto positive = saddle(4, -9, -1, 4);
		ASSERT_EQ(2u, positive.size());
		EXPECT_EQ(positive[0].b.x, 1);
		EXPECT_EQ(positive[1].b.x, 0);
		const auto crossing = saddle(2, -1, -4, 2);
		ASSERT_EQ(2u, crossing.size());
		EXPECT_NEAR(crossing[0].a.x, 2. / 3, 1e-13);
		EXPECT_EQ(crossing[0].a.x, crossing[0].b.x);
		EXPECT_NEAR(crossing[1].a.y, 1. / 3, 1e-13);
		EXPECT_EQ(crossing[1].a.y, crossing[1].b.y);
	}

	TEST(Contours, InvalidGridAndInterval)
	{
		const auto sample = [](int, int) { return 1_m; };
		EXPECT_THROW(ElevationGrid(0, 3, sample), std::invalid_argument);
		EXPECT_THROW(ElevationGrid(2, 1, sample), std::invalid_argument);
		const ElevationGrid grid(2, 2, sample);
		const auto unused = [](auto) {};
		EXPECT_THROW(grid.contours(0_m, unused), std::invalid_argument);
		EXPECT_THROW(grid.contours(-1_m, unused), std::invalid_argument);
		EXPECT_THROW(grid.contours(meters<>(std::numeric_limits<double>::infinity()), unused), std::invalid_argument);
	}

	TEST(Contours, GeographicGridKeepsTheExtentOfFlatAndMissingCells)
	{
		const auto locate = [](double x, double y) { return GeographicLocation<WGS84_G1674>(1_deg - y * 0.5_deg, 30_deg + x * 1_deg); };
		const ElevationGrid flat(3, 3, [](int, int) { return 1_m; });
		Map map(Equirectangular{});
		map.contours(flat, 5_m, locate);
		const auto view = map.viewport(201, 101);
		EXPECT_EQ(view.project(locate(1, 1)).row, 50);
		EXPECT_EQ(view.project(locate(1, 1)).column, 100);
		const ElevationGrid slope(3, 3, [](int x, int y)
		{
			if (x == 0 && y == 0)
				return meters<>(std::numeric_limits<double>::quiet_NaN());
			return 20_m * x - 10_m;
		});
		map.contours(slope, 20_m, locate);
		const auto image = map.image(201, 101);
		const auto red = [&](int x, int y) { return image.rgb()[3 * (y * 201 + x)]; };
		EXPECT_EQ(255, red(50, 25)); // northwest cell missing
		EXPECT_EQ(0, red(50, 75));   // same level in the southern cell
		EXPECT_EQ(0, red(150, 25));
		EXPECT_EQ(0, red(150, 75));
	}

	TEST(Contours, FitFollowsWideAndCurvedGridEdges)
	{
		// The grid spans 340 degrees through Greenwich. The middle post of
		// the northern edge lies ten degrees north of either corner.
		const auto locate = [](double x, double y)
		{
			const auto bend = x * (4 - x) * 2.5_deg;
			return GeographicLocation<WGS84_G1674>(10_deg - y * 20_deg + bend, x * 85_deg - 170_deg);
		};
		const ElevationGrid flat(5, 2, [](int, int) { return 0_m; });
		Map map(Equirectangular{});
		map.contours(flat, 5_m, locate);
		const auto view = map.viewport(341, 31);
		EXPECT_EQ(view.project(locate(0, 1)).column, 0);
		EXPECT_EQ(view.project(locate(4, 1)).column, 340);
		EXPECT_EQ(view.project(locate(2, 0)).row, 0);
	}

	class RectangularTile final : public AbstractTile
	{
	public:
		TileMetadata metadata() const override
		{
			TileMetadata meta;
			meta.setNortheastLatitude(1_deg);
			meta.setNortheastLongitude(2_deg);
			meta.setLatitudeResolution(0.25_deg);
			meta.setLongitudeResolution(0.5_deg);
			return meta;
		}
		bool isLoaded() const override { return true; }
		bool load() const override { return true; }
		bool clear() const override { return true; }
		degrees<> width() const override { return 2_deg; }
		degrees<> height() const override { return 1_deg; }
		meters<> elevation(std::size_t, std::size_t) const override { throw std::logic_error("Use geographic sampling"); }
		meters<> elevation(const degrees<>& lat, const degrees<>& lon) const override
		{
			if (lat == 0.5_deg && lon == 0.5_deg)
				throw TerrainException(missing);
			return meters<>(10 * lon.raw() - 3);
		}
		TerrainError missing = TerrainError::NoData;
	};

	TEST(Contours, MissingCellsStayOpenAndOtherLayersShareTheProjection)
	{
		RectangularTile tile;
		Map map(Equirectangular{});
		map.contours(tile, 10_m, Color::Red);
		struct Land
		{
			std::vector<GeographicPath> rings;
			const auto& paths() const { return rings; }
		} land;
		auto& island = land.rings.emplace_back();
		island.points = {LLA(0.2_deg, 1.5_deg, 0_m), LLA(0.8_deg, 1.5_deg, 0_m), LLA(0.8_deg, 1.9_deg, 0_m)};
		island.closed = true;
		map.outline(land, Color{0, 0, 255});
		map.draw(std::array{LLA(0.7_deg, 0_deg, 0_m), LLA(0.7_deg, 2_deg, 0_m)}, Color{0, 255, 0});

		const auto image = map.image(201, 101);
		const auto pixel = [&](int x, int y, int channel) { return image.rgb()[3 * (y * 201 + x) + channel]; };
		EXPECT_EQ(255, pixel(30, 10, 0));
		EXPECT_EQ(0, pixel(30, 10, 1));
		EXPECT_NE(0, pixel(30, 50, 1)); // white gap at the missing post
		EXPECT_EQ(255, pixel(130, 50, 0));
		EXPECT_EQ(0, pixel(130, 50, 1));
		EXPECT_EQ(255, pixel(130, 30, 1)); // track over contour
		EXPECT_EQ(0, pixel(130, 30, 0));
		EXPECT_EQ(255, pixel(150, 50, 2)); // coastline
		EXPECT_EQ(0, pixel(150, 50, 1));
		tile.missing = TerrainError::ReadFailure;
		EXPECT_THROW(map.contours(tile, 10_m), TerrainException);
	}
}
