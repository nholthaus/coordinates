// SPDX-License-Identifier: MIT
#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED

#include "dtedTileManager.h"
#include "dtedRawFileContents.h"
#include "tileException.h"
#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
#include "lineOfSight.h"
#endif

#include <gtest/gtest.h>

#include <atomic>
#include <barrier>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

namespace
{
	using namespace units::literals;
	namespace fs = std::filesystem;

	void expectFailure(const TerrainResult<units::meters<>>& result, TerrainError error)
	{
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(error, result.error());
	}

	// Two complete DTED0 cells. The height varies across each meridian but
	// every meridian of a tile shares the same height at its pole.
	class PolarTiles : public testing::Test
	{
	protected:
		const fs::path root = fs::temp_directory_path() /
		                      ("dted-polar-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

		void SetUp() override
		{
			ASSERT_TRUE(fs::create_directory(root));
			for (const bool north : {true, false})
			{
				// Reuse the fixture's record layout. Supply a 30 by 180 arcsecond polar grid.
				using Cell = DTEDRawFileContents<121, 21>;
				Cell cell{};
				std::ifstream header("resources/e141_s13.dt1", std::ios::binary);
				ASSERT_TRUE(header.read(reinterpret_cast<char*>(&cell), offsetof(Cell, dataRecord)));
				auto& origin = cell.userHeaderLabel;
				auto& grid = cell.dataSetIndentificationRecord;
				const auto set = []<std::size_t N>(char (&field)[N], const char (&text)[N + 1]) { std::memcpy(field, text, N); };
				set(origin.latitudeOfOrigin, north ? "0890000N" : "0900000S");
				set(origin.longitudeOfOrigin, north ? "1800000W" : "1790000E");
				set(origin.latitudeDataInterval, "0300");
				set(origin.longitudeDataInterval, "1800");
				set(origin.numLatitudeLines, "0121");
				set(origin.numLongitudeLines, "0021");
				set(grid.nimaSeriesDesignator, "DTED0");
				set(grid.latitideOfOrigin, north ? "890000.0N" : "900000.0S");
				set(grid.longitudeOfOrigin, north ? "1800000.0W" : "1790000.0E");
				set(grid.latitideOfSWCorner, north ? "890000N" : "900000S");
				set(grid.latitideOfSECorner, north ? "890000N" : "900000S");
				set(grid.latitideOfNWCorner, north ? "900000N" : "890000S");
				set(grid.latitideOfNECorner, north ? "900000N" : "890000S");
				set(grid.longitudeOfSWCorner, north ? "1800000W" : "1790000E");
				set(grid.longitudeOfNWCorner, north ? "1800000W" : "1790000E");
				set(grid.longitudeOfSECorner, north ? "1790000W" : "1800000E");
				set(grid.longitudeOfNECorner, north ? "1790000W" : "1800000E");
				set(grid.latitudeInterval, "0300");
				set(grid.longitudeInterval, "1800");
				set(grid.numLatitudeLines, "0121");
				set(grid.numLongitudeLines, "0021");
				for (unsigned col = 0; col < 21; ++col)
				{
					auto& record = cell.dataRecord[col];
					record.sentinel = static_cast<char>(0xaa);
					record.dataBlockCount[2] = record.longitudeCount[1] = static_cast<char>(col);
					auto* posts = reinterpret_cast<unsigned char*>(record.elevation);
					for (unsigned row = 0; row < 121; ++row)
					{
						const unsigned height = (north ? 100 : 500) + row + col * (north ? 120 - row : row) / 60;
						posts[2 * row] = static_cast<unsigned char>(height >> 8);
						posts[2 * row + 1] = static_cast<unsigned char>(height);
					}
					const auto* bytes = reinterpret_cast<const unsigned char*>(&record);
					const auto checksum = std::accumulate(bytes, bytes + offsetof(Cell::DataRecord, checksum), 0u);
					for (unsigned i = 0; i < 4; ++i)
						record.checksum[i] = static_cast<char>(checksum >> (24 - 8 * i));
				}
				std::ofstream file(root / (north ? "w180_n89.dt0" : "e179_s90.dt0"), std::ios::binary);
				ASSERT_TRUE(file.write(reinterpret_cast<const char*>(&cell), sizeof(cell)));
			}
		}

		void TearDown() override
		{
			fs::remove(root / "viewshed.ppm");
			fs::remove(root / "w180_n89.dt0");
			fs::remove(root / "e179_s90.dt0");
			fs::remove(root);
		}
	};

	TEST_F(PolarTiles, BothDatelineSpellingsReachTheMeasuredPosts)
	{
		const DTEDTileManager reader(root);
		for (const auto longitude : {-180_deg, 180_deg})
		{
			EXPECT_EQ(220_m, reader.sample(90_deg, longitude).value());
			EXPECT_EQ(500_m, reader.sample(-90_deg, longitude).value());
			EXPECT_EQ(160_m, reader.sample(89.5_deg, longitude).value());
			EXPECT_EQ(580_m, reader.sample(-89.5_deg, longitude).value());
		}
		EXPECT_EQ(170_m, reader.sample(89.5_deg, -179.5_deg).value());
		EXPECT_EQ(570_m, reader.sample(-89.5_deg, 179.5_deg).value());
	}

#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
	TEST_F(PolarTiles, ViewshedUsesNativePostsAndCanEvictTheBaseTileDuringVisibility)
	{
		struct SharedTiles
		{
			const DTEDTileManager& tiles;
			TerrainResult<DTEDTiles::reading> sample(angles::Latitude lat, angles::Longitude lon) const
			{
				const auto height = tiles.sample(lat.to<units::degrees<>>(), lon.to<units::degrees<>>());
				if (!height)
					return std::unexpected(height.error());
				return DTEDTiles::reading{*height};
			}
		};

		using Site = PositionGeodetic<datums::WGS84_G1674_MSL>;
		const Site north(89.5_deg, -179.5_deg, 1000_m), south(-89.5_deg, 179.5_deg, 1000_m);
		const auto path = root / "viewshed.ppm";
		for (const bool local : {true, false})
		{
			std::vector<unsigned char> reference;
			for (const auto workers : {1u, 4u})
			{
				SCOPED_TRACE(testing::Message() << "local " << local << ", workers " << workers);
				DTEDTileManager tiles(root);
				tiles.setTileLimit(1);
				LineOfSightOptions options;
				options.threadCount = workers;
				options.useEarthCurvature = false;
				options.maxRange = 100_m;
				const LineOfSight los(local ? north : south, Terrain{SharedTiles{tiles}}, options);
				// The distant observer forces a different cell into the single-entry cache.
				los.saveViewshedOverlayPPM(tiles.tile(89.5_deg, -179.5_deg), local ? 0_deg : 0.25_deg, path.string());
				EXPECT_EQ(!local, tiles.isLoaded(-89.5_deg, 179.5_deg));

				std::ifstream in(path, std::ios::binary);
				std::string magic;
				int width{}, height{}, maxValue{};
				ASSERT_TRUE(in >> magic >> width >> height >> maxValue);
				ASSERT_EQ("P6", magic);
				ASSERT_EQ(local ? 21 : 5, width);
				ASSERT_EQ(local ? 121 : 5, height);
				in.get();
				std::vector<unsigned char> rgb(3 * width * height);
				ASSERT_TRUE(in.read(reinterpret_cast<char*>(rgb.data()), static_cast<std::streamsize>(rgb.size())));
				if (local)
				{
					// The observer is at the centre. One post west is about 49 m away, three exceed the limit.
					const auto centre = 3 * (60 * width + 10);
					EXPECT_EQ(255, rgb[centre + 2]);
					EXPECT_GT(rgb[centre - 2], rgb[centre - 3]);
					EXPECT_EQ(rgb[centre - 8], rgb[centre - 9]);
				}
				else
				{
					// Every target is beyond range. The observer must not be pinned to an edge.
					for (size_t i = 0; i < rgb.size(); i += 3)
					{
						EXPECT_EQ(rgb[i], rgb[i + 1]);
						EXPECT_EQ(rgb[i], rgb[i + 2]);
					}
				}
				if (reference.empty())
					reference = rgb;
				else
					EXPECT_EQ(reference, rgb);
			}
		}
	}
#endif

	TEST_F(PolarTiles, CheckedReadsAgreeAcrossColdWarmAndEvictingCaches)
	{
		for (const int workers : {1, 4})
		{
			DTEDTileManager reader(root);
			reader.setTileLimit(2);
			const auto read = [&] {
				std::barrier start(workers);
				std::atomic<int> correct{};
				const auto sample = [&] {
					start.arrive_and_wait();
					for (int i = 0; i < 4; ++i)
					{
						if (reader.sample(89.5_deg, -179.5_deg) == 170_m)
							++correct;
						if (reader.sample(-89.5_deg, 179.5_deg) == 570_m)
							++correct;
					}
				};
				{
					std::vector<std::jthread> threads;
					for (int i = 1; i < workers; ++i)
						threads.emplace_back(sample);
					sample();
				}
				EXPECT_EQ(workers * 8, correct.load());
			};
			EXPECT_EQ(0u, reader.numLoadedTiles());
			read();
			EXPECT_EQ(2u, reader.numLoadedTiles());
			read();
			reader.setTileLimit(1);
			read();
			EXPECT_EQ(1u, reader.numLoadedTiles());
		}
	}

	TEST(DtedManagerCoverage, DistinguishesMeasuredZeroFromAnAbsentTile)
	{
		const DTEDTileManager reader("resources");
		const DTEDTileManager empty(fs::path{});
		const auto height = reader.sample(-13_deg, 141_deg);
		ASSERT_TRUE(height.has_value());
		EXPECT_EQ(0_m, *height);
		EXPECT_TRUE(reader.isLoaded(-13_deg, 141_deg));

		expectFailure(empty.sample(-13_deg, 141_deg), TerrainError::OutsideCoverage);
		EXPECT_EQ(0_m, empty.elevation(-13_deg, 141_deg)); // Legacy scalar contract only.
		EXPECT_FALSE(empty.exists(-13_deg, 141_deg));
		EXPECT_FALSE(empty.isLoaded(-13_deg, 141_deg));
		EXPECT_THROW((void)empty.tile(-13_deg, 141_deg), tile_invalid);
		EXPECT_EQ(0u, empty.numLoadedTiles());
	}

	TEST(DtedManagerCoverage, UsesSharedPostsOnlyOnExactEdgesAndCorners)
	{
		const DTEDTileManager reader("resources");
		EXPECT_TRUE(reader.sample(-12_deg, 141.5_deg).has_value());
		EXPECT_TRUE(reader.sample(-12.5_deg, 142_deg).has_value());
		const auto corner = reader.sample(-12_deg, 142_deg);
		ASSERT_TRUE(corner.has_value());
		EXPECT_EQ(7_m, *corner);
		EXPECT_TRUE(reader.exists(-12_deg, 142_deg));
		EXPECT_TRUE(reader.isLoaded(-12_deg, 142_deg));
		EXPECT_EQ(reader.tile(-13_deg, 141_deg), reader.tile(-12_deg, 142_deg));

		const units::degrees<> north(std::nextafter(-12.0, 0.0));
		const units::degrees<> east(std::nextafter(142.0, 180.0));
		expectFailure(reader.sample(north, 141.5_deg), TerrainError::OutsideCoverage);
		expectFailure(reader.sample(-12.5_deg, east), TerrainError::OutsideCoverage);
		expectFailure(reader.sample(north, east), TerrainError::OutsideCoverage);
	}

	TEST(DtedManagerCoverage, RejectsInvalidLocationsBeforeIndexing)
	{
		const DTEDTileManager reader("resources");
		const auto invalid = [&](units::degrees<> lat, units::degrees<> lon)
		{
			expectFailure(reader.sample(lat, lon), TerrainError::InvalidLocation);
			EXPECT_FALSE(reader.exists(lat, lon));
			EXPECT_FALSE(reader.isLoaded(lat, lon));
			EXPECT_THROW((void)reader.tile(lat, lon), tile_out_of_bounds);
			EXPECT_THROW((void)reader.elevation(lat, lon), TerrainException);
		};
		const units::degrees<> nan(std::numeric_limits<double>::quiet_NaN());
		const units::degrees<> infinity(std::numeric_limits<double>::infinity());
		invalid(nan, 141_deg);
		invalid(-13_deg, nan);
		invalid(infinity, 141_deg);
		invalid(-13_deg, infinity);
		invalid(-91_deg, 0_deg);
		invalid(91_deg, 0_deg);
		invalid(0_deg, -181_deg);
		invalid(0_deg, 181_deg);
		EXPECT_EQ(0u, reader.numLoadedTiles());
	}

	TEST(DtedManagerCoverage, CanReadWithoutRetainingTiles)
	{
		DTEDTileManager reader("resources");
		reader.setTileLimit(0);
		EXPECT_EQ(7_m, reader.elevation(-12_deg, 142_deg));
		EXPECT_FALSE(reader.isLoaded(-13_deg, 141_deg));
		EXPECT_EQ(0u, reader.numLoadedTiles());
		EXPECT_THROW((void)reader.tile(-13_deg, 141_deg), tile_invalid);
		reader.setTileLimit(1);
		EXPECT_EQ(7_m, reader.elevation(-12_deg, 142_deg));
		EXPECT_TRUE(reader.isLoaded(-13_deg, 141_deg));
	}

	TEST(DtedManagerCoverage, KeepsSamplesValidWhileTheCacheIsResized)
	{
		DTEDTileManager reader("resources");
		std::atomic<int> correct{};
		const auto sample = [&]
		{
			for (int i = 0; i < 8; ++i)
			{
				const auto height = reader.sample(-12_deg, 142_deg);
				if (height && *height == 7_m)
					++correct;
			}
		};
		{
			std::jthread first(sample), second(sample);
			for (int i = 0; i < 8; ++i)
			{
				reader.setTileLimit(0);
				reader.setTileLimit(1);
			}
		}
		EXPECT_EQ(16, correct.load());
		EXPECT_LE(reader.numLoadedTiles(), 1u);
	}

	TEST(DtedManagerCoverage, PreservesReadErrorsAndVoidsAcrossIndependentRoots)
	{
		const auto name = "dted-manager-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
		const auto root = fs::temp_directory_path() / name;
		ASSERT_TRUE(fs::create_directory(root));
		struct Cleanup
		{
			fs::path dir;
			~Cleanup()
			{
				std::error_code error;
				fs::remove_all(dir, error);
			}
		} cleanup{root};

		// Tiny malformed files identify which cells the pole and dateline selected.
		ASSERT_TRUE(std::ofstream(root / "w180_n89.dt1").put('x'));
		ASSERT_TRUE(std::ofstream(root / "e179_s90.dt1").put('x'));
		const auto local = root / "e141_s13.dt1";
		ASSERT_TRUE(fs::copy_file("resources/e141_s13.dt1", local));
		{
			std::fstream file(local, std::ios::in | std::ios::out | std::ios::binary);
			// First post follows the file header and the first meridian header.
			file.seekp(3428 + 8).write("\xff\xff", 2);
			ASSERT_TRUE(file.flush());
		}

		const DTEDTileManager reader(root);
		expectFailure(reader.sample(90_deg, -180_deg), TerrainError::ReadFailure);
		expectFailure(reader.sample(90_deg, 180_deg), TerrainError::ReadFailure);
		expectFailure(reader.sample(-90_deg, -180_deg), TerrainError::ReadFailure);
		expectFailure(reader.sample(-90_deg, 180_deg), TerrainError::ReadFailure);
		expectFailure(reader.sample(-90_deg, units::degrees<>(std::nextafter(180.0, 0.0))), TerrainError::ReadFailure);
		expectFailure(reader.sample(-90_deg, 0_deg), TerrainError::OutsideCoverage);
		EXPECT_THROW((void)reader.elevation(90_deg, 180_deg), TerrainException);
		EXPECT_FALSE(reader.isLoaded(90_deg, 180_deg));

		expectFailure(reader.sample(-13_deg, 141_deg), TerrainError::NoData);
		EXPECT_THROW((void)reader.elevation(-13_deg, 141_deg), TerrainException);
		const DTEDTileManager original("resources");
		const auto measured = original.sample(-13_deg, 141_deg);
		ASSERT_TRUE(measured.has_value());
		EXPECT_EQ(0_m, *measured);
	}
}
#endif
