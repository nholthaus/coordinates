// SPDX-License-Identifier: MIT
#include "globe.h"
#include <array>
#include <gtest/gtest.h>

namespace
{
	using namespace units::literals;
	constexpr double      a = 6378137., b = 6356752.314245179;
	constexpr GlobeCamera facing{0_deg, 0_deg, 201, 201};
	constexpr GlobeCamera seam{0_deg, 180_deg, 201, 201};

	template<class Scene, class Point>
	concept CanDraw = requires(Scene& scene, const Point& p) { scene.draw(p); };
	static_assert(CanDraw<Globe<>, LLA>);
	static_assert(!CanDraw<Globe<>, PositionGeodetic<NAD83>>);
	static_assert(!CanDraw<Globe<>, PositionGeodetic<WGS84_G1674_MSL>>);
	static_assert(!CanDraw<Globe<bodies::Moon>, LLA>);
	static_assert(!CanDraw<Globe<bodies::Mars>, GeographicLocation<bodies::Moon>>);
	static_assert(!CanDraw<Globe<bodies::Moon>, KML>);

	int red(const Image& image, int row, int column)
	{
		return image.rgb().at(3 * (static_cast<std::size_t>(row) * image.columns() + column));
	}

	TEST(GlobeView, axesAndStationAboveLimb)
	{
		const GlobeView view(0, 0, a, b);
		EXPECT_NEAR(view.project(90, 0).north, b / a, 1e-15);
		EXPECT_NEAR(view.project(0, 90).east, 1., 1e-15);
		EXPECT_NEAR(view.project(0, 0, 400000).depth, 1. + 400000 / a, 1e-15);
		EXPECT_FALSE(view.project(0, 100).visible);
		EXPECT_TRUE(view.project(0, 100, 400000).visible);
		EXPECT_FALSE(view.project(0, 115, 400000).visible);
		EXPECT_FALSE(view.project(0, 180, 400000).visible);
		EXPECT_FALSE(view.project(0, 0, -1).visible);
		EXPECT_FALSE(view.project(90.1, 0).visible);
		EXPECT_FALSE(view.pick(0, 1).valid);
		EXPECT_FALSE(view.pick(1.0001, 0).valid);
		EXPECT_FALSE(GlobeView(0, 0, 0, b).pick(0, 0).valid);
	}

	TEST(GlobeView, depthAloneCannotDetermineVisibility)
	{
		const GlobeView view(45, 0, a, b);
		auto            hidden = view.project(-45.01, 0);
		EXPECT_GT(hidden.depth, 0);
		EXPECT_FALSE(hidden.visible);
		auto visible = view.project(45.01, 180);
		EXPECT_LT(visible.depth, 0);
		ASSERT_TRUE(visible.visible);
		auto ground = view.pick(visible.east, visible.north);
		ASSERT_TRUE(ground.valid);
		EXPECT_NEAR(ground.latitude, 45.01, 1e-8);
		EXPECT_NEAR(std::abs(ground.longitude), 180, 1e-8);
		const auto tangent = view.pick(0, std::sqrt((1 + (b / a) * (b / a)) / 2));
		ASSERT_TRUE(tangent.valid);
		EXPECT_NEAR(tangent.latitude, 45, 2e-6);
		EXPECT_NEAR(view.pick(0, 0).latitude, std::atan(a * a / (b * b)) * 180 / std::numbers::pi, 1e-12);
	}

	TEST(GlobeView, roundTripAcrossRotations)
	{
		for (const double polar : {b, a, a * .9})
			for (const double center : {-90., -42., 0., 57., 90.})
			{
				const GlobeView view(center, 179.91, a, polar);
				for (int i = -28; i <= 28; ++i)
					for (int j = -28; j <= 28; ++j)
					{
						const double east = i / 28., north = j / 28.;
						auto         ground = view.pick(east, north);
						if (!ground.valid)
							continue;
						auto projected = view.project(ground.latitude, ground.longitude);
						ASSERT_TRUE(projected.visible);
						EXPECT_NEAR(projected.east, east, 1e-13);
						EXPECT_NEAR(projected.north, north, 1e-13);
					}
			}
	}

	TEST(GlobeView, localTimeAndSurfaceDistance)
	{
		const GlobeView earth(0, 0, a, b);
		EXPECT_DOUBLE_EQ(earth.solarTime(176, 176), 12);
		EXPECT_DOUBLE_EQ(earth.solarTime(-170, 175), 13);
		EXPECT_DOUBLE_EQ(earth.solarTime(180, 0), 0);
		EXPECT_DOUBLE_EQ(earth.solarTime(-180, 0), 0);
		EXPECT_NEAR(earth.distance(0, 179, 0, -179), 222638.98158654713, 1e-5);
		EXPECT_NEAR(earth.distance(0, 0, 90, 0), 10001965.729312724, 1e-4);
		EXPECT_NEAR(earth.distance(0, 0, 0, 180), 20003931.45862545, 1e-4);
		EXPECT_NEAR(earth.distance(0, 0, 0.5, -179.5), 19936288.57896531, 1e-4);
		// Opposite latitudes can cancel in the longitude solve, including signed zero.
		EXPECT_NEAR(earth.distance(-0., 0, 0, 179.5), 19980861.908890963, 1e-4);
		EXPECT_NEAR(earth.distance(1e-10, 0, -1e-10, 179.39), 19969603.453405347, 1e-4);
		EXPECT_NEAR(earth.distance(0, 0, 0, 179.39659408034547), 19970337.502150923, 1e-4);
		EXPECT_NEAR(earth.distance(89.7, 0, -89.7, 179.999), 20003931.36632067, 1e-4);
		const GlobeView clarke(0, 0, 6378206.4, 6356583.8);
		EXPECT_NEAR(clarke.distance(0, 0, .5, 179.5), 19936205.79854965, 1e-4);
		EXPECT_TRUE(std::isnan(earth.distance(91, 0, 0, -16)));
		const GlobeView moon(0, 0, 1737400, 1737400);
		EXPECT_NEAR(moon.distance(0, 0, 0, 180), 1737400 * std::numbers::pi, 1e-7);
	}

	TEST(Globe, strokesStopAtTheHorizon)
	{
		Globe<> earth;
		earth.draw(std::array{LLA(0_deg, 0_deg, 0_m), LLA(0_deg, 160_deg, 0_m)}, Color::Red);
		const auto image = earth.render(facing);
		EXPECT_EQ(red(image, 100, 100), 255);
		EXPECT_EQ(red(image, 100, 199), 255);
		EXPECT_NE(red(image, 100, 99), 255);
		EXPECT_NE(red(image, 100, 0), 255);
		auto zoom = facing;
		zoom.zoom = 10;
		EXPECT_EQ(red(earth.render(zoom), 100, 200), 255);
		EXPECT_FALSE(earth.pick(facing, {0, 0}));
		EXPECT_FALSE(earth.pick(facing, {-1, 20}));
		auto place = earth.pick(zoom, {100, 200});
		ASSERT_TRUE(place);
		EXPECT_NEAR(place->longitude().raw(), std::asin(.1) * 180 / std::numbers::pi, 1e-10);
	}

	TEST(Globe, noFalseBridgeAcrossAntimeridian)
	{
		Globe<> earth;
		earth.draw(std::array{LLA(0_deg, 170_deg, 0_m), LLA(0_deg, -170_deg, 0_m)}, Color::Red);
		const auto expected = Globe<>{}.render(facing);
		const auto back     = earth.render(facing);
		EXPECT_EQ(back.rgb(), expected.rgb());
		EXPECT_EQ(red(earth.render(seam), 100, 100), 255);
	}

	TEST(Globe, elapsedTrailAndIndependentFrames)
	{
		Globe<>    earth;
		const auto before = earth.render(seam);
		auto       track  = std::array{GlobeSample{2_s, LLA(0_deg, 150_deg, 0_m)}, GlobeSample{6_s, LLA(0_deg, -150_deg, 0_m)}};
		earth.draw(track, Color::Red);
		auto middle = earth.render(seam, 4_s);
		auto end    = earth.render(seam, 6_s);
		auto early  = earth.render(seam, 1_s);
		auto late   = earth.render(seam, 7_s);
		EXPECT_EQ(before.rgb(), early.rgb());
		EXPECT_EQ(before.rgb(), late.rgb());
		EXPECT_EQ(red(middle, 100, 50), 255);
		EXPECT_EQ(red(middle, 98, 100), 255);
		EXPECT_NE(red(middle, 100, 150), 255);
		EXPECT_EQ(red(end, 100, 150), 255);
		EXPECT_NE(red(end, 98, 100), 255);
		track[1].time = 2_s;
		EXPECT_THROW(earth.draw(track), std::invalid_argument);
		track[1].time = 1_s;
		EXPECT_THROW(earth.draw(track), std::invalid_argument);
	}

	TEST(Globe, redrawsHistoryAtExactBoundary)
	{
		Globe<> earth;
		earth.draw(std::array{LLA(0_deg, -30_deg, 0_m), LLA(0_deg, 30_deg, 0_m)}, Color::Red, {0_s, 10_s});
		earth.draw(LLA(30_deg, 0_deg, 0_m), Color::Red, {10_s, 20_s});
		const auto before = earth.render(facing, 9_s);
		const auto after  = earth.render(facing, 10_s);
		EXPECT_EQ(red(before, 100, 100), 255);
		EXPECT_NE(red(after, 100, 100), 255);
		EXPECT_NE(red(before, 50, 100), 255);
		EXPECT_EQ(red(after, 50, 100), 255);
		EXPECT_NE(red(earth.render(facing, 20_s), 50, 100), 255);
		EXPECT_THROW((void) GlobeInterval(5_s, 5_s), std::invalid_argument);
	}

	TEST(Globe, terrainLightingAndBodyTypes)
	{
		Globe<bodies::Mars> mars;
		using Location = GeographicLocation<bodies::Mars>;
		mars.terrain([](const Location&) { return Color{200, 150, 110}; });
		mars.illuminate(Location(0_deg, 0_deg));
		const auto day = mars.render(facing);
		EXPECT_EQ(red(day, 100, 100), 200);
		EXPECT_EQ(red(mars.render(seam), 100, 100), 16);
		EXPECT_EQ(red(day, 0, 100), 2);
		auto parallel = mars.render(facing, 0_s, 3);
		EXPECT_EQ(day.rgb(), parallel.rgb());
		Globe<bodies::Moon> moon;
		EXPECT_TRUE(moon.pick(facing, {0, 100}));
		EXPECT_FALSE(mars.pick(facing, {0, 100}));
		auto invalid = facing;
		invalid.zoom = 0;
		EXPECT_THROW((void) moon.render(invalid), std::invalid_argument);
	}

	struct GroundSource
	{
		using Ground = Elevation<horizontalDatums::WGS84_G1674, ellipsoids::WGS84, TerrainSurface::Ground>;
		TerrainResult<Ground> sample(angles::Latitude, angles::Longitude lon) const
		{
			if (lon.raw() < 0)
				return std::unexpected(TerrainError::OutsideCoverage);
			return Ground{4000_m};
		}
	};
	TEST(Globe, terrainSampleAndMissingCoverage)
	{
		Globe<> earth;
		earth.terrain(Terrain(GroundSource{}));
		auto frame = earth.render(facing);
		EXPECT_EQ(red(frame, 100, 90), 31);
		EXPECT_EQ(red(frame, 100, 110), 232);
	}

#if defined(COORDINATES_ENABLE_GEOGRAPHY) && COORDINATES_ENABLE_GEOGRAPHY
	TEST(Globe, localKmlFeatures)
	{
		const std::filesystem::path file("globe-local-test.kml");
		ASSERT_FALSE(std::filesystem::exists(file));
		{
			std::ofstream output(file);
			output << R"(<kml><Placemark><MultiGeometry><Point><coordinates>0,0</coordinates></Point>
			<LineString><coordinates>170,0 -170,0</coordinates></LineString></MultiGeometry></Placemark></kml>)";
			ASSERT_TRUE(output.good());
		}
		Globe<> earth;
		earth.draw(KML(file), Color::Red, {0_s, 5_s});
		std::filesystem::remove(file);
		EXPECT_EQ(red(earth.render(facing), 100, 100), 255);
		EXPECT_EQ(red(earth.render(seam), 100, 100), 255);
	}
#endif
}    // namespace
