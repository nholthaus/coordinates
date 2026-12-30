#pragma once

//--------------------------------------------------------------------------------------------------
//
//  LineOfSight tests
//
//  Goals:
//  - Provide a deterministic, file-free terrain source (synthetic tile).
//  - Verify terrain LOS uses ray/terrain intersection (no range-bin stepping).
//  - Generate a viewshed overlay PPM and assert tinting behavior.
//
//--------------------------------------------------------------------------------------------------

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>

#include "abstractTile.h"
#include "datum.h"
#include "lineOfSight.h"
#include "tileMetadata.h"
#include "topography.h"

#include <regex>

inline namespace coordinates
{
	namespace test
	{
		/**
		 * @brief Simple in-memory synthetic tile.
		 *
		 * Tile layout:
		 * - Lat:  [latSW, latNE]
		 * - Lon:  [lonSW, lonNE]
		 * - A tall "ridge" wall at a fixed longitude creates blocked regions.
		 */
		class SyntheticTile final : public AbstractTile
		{
		public:
			SyntheticTile(const degrees<> latSW,
			              const degrees<> lonSW,
			              const degrees<> latNE,
			              const degrees<> lonNE,
			              const degrees<> resolution,
			              const degrees<> ridgeLon,
			              const meters<>  ridgeHeight)
			    : m_loaded(true)
			    , m_latSW(latSW)
			    , m_lonSW(lonSW)
			    , m_latNE(latNE)
			    , m_lonNE(lonNE)
			    , m_res(resolution)
			    , m_ridgeLon(ridgeLon)
			    , m_ridgeHeight(ridgeHeight)
			{
				// Build metadata
				m_meta.setSouthwestLatitude(latSW);
				m_meta.setSouthwestLongitude(lonSW);
				m_meta.setNortheastLatitude(latNE);
				m_meta.setNortheastLongitude(lonNE);
				m_meta.setLatitudeResolution(resolution);
				m_meta.setLongitudeResolution(resolution);

				const int width  = ((latNE - latSW) / resolution).to<int>() + 1;
				const int height = ((lonNE - lonSW) / resolution).to<int>() + 1;
				m_meta.setNumLatitudeLines(static_cast<size_t>(width));
				m_meta.setNumLongitudeLines(static_cast<size_t>(height));

				// Conservative ranges
				m_meta.setMinElevation(0.0_m);
				m_meta.setMaxElevation(ridgeHeight);
				m_meta.setMeanElevation((ridgeHeight / 10));
			}

			[[nodiscard]] TileMetadata metadata() const override { return m_meta; }
			[[nodiscard]] bool         isLoaded() const override { return m_loaded; }
			[[nodiscard]] bool         load() const override
			{
				m_loaded = true;
				return true;
			}
			[[nodiscard]] bool clear() const override
			{
				m_loaded = false;
				return true;
			}

			[[nodiscard]] meters<> elevation(const degrees<>& latitude, const degrees<>& longitude) const override
			{
				if (latitude < m_latSW || latitude > m_latNE || longitude < m_lonSW || longitude > m_lonNE)
					throw std::runtime_error("SyntheticTile::elevation: out of bounds");

				// A vertical ridge wall centered at m_ridgeLon. Make it ~1 cell thick.
				const auto half = m_res * 0.5;
				if (std::abs((longitude - m_ridgeLon).to<double>()) <= half.to<double>())
					return m_ridgeHeight;

				return 0.0_m;
			}

			[[nodiscard]] meters<> elevation(size_t latitudeIndex, size_t longitudeIndex) const override
			{
				const int width  = ((m_latNE - m_latSW) / m_res).to<int>() + 1;
				const int height = ((m_lonNE - m_lonSW) / m_res).to<int>() + 1;
				if (latitudeIndex >= static_cast<size_t>(width) || longitudeIndex >= static_cast<size_t>(height))
					throw std::runtime_error("SyntheticTile::elevation(i,j): out of bounds");

				const degrees<> lat = m_latNE - m_res * static_cast<int>(latitudeIndex);
				const degrees<> lon = m_lonSW + m_res * static_cast<int>(longitudeIndex);
				return elevation(lat, lon);
			}

			[[nodiscard]] degrees<> width() const override { return (m_lonNE - m_lonSW); }
			[[nodiscard]] degrees<> height() const override { return (m_latNE - m_latSW); }

		private:
			mutable bool m_loaded;
			degrees<>    m_latSW;
			degrees<>    m_lonSW;
			degrees<>    m_latNE;
			degrees<>    m_lonNE;
			degrees<>    m_res;
			degrees<>    m_ridgeLon;
			meters<>     m_ridgeHeight;
			TileMetadata m_meta;
		};

		/**
		 * @brief Minimal topography model used by LineOfSight for tests.
		 */
		struct SyntheticTopography : public Topography<geoids::NULL_GEOID>
		{
			static const AbstractTile* s_tile;

			static meters<> orthometricHeight(const degrees<> lat, const degrees<> lon)
			{
				if (s_tile == nullptr)
					return 0.0_m;
				return s_tile->elevation(lat, lon);
			}
		};

		inline const AbstractTile* SyntheticTopography::s_tile = nullptr;

		/**
		 * @brief Read a binary PPM (P6) into an RGB buffer.
		 */
		static void readPpmP6(const std::filesystem::path& path, std::size_t& width, std::size_t& height, std::vector<std::uint8_t>& rgb)
		{
			std::ifstream in(path, std::ios::binary);
			ASSERT_TRUE(static_cast<bool>(in)) << "Failed to open PPM: " << path.string();

			std::string magic;
			in >> magic;
			ASSERT_EQ(magic, "P6");

			int w    = 0;
			int h    = 0;
			int maxv = 0;
			in >> w >> h >> maxv;
			ASSERT_GT(w, 0);
			ASSERT_GT(h, 0);
			ASSERT_EQ(maxv, 255);

			// Consume single whitespace after header.
			in.get();

			width  = static_cast<std::size_t>(w);
			height = static_cast<std::size_t>(h);
			rgb.resize(width * height * 3);
			in.read(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
			ASSERT_TRUE(in.good() || in.eof());
		}

		static std::tuple<std::uint8_t, std::uint8_t, std::uint8_t>
		pixelAt(const std::vector<std::uint8_t>& rgb, std::size_t width, std::size_t row, std::size_t col)
		{
			const std::size_t idx = (row * width + col) * 3;
			return {rgb[idx + 0], rgb[idx + 1], rgb[idx + 2]};
		}

	}    // namespace test

	// The exact horizontal range on this plane at -45 degrees is the observer's height above it.
	struct LevelTerrain
	{
		static meters<> orthometricHeight(degrees<>, degrees<>)
		{
			return 100_m;
		}
	};

	TEST(LineOfSightTerrain, lookAnglesKeepSignedWestAndNearVerticalElevation)
	{
		using Point = PositionGeodetic<datums::WGS84_G1674>;
		// Here ECEF (1, -sqrt(2), 0) has local east, north and up components (-1, 1, -1).
		const Point site(45_deg, 90_deg, 200_m, 2024.25_yr);
		const auto [az, el] = terrainDetail::lookAngles<double>(site, {1_m, meters<>(-std::sqrt(2.0)), 0_m});
		EXPECT_NEAR(az.raw(), -45.0, 1e-10);
		EXPECT_NEAR(el.raw(), -35.264389682754654, 1e-10);

		// At the equator and prime meridian, +X is up and +Y is east.
		const Point origin(0_deg, 0_deg, 200_m);
		const auto [east, high] = terrainDetail::lookAngles<double>(origin, {1_m, 1e-10_m, 0_m});
		EXPECT_NEAR(east.raw(), 90.0, 1e-10);
		EXPECT_NEAR(high.raw(), 89.99999999427042, 1e-10);
	}

	TEST(LineOfSightTerrain, shallowWestwardRayStopsAtTheEquatorialEllipsoid)
	{
		using Datum = datums::WGS84_G1674;
		const PositionGeodetic<Datum> site(0_deg, 0_deg, 200_m, 2024.25_yr);
		// Make the first sample land on the cap, with no refinement toward the 100 m plane.
		LineOfSightOptions options;
		options.initialBracketStep = 50000_m;
		options.maxRange = 50000_m;
		options.refineIterations = 0;
		const LineOfSight<Datum, LevelTerrain> los(site, options);
		const auto beam = ray(site, -90_deg, -0.5_deg);
		const auto hit = los.terrainIntersection(beam);
		ASSERT_TRUE(hit);

		// In the equatorial circle the near intersection subtends beta - acos((a + h) cos(beta) / a).
		constexpr double a = 6378137.0;
		const double beta = radians<>(0.5_deg).raw();
		const double expected = a * (beta - std::acos((a + 200.0) * std::cos(beta) / a));
		EXPECT_NEAR(hit->range.raw(), expected, 1e-4);
		EXPECT_LT(hit->hit.longitude().raw(), 0.0);
		EXPECT_EQ(hit->hit.date(), site.date());
	}

	TEST(LineOfSightTerrain, searchesTheLastIntervalEvenBeforeTheFirstStep)
	{
		using Datum = datums::WGS84_G1674;
		using LOS   = LineOfSight<Datum, LevelTerrain>;

		LineOfSightOptions opt;
		opt.useEarthCurvature = false;
		for (const auto cap : {30_m, 150_m, 200_m})
		{
			SCOPED_TRACE(cap.value());
			opt.maxRange        = cap;
			const auto crossing = cap - 10_m;
			const LOS  los(PositionGeodetic<Datum>(0_deg, 0_deg, 100_m + crossing), opt);
			const auto hit = los.terrainIntersection(90_deg, -45_deg);
			EXPECT_FALSE(los.terrainIntersection(90_deg, -45_deg, crossing - 1_m));
			ASSERT_TRUE(hit);
			EXPECT_NEAR(hit->range.value(), crossing.value(), 1e-4);

			// A caller can shorten the configured range but cannot extend it.
			const LOS pastEnd(PositionGeodetic<Datum>(0_deg, 0_deg, 100_m + cap + 1_m), opt);
			EXPECT_FALSE(pastEnd.terrainIntersection(90_deg, -45_deg, cap + 10_m));
		}
	}

	TEST(LineOfSightTerrain, constantSpacingFindsANarrowRidgeBetweenCoarseSamples)
	{
		struct Ridge
		{
			static meters<> orthometricHeight(degrees<>, degrees<> longitude)
			{
				// Along the equator this spans 250.47 to 261.60 m, between the 200 and 300 m posts.
				return longitude >= 0.00225_deg && longitude <= 0.00235_deg ? 120_m : 0_m;
			}
		};
		using Datum = datums::WGS84_G1674;
		LineOfSightOptions opt;
		opt.useEarthCurvature  = false;
		opt.initialBracketStep = 10_m;
		opt.bracketGrowth      = 1;
		const LineOfSight<Datum, Ridge> los(PositionGeodetic<Datum>(0_deg, 0_deg, 100_m), opt);
		EXPECT_FALSE(los.terrainIntersection(90_deg, 0_deg, 250_m));
		const auto hit = los.terrainIntersection(90_deg, 0_deg, 400_m);
		ASSERT_TRUE(hit);
		EXPECT_NEAR(hit->range.raw(), 6378137.0 * radians<>(0.00225_deg).raw(), 1e-5);
	}

	TEST(LineOfSightTerrain, stopsSamplingAtCallerOrTargetRange)
	{
		struct NearTerrain
		{
			static meters<> orthometricHeight(degrees<>, degrees<> longitude)
			{
				// At the equator 0.0003 degrees is about 33 m. The first default step is 100 m.
				EXPECT_LT(longitude.value(), 0.0003);
				return 100_m;
			}
		};
		using Datum = datums::WGS84_G1674;
		const LineOfSight<Datum, NearTerrain> los(PositionGeodetic<Datum>(0_deg, 0_deg, 120_m));
		const auto                            hit = los.terrainIntersection(90_deg, -45_deg, 30_m);
		ASSERT_TRUE(hit);
		EXPECT_NEAR(hit->range.value(), 20.0, 1e-3);
		EXPECT_TRUE(los.lineOfSightTerrain(PositionGeodetic<Datum>(0_deg, 0.00025_deg, 100_m)));
	}

	TEST(LineOfSightTerrain, retainsTheEndpointAndPropagatesRefinementFailures)
	{
		struct PartialTerrain
		{
			static meters<> orthometricHeight(degrees<>, degrees<> longitude)
			{
				if (longitude > 0.0001_deg && longitude < 0.0002_deg)    // Only the 15 m midpoint is missing.
					throw std::out_of_range("Missing terrain");
				return 100_m;
			}
		};
		using Datum = datums::WGS84_G1674;
		LineOfSightOptions opt;
		opt.useEarthCurvature = false;
		opt.refineIterations  = 0;
		LineOfSight<Datum, PartialTerrain> los(PositionGeodetic<Datum>(0_deg, 0_deg, 120_m), opt);
		EXPECT_FALSE(los.terrainIntersection(90_deg, -45_deg, 0_m));
		const auto hit = los.terrainIntersection(90_deg, -45_deg, 30_m);
		ASSERT_TRUE(hit);
		EXPECT_UNITS_EQ(30_m, hit->range);
		EXPECT_UNITS_NEAR(90_m, hit->rayHeight, 1e-8_m);
		EXPECT_UNITS_EQ(100_m, hit->ground);

		opt.refineIterations = 1;
		los.setOptions(opt);
		EXPECT_THROW((void) los.terrainIntersection(90_deg, -45_deg, 30_m), std::out_of_range);
	}

	TEST(LineOfSightTerrain, stopsAtGroundTargetsAlongBothEllipsoidAxes)
	{
		using Datum = datums::WGS84_G1674;
		using Point = PositionGeodetic<Datum>;
		const Point observer(0_deg, 0_deg, 120_m);
		for (const bool curved : {true, false})
		{
			LineOfSightOptions opt;
			opt.useEarthCurvature = curved;
			const LineOfSight<Datum, LevelTerrain> los(observer, opt);
			EXPECT_TRUE(los.lineOfSightTerrain(Point(0.05_deg, 0_deg, 100_m)));
			EXPECT_TRUE(los.lineOfSightTerrain(Point(0_deg, 0.05_deg, 100_m)));
			EXPECT_FALSE(los.lineOfSightTerrain(Point(0.05_deg, 0_deg, 99_m)));
		}
	}

	TEST(LineOfSightTerrain, usesTheSameCurvatureDuringSearchAndRefinement)
	{
		using Datum = datums::WGS84_G1674;
		const PositionGeodetic<Datum> observer(0_deg, 0_deg, 200_m);
		const degrees<>               elevation = radians<>(std::atan(-0.006));
		LineOfSightOptions            opt;
		opt.maxRange = 30000_m;

		// First root of 100 - 0.006 s + s^2 / (2 a) = 0 on the equator.
		constexpr double                       a        = 6378137.0;
		const double                           expected = 200.0 / (0.006 + std::sqrt(0.006 * 0.006 - 200.0 / a));
		const LineOfSight<Datum, LevelTerrain> curved(observer, opt);
		const auto                             hit = curved.terrainIntersection(90_deg, elevation);
		ASSERT_TRUE(hit);
		EXPECT_NEAR(hit->range.value(), expected, 1e-3);
		EXPECT_NEAR(hit->rayHeight.value(), 100.0, 1e-5);
		EXPECT_NEAR(hit->hit.altitude().value(), 100.0, 1e-5);
		EXPECT_FALSE(curved.terrainIntersection(90_deg, elevation, meters<>(expected - 1.0)));

		opt.useEarthCurvature = false;
		const LineOfSight<Datum, LevelTerrain> flat(observer, opt);
		const auto                             flatHit = flat.terrainIntersection(90_deg, elevation);
		ASSERT_TRUE(flatHit);
		EXPECT_NEAR(flatHit->range.value(), 100.0 / 0.006, 1e-3);
	}

	TEST(LineOfSightTerrain, terrainLOS_and_viewshedOverlayPPM)
	{
		using Datum = datums::WGS84_G1674;
		using LOS   = LineOfSight<Datum, test::SyntheticTopography, double>;

		// Synthetic tile: 0.10 x 0.10 degrees at 0.01 degree resolution (11x11 samples).
		const degrees<> latSW = 0.00_deg;
		const degrees<> lonSW = 0.00_deg;
		const degrees<> latNE = 0.10_deg;
		const degrees<> lonNE = 0.10_deg;
		const degrees<> res   = 0.01_deg;

		// Ridge wall at lon=0.05, height 200m.
		test::SyntheticTile tile(latSW, lonSW, latNE, lonNE, res, 0.05_deg, 200.0_m);
		test::SyntheticTopography::s_tile = &tile;

		// Observer west of ridge, elevated 50m MSL.
		const PositionGeodetic<Datum> observer(0.05_deg, 0.02_deg, 50.0_m);

		LineOfSightOptions opt;
		opt.maxRange           = 50000.0_m;
		opt.initialBracketStep = 50.0_m;
		opt.bracketGrowth      = 1.5;
		opt.refineIterations   = 18;
		opt.threadCount        = 1;        // deterministic
		opt.useEarthCurvature  = false;    // keep the test local/simple
		opt.preferFastEarlyOut = false;
		opt.overlayTint        = 0.40;

		LOS los(observer, opt);

		// Target before ridge: should be visible.
		{
			const auto                    ground = test::SyntheticTopography::orthometricHeight(0.05_deg, 0.03_deg);
			const PositionGeodetic<Datum> tgt(0.05_deg, 0.03_deg, ground);
			EXPECT_TRUE(los.lineOfSightTerrain(tgt));
		}

		// Target behind ridge: should be blocked.
		{
			const auto                    ground = test::SyntheticTopography::orthometricHeight(0.05_deg, 0.08_deg);
			const PositionGeodetic<Datum> tgt(0.05_deg, 0.08_deg, ground);
			EXPECT_FALSE(los.lineOfSightTerrain(tgt));
		}

		// Generate and validate overlay image.
		const auto outPath = std::filesystem::temp_directory_path() / "coordinates_los_viewshed.ppm";
		std::cout << "Test file saved to: " << outPath << std::endl;
		if (std::filesystem::exists(outPath))
			std::filesystem::remove(outPath);

		los.saveViewshedOverlayPPM(&tile, res, outPath.string());
		ASSERT_TRUE(std::filesystem::exists(outPath));
		ASSERT_GT(std::filesystem::file_size(outPath), 0u);

		std::size_t               w = 0;
		std::size_t               h = 0;
		std::vector<std::uint8_t> rgb;
		test::readPpmP6(outPath, w, h, rgb);

		// Expect 11x11.
		EXPECT_EQ(w, 11u);
		EXPECT_EQ(h, 11u);

		// Pick a pixel west of ridge at lat=0.05, lon=0.03 => visible => greenish (G > R).
		{
			const std::size_t row = static_cast<std::size_t>(((latNE - 0.05_deg) / res).to<int>());
			const std::size_t col = static_cast<std::size_t>(((0.03_deg - lonSW) / res).to<int>());
			auto [r, g, b]        = test::pixelAt(rgb, w, row, col);
			EXPECT_GT(g, r);
			EXPECT_GE(g, b);
		}

		// Pick a pixel east of ridge at lat=0.05, lon=0.08 => blocked => reddish (R > G).
		{
			const std::size_t row = static_cast<std::size_t>(((latNE - 0.05_deg) / res).to<int>());
			const std::size_t col = static_cast<std::size_t>(((0.08_deg - lonSW) / res).to<int>());
			auto [r, g, b]        = test::pixelAt(rgb, w, row, col);
			EXPECT_GT(r, g);
			EXPECT_GE(r, b);
		}
	}

	TEST(LineOfSightTerrain, LeavesUnresolvedPixelsUntinted)
	{
		struct SparseSurface
		{
			using Reading = Elevation<horizontalDatums::WGS84_G1674, geoids::EGM96, TerrainSurface::Ground>;
			TerrainResult<Reading> sample(angles::Latitude, angles::Longitude lon) const
			{
				if (lon.raw() > 0.04 && lon.raw() < 0.06)
					return std::unexpected(TerrainError::NoData);
				return Reading{0_m};
			}
		};
		test::SyntheticTile tile(0_deg, 0_deg, 0.1_deg, 0.1_deg, 0.01_deg, 0.05_deg, 200_m);
		LineOfSightOptions options;
		options.useEarthCurvature = false;
		options.threadCount = 2;
		const PositionGeodetic<datums::WGS84_G1674_MSL> observer(0.05_deg, 0.02_deg, 50_m);
		const LineOfSight los(observer, Terrain{SparseSurface{}}, options);
		const auto path = std::filesystem::temp_directory_path() / "coordinates_los_missing.ppm";
		los.saveViewshedOverlayPPM(&tile, 0.01_deg, path.string());

		std::size_t width{}, height{};
		std::vector<std::uint8_t> rgb;
		test::readPpmP6(path, width, height, rgb);
		std::filesystem::remove(path);
		ASSERT_EQ(11u, width);
		ASSERT_EQ(11u, height);
		for (const auto column : {5u, 8u})    // Missing target and missing intermediate sample.
		{
			const auto [r, g, b] = test::pixelAt(rgb, width, 5, column);
			EXPECT_EQ(r, g);
			EXPECT_EQ(r, b);
		}
	}

#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
	TEST(LineOfSightDTED, MatchesSerialAndParallelViewshedsOnColdAndWarmTiles)
	{
		// The base tile owns its storage. Only the checked terrain source shares a cache between workers.
		const DTEDTile tile("resources/e141_s13.dt1");
		const PositionGeodetic<WGS84_G1674_MSL> observer(-12.98_deg, 141.98_deg, 200_m);
		const auto path = std::filesystem::temp_directory_path() /
		                  ("dted-viewshed-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".ppm");
		std::vector<std::uint8_t> reference;
		for (const auto workers : {1u, 4u})
		{
			LineOfSightOptions options;
			options.useEarthCurvature = false;
			options.threadCount = workers;
			options.initialBracketStep = 1000_m;
			const LineOfSight los(observer, Terrain{DTEDTiles{"resources"}}, options);
			for (int pass = 0; pass < 2; ++pass)
			{
				SCOPED_TRACE(testing::Message() << "workers " << workers << ", pass " << pass);
				los.saveViewshedOverlayPPM(&tile, 0.1_deg, path.string());
				std::size_t width{}, height{};
				std::vector<std::uint8_t> rgb;
				test::readPpmP6(path, width, height, rgb);
				std::filesystem::remove(path);
				ASSERT_EQ(11u, width);
				ASSERT_EQ(11u, height);
				if (reference.empty())
				{
					bool tinted = false;
					for (std::size_t i = 0; i < rgb.size(); i += 3)
						tinted |= rgb[i] != rgb[i + 1];
					ASSERT_TRUE(tinted);
					reference = rgb;
				}
				else
				{
					EXPECT_EQ(reference, rgb);
				}
			}
		}
	}

	TEST(LineOfSightDTED, Viewshed_w115_n37)
	{
		// Fixed tile selection
		constexpr degrees tileLat = 37.0566666667_deg;      // N37
		constexpr degrees tileLon = -115.0_deg;    // W115

		// Load tile
		DTEDTileManager& mgr  = DTEDTileManager::instance();
		auto             tile = mgr.tile(tileLat, tileLon);
		ASSERT_TRUE(tile) << "Failed to load DTED tile w115_n37.dt2";

		// Observer: center of tile, slightly above ground
		const PositionGeodetic<WGS84_G1674_MSL> observer(37.0566666667_deg, -114.5633333333_deg, 762.0_m);

		LineOfSight<WGS84_G1674_MSL> los(observer);

		// Output path
		std::filesystem::path out = std::filesystem::temp_directory_path() / "coordinates_los_w115_n37.ppm";

		std::cout << "Writing test image to: " << out << std::endl;

		// Generate viewshed overlay
		los.saveViewshedOverlayPPM(tile, 0.01_deg, out.string());

		ASSERT_TRUE(std::filesystem::exists(out)) << "Viewshed image was not written";

		// Read back PPM (binary P6)
		std::ifstream in(out, std::ios::binary);
		ASSERT_TRUE(in.good());

		std::string magic;
		int         width = 0, height = 0, maxval = 0;
		in >> magic >> width >> height >> maxval;
		in.get();    // consume single whitespace/newline

		ASSERT_EQ(magic, "P6");
		ASSERT_GT(width, 0);
		ASSERT_GT(height, 0);
		ASSERT_EQ(maxval, 255);

		std::vector<unsigned char> pixels(width * height * 3);
		in.read(reinterpret_cast<char*>(pixels.data()), pixels.size());

		bool sawGreenish = false;
		bool sawReddish  = false;

		for (size_t i = 0; i < pixels.size(); i += 3)
		{
			unsigned char r = pixels[i + 0];
			unsigned char g = pixels[i + 1];

			if (g > r + 5)
				sawGreenish = true;
			if (r > g + 5)
				sawReddish = true;

			if (sawGreenish && sawReddish)
				break;
		}

		EXPECT_TRUE(sawGreenish) << "Expected at least one visible (greenish) pixel";
		EXPECT_TRUE(sawReddish) << "Expected at least one blocked (reddish) pixel";
	}
#endif    // COORDINATES_ENABLE_DTED
}    // namespace coordinates
