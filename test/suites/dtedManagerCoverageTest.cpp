// SPDX-License-Identifier: MIT
#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED

#include "dtedTileManager.h"
#include "tileException.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>

namespace
{
	using namespace units::literals;
	namespace fs = std::filesystem;

	void expectFailure(const TerrainResult<units::meters<>>& result, TerrainError error)
	{
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(error, result.error());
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
