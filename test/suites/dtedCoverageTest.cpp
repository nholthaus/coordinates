// SPDX-License-Identifier: MIT
#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
#include "dtedTile.h"
#include "tileException.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{
	using namespace units::literals;
	namespace fs = std::filesystem;

	class DtedCoverage : public testing::Test
	{
	protected:
		fs::path path;

		void SetUp() override
		{
			// Work beside the test binary, leaving the shared fixture untouched.
			const auto name = "coverage-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".dt1";
			ASSERT_TRUE(fs::copy_file("resources/e141_s13.dt1", name));
			path = name;
		}

		void TearDown() override
		{
			if (!path.empty())
			{
				EXPECT_TRUE(fs::remove(path));
			}
		}

		static units::degrees<> latitude(double row) { return units::degrees<>(-13.0 + row / 1200.0); }
		static units::degrees<> longitude(double column) { return units::degrees<>(141.0 + column / 1200.0); }

		static void expectVoid(const DTEDTile& tile, auto row, auto column)
		{
			try
			{
				(void)tile.elevation(row, column);
				FAIL() << "A void post contributed to a numeric elevation";
			}
			catch (const TerrainException& e)
			{
				EXPECT_EQ(TerrainError::NoData, e.error());
			}
		}
	};

	TEST_F(DtedCoverage, VoidOnlyInvalidatesContributingPosts)
	{
		{
			std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
			// DTED1 has 3428 header bytes and 1201 posts per meridian.
			const auto writePost = [&](int row, int column, const char* bytes)
			{
				file.seekp(3428 + column * (8 + 1201 * 2 + 4) + 8 + row * 2);
				file.write(bytes, 2);
			};
			for (int i = -1; i <= 2; ++i)
			{
				writePost(6, 700 + i, "\x80\x03");
				writePost(6 + i, 700, "\x80\x03");
			}
			writePost(7, 701, "\xff\xff");
			ASSERT_TRUE(file.flush());
		}

		const DTEDTile tile(path);
		expectVoid(tile, 7u, 701u);
		expectVoid(tile, latitude(7), longitude(701));
		expectVoid(tile, latitude(6.5), longitude(700.5));
		expectVoid(tile, latitude(5.5), longitude(699.5)); // outer corner of the cubic stencil
		expectVoid(tile, latitude(7), longitude(700.5));
		expectVoid(tile, latitude(6.5), longitude(701));
		EXPECT_EQ(0_m, tile.elevation(0u, 0u));
		EXPECT_EQ(-3_m, tile.elevation(6u, 700u));
		EXPECT_EQ(-3_m, tile.elevation(latitude(6), longitude(700)));
		EXPECT_EQ(-3_m, tile.elevation(latitude(6.5), longitude(700)));
		EXPECT_EQ(-3_m, tile.elevation(latitude(6), longitude(700.5)));
	}

	TEST_F(DtedCoverage, TruncatedDataAndHeadersNeverBecomeLoaded)
	{
		const DTEDTile tile(path);
		ASSERT_TRUE(tile.load());
		fs::resize_file(path, fs::file_size(path) - 1);
		EXPECT_THROW(tile.load(), tile_exception);
		EXPECT_FALSE(tile.isLoaded());
		EXPECT_THROW((void)tile.elevation(0u, 0u), tile_exception);
		fs::resize_file(path, 1);
		EXPECT_THROW((void)tile.metadata(), tile_exception);
		EXPECT_FALSE(tile.isLoaded());
	}

	TEST_F(DtedCoverage, InconsistentGridCannotSupplySamples)
	{
		{
			std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
			file.seekp(361).write("3601", 4); // DSI latitude count disagrees with UHL
			ASSERT_TRUE(file.flush());
		}
		const DTEDTile tile(path);
		EXPECT_THROW((void)tile.elevation(0u, 0u), tile_exception);
		EXPECT_FALSE(tile.isLoaded());
	}

	TEST_F(DtedCoverage, ExpandedExtentCannotRepeatAnEdgeBeyondCoverage)
	{
		{
			std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
			file.seekp(314).write("110000S", 7); // Advertise a second degree north of the tile.
			ASSERT_TRUE(file.flush());
		}
		const DTEDTile tile(path);
		EXPECT_THROW((void)tile.elevation(-11.5_deg, 141_deg), tile_exception);
		EXPECT_FALSE(tile.isLoaded());
	}
}
#endif
