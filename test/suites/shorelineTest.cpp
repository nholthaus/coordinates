// SPDX-License-Identifier: MIT
#include "shoreline.h"
#include <chrono>
#include <gtest/gtest.h>

namespace
{
	class ShorelineTest : public ::testing::Test
	{
	protected:
		std::filesystem::path directory = "shoreline-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
		std::string           bytes;
		bool                  created = false;
		void                  SetUp() override
		{
			created = std::filesystem::create_directory(directory);
			ASSERT_TRUE(created);
		}
		void TearDown() override
		{
			if (created)
			{
				std::filesystem::remove(directory / "line.shp");
				std::filesystem::remove(directory / "shore.b");
				std::filesystem::remove(directory);
			}
		}
		void big(std::int32_t n)
		{
			for (int shift = 24; shift >= 0; shift -= 8)
				bytes += static_cast<char>((static_cast<unsigned>(n) >> shift) & 255);
		}
		void little(std::uint64_t n, int size = 4)
		{
			for (int shift = 0; shift < size * 8; shift += 8)
				bytes += static_cast<char>((n >> shift) & 255);
		}
		void save(const std::filesystem::path& file) const
		{
			std::ofstream out(file, std::ios::binary);
			ASSERT_TRUE(out << bytes);
		}
	};

	TEST_F(ShorelineTest, PolylineRequiresGeographicReference)
	{
		const auto file = directory / "line.shp";
		big(9994);
		bytes.resize(24);
		big(94);    // 100-byte header, 8-byte record header, 80-byte polyline
		little(1000);
		little(3);
		bytes.resize(100);
		big(1);
		big(40);
		little(3);
		bytes.resize(144);
		little(1);
		little(2);
		little(0);
		for (double value : {179.0, 68.0, 180.00000044181039, 69.0})
			little(std::bit_cast<std::uint64_t>(value), 8);
		save(file);
		EXPECT_THROW((void) coordinates::Shapefile(file), std::runtime_error);
		const coordinates::Shapefile line(file, coordinates::WGS84_G1674{});
		ASSERT_EQ(1u, line.paths().size());
		EXPECT_FALSE(line.paths().front().closed);
		ASSERT_EQ(2u, line.paths().front().points.size());
		EXPECT_DOUBLE_EQ(180., line.paths().front().points.back().longitude().to<units::angle::degrees<>>().to<double>());
		bytes.pop_back();
		save(file);
		EXPECT_THROW((void) coordinates::Shapefile(file, coordinates::WGS84_G1674{}), std::runtime_error);
	}

	TEST_F(ShorelineTest, IslandInsideLakeKeepsParent)
	{
		const auto file = directory / "shore.b";
		for (int level = 1; level <= 3; ++level)
		{
			big(10 * level);
			big(5);
			big((9 << 8) | level);
			bytes.resize(bytes.size() + 24);
			big(level == 1 ? -1 : 10 * (level - 1));
			big(-1);
			const int lo = level * 1000000, hi = 10000000 - lo;
			for (int xy : {lo, lo, hi, lo, hi, hi, lo, hi, lo, lo})
				big(xy);
		}
		save(file);
		const coordinates::GSHHG shore(file);
		ASSERT_EQ(3u, shore.paths().size());
		EXPECT_TRUE(shore.paths()[1].hole);
		EXPECT_FALSE(shore.paths()[2].hole);
		EXPECT_EQ(shore.polygons()[1].id, shore.polygons()[2].container);
		bytes.pop_back();
		save(file);
		EXPECT_THROW((void) coordinates::GSHHG(file), std::runtime_error);
	}
}    // namespace
