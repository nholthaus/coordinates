// SPDX-License-Identifier: MIT
#if defined(COORDINATES_ENABLE_GEOTIFF) && COORDINATES_ENABLE_GEOTIFF

#include "geotiffterrain.h"
#include "coordinates.h"

#include <gdal.h>
#include <gdal_frmts.h>
#include <ogr_srs_api.h>
#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <memory>
#include <string>

namespace
{
	using namespace units::literals;
	using units::angle::degrees;
	using Frame = horizontalDatums::WGS84_G1674;
	using Ground = GeoTIFF<Frame, geoids::EGM96, TerrainSurface::Ground>;
	using Surface = Terrain<CopernicusDEM>;
	using Native = PositionGeodetic<Datum<horizontalDatums::WGS84_G1150>>;

	template<class P>
	concept acceptsPosition = requires(const Surface& field, const P& p) { field.elevation(p); };
	template<class T>
	concept measuresClearance = requires(const T& field, const Native& p) { field.heightAboveGround(p); };

	static_assert(std::same_as<Surface::elevation_type::vertical_reference, geoids::EGM2008>);
	static_assert(Surface::elevation_type::surface == TerrainSurface::TopSurface);
	static_assert(acceptsPosition<Native> && !acceptsPosition<LLA> && !measuresClearance<Surface>);
	static_assert(!std::constructible_from<Ground, std::filesystem::path>);

	class GeoTIFFTest : public testing::Test
	{
	protected:
		using Handle = std::unique_ptr<void, decltype(&GDALClose)>;
		const std::string file = std::string(testing::UnitTest::GetInstance()->current_test_info()->name()) + ".tif";
		const std::string cog = file + ".cog.tif";
		std::array<double, 6> transform{179.375, 0.25, 0, 72.0625, 0, -0.125};
		std::array<float, 6> pixels{-2, 0, 2, 6, 8, 10};

		void SetUp() override
		{
			GDALRegister_GTiff();
			GDALRegister_COG();
		}

		void TearDown() override
		{
			for (const auto& path : {file, cog})
			{
				std::filesystem::remove(path);
				std::filesystem::remove(path + ".msk");
				std::filesystem::remove(path + ".aux.xml");
			}
		}

		// A known plane, +2 m per column and +8 m per row. The last centre is exactly 180 E.
		void write(const char* crs = "EPSG:4326", const char* registration = "Point",
		           const char* unit = "", bool scaled = false, bool mask = false, bool fill = false)
		{
			Handle dataset(GDALCreate(GDALGetDriverByName("GTiff"), file.c_str(), 3, 2, 1, GDT_Float32, nullptr), GDALClose);
			ASSERT_TRUE(dataset);
			if (crs)
			{
				const std::unique_ptr<void, decltype(&OSRDestroySpatialReference)> srs(OSRNewSpatialReference(nullptr), OSRDestroySpatialReference);
				ASSERT_EQ(OGRERR_NONE, OSRSetFromUserInput(srs.get(), crs));
				ASSERT_EQ(CE_None, GDALSetSpatialRef(dataset.get(), srs.get()));
			}
			ASSERT_EQ(CE_None, GDALSetGeoTransform(dataset.get(), transform.data()));
			ASSERT_EQ(CE_None, GDALSetMetadataItem(dataset.get(), "AREA_OR_POINT", registration, nullptr));
			const auto band = GDALGetRasterBand(dataset.get(), 1);
			ASSERT_EQ(CE_None, GDALSetRasterUnitType(band, unit));
			if (scaled)
			{
				ASSERT_EQ(CE_None, GDALSetRasterScale(band, 2));
				ASSERT_EQ(CE_None, GDALSetRasterOffset(band, -10));
			}
			if (fill)
			{
				ASSERT_EQ(CE_None, GDALSetRasterNoDataValue(band, -9999));
			}
			ASSERT_EQ(CE_None, GDALRasterIO(band, GF_Write, 0, 0, 3, 2, pixels.data(), 3, 2, GDT_Float32, 0, 0));
			if (mask)
			{
				ASSERT_EQ(CE_None, GDALCreateMaskBand(band, GMF_PER_DATASET));
				std::array<unsigned char, 6> valid{255, 255, 255, 255, 0, 255};
				ASSERT_EQ(CE_None, GDALRasterIO(GDALGetMaskBand(band), GF_Write, 0, 0, 3, 2, valid.data(), 3, 2, GDT_Byte, 0, 0));
			}
		}

		void expectWrongReference() const
		{
			try
			{
				const Ground reader(file, RasterUnit::Meters);
				FAIL() << "An incompatible grid was accepted.";
			}
			catch (const TerrainException& error)
			{
				EXPECT_EQ(TerrainError::WrongReference, error.error());
			}
		}
	};

	TEST_F(GeoTIFFTest, LocalCOGPreservesSurfaceReferenceAndInterpolatesPointPosts)
	{
		write();
		{
			const Handle input(GDALOpen(file.c_str(), GA_ReadOnly), GDALClose);
			ASSERT_TRUE(input);
			const Handle output(GDALCreateCopy(GDALGetDriverByName("COG"), cog.c_str(), input.get(), 0, nullptr, nullptr, nullptr), GDALClose);
			ASSERT_TRUE(output);
		}
		const CopernicusDEM source{cog};
		const Terrain terrain{source};
		EXPECT_TRUE(source.grid().pointRegistered);
		EXPECT_DOUBLE_EQ(72, source.grid().north.raw());
		EXPECT_DOUBLE_EQ(179.5, source.grid().west.raw());
		EXPECT_DOUBLE_EQ(0.25, source.grid().longitudeStep.value());
		EXPECT_DOUBLE_EQ(0.125, source.grid().latitudeStep.value());
		const auto first = terrain.elevation(Native(72_deg, 179.5_deg, 500_m));
		ASSERT_TRUE(first);
		EXPECT_DOUBLE_EQ(-2, first->height.raw());
		EXPECT_DOUBLE_EQ(0, terrain.elevation(72_deg, 179.75_deg).value().height.raw());
		EXPECT_DOUBLE_EQ(3, terrain.elevation(71.9375_deg, 179.625_deg).value().height.raw());
		EXPECT_DOUBLE_EQ(10, terrain.elevation(71.875_deg, 180_deg).value().height.raw());
		EXPECT_DOUBLE_EQ(10, terrain.elevation(71.875_deg, -180_deg).value().height.raw());
		EXPECT_EQ(terrain.elevation(71.875_deg, -179.999_deg), std::unexpected(TerrainError::OutsideCoverage));
		const auto ellipsoid = terrainDetail::convertHeight<geoids::EGM2008, ellipsoids::WGS84>(72_deg, 179.5_deg, -2_m);
		EXPECT_EQ(ellipsoid, std::unexpected(TerrainError::ConversionUnavailable));
	}

	TEST_F(GeoTIFFTest, AreaCentresApplyScaleAndOffsetOnceAndRejectOutsideSupport)
	{
		write("EPSG:4326", "Area", "m", true);
		const Ground source{file, RasterUnit::Meters};
		const Terrain terrain{source};
		EXPECT_FALSE(source.grid().pointRegistered);
		EXPECT_THROW((CopernicusDEM{file}), TerrainException);
		EXPECT_DOUBLE_EQ(-14, terrain.elevation(72_deg, 179.5_deg).value().height.raw());
		EXPECT_DOUBLE_EQ(-4, terrain.elevation(71.9375_deg, 179.625_deg).value().height.raw());
		EXPECT_EQ(terrain.elevation(72.0625_deg, 179.375_deg), std::unexpected(TerrainError::OutsideCoverage));
		EXPECT_EQ(terrain.elevation(71.874_deg, 179.5_deg), std::unexpected(TerrainError::OutsideCoverage));
		const PositionGeodetic<datums::WGS84_G1674_MSL> site(71.9375_deg, 179.625_deg, 6_m);
		EXPECT_DOUBLE_EQ(10, terrain.heightAboveGround(site).value().raw());
	}

	TEST_F(GeoTIFFTest, UnscaledFillAndIndependentMaskInvalidateOnlyContributingPosts)
	{
		pixels[2] = -9999;
		write("EPSG:4326", "Point", "m", true, true, true);
		const Terrain terrain{Ground{file, RasterUnit::Meters}};
		EXPECT_DOUBLE_EQ(-10, terrain.elevation(72_deg, 179.75_deg).value().height.raw());
		EXPECT_DOUBLE_EQ(-12, terrain.elevation(72_deg, 179.625_deg).value().height.raw());
		EXPECT_EQ(terrain.elevation(72_deg, 180_deg), std::unexpected(TerrainError::NoData));
		EXPECT_EQ(terrain.elevation(72_deg, 179.875_deg), std::unexpected(TerrainError::NoData));
		EXPECT_EQ(terrain.elevation(71.875_deg, 179.75_deg), std::unexpected(TerrainError::NoData));
		EXPECT_EQ(terrain.elevation(71.9375_deg, 179.625_deg), std::unexpected(TerrainError::NoData));
		EXPECT_THROW((Ground{file, RasterUnit::Meters, -8888}), TerrainException);
	}

	TEST_F(GeoTIFFTest, CallerSuppliedFillAndInternationalFeet)
	{
		pixels[0] = -2.1f;
		write("EPSG:4326", "Point", "ft");
		expectWrongReference();
		const Terrain terrain{Ground{file, RasterUnit::Feet, -2.1}};
		EXPECT_EQ(terrain.elevation(72_deg, 179.5_deg), std::unexpected(TerrainError::NoData));
		EXPECT_DOUBLE_EQ(3.048, terrain.elevation(71.875_deg, 180_deg).value().height.raw());
	}

	TEST_F(GeoTIFFTest, RectangularSouthernPostsStopShortOfThePole)
	{
		constexpr double dx = 1.0 / 120, dy = 1.0 / 1200;
		transform = {-178 - dx / 2, dx, 0, -90 + 2.5 * dy, 0, -dy};
		pixels[5] = -9999;
		write("EPSG:4326", "Point", "m", false, false, true);
		const Terrain terrain{CopernicusDEM{file}};
		const auto last = terrain.elevation(degrees<>(-90 + dy), degrees<>(-178 + dx));
		EXPECT_DOUBLE_EQ(8, last.value().height.raw());
		EXPECT_EQ(terrain.elevation(-90_deg, -178_deg), std::unexpected(TerrainError::OutsideCoverage));
		EXPECT_EQ(terrain.elevation(degrees<>(-90 + dy), degrees<>(-178 + 1.5 * dx)), std::unexpected(TerrainError::NoData));
	}

#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
	TEST_F(GeoTIFFTest, CheckedSightlineDistinguishesARidgeFromAGap)
	{
		using Site = PositionGeodetic<datums::WGS84_G1674_MSL>;
		const Site observer(0_deg, 0_deg, 20_m), target(0_deg, 0.0007_deg, 20_m);
		LineOfSightOptions options;
		options.useEarthCurvature = false;
		options.initialBracketStep = 5_m;
		options.maxRange = 100_m;
		transform = {-0.0002, 0.0004, 0, 0.0002, 0, -0.0002};
		pixels = {0, 50, 0, 0, 50, 0};
		write();
		{
			const LineOfSight sight(observer, Terrain{Ground{file, RasterUnit::Meters}}, options);
			EXPECT_FALSE(sight.tryLineOfSightTerrain(target).value());
			const auto ridge = sight.tryTerrainIntersection(90_deg, 0_deg);
			ASSERT_TRUE(ridge && *ridge);
			// At a height of 20 m the linear incline reaches 20/50 of the first column interval.
			EXPECT_NEAR(0.00016, (**ridge).hit.longitude().raw(), 1e-8);
		}
		pixels[1] = -9999;
		write("EPSG:4326", "Point", "m", false, false, true);
		const LineOfSight gap(observer, Terrain{Ground{file, RasterUnit::Meters}}, options);
		EXPECT_EQ(gap.tryLineOfSightTerrain(target), std::unexpected(TerrainError::NoData));
	}
#endif

	TEST_F(GeoTIFFTest, AcceptsMatchingCompoundCRSAndRejectsDifferentVerticalReference)
	{
		write("EPSG:4326+3855");
		EXPECT_NO_THROW((CopernicusDEM{file}));
		expectWrongReference();
		write("EPSG:4326+5773");
		EXPECT_NO_THROW((Ground{file, RasterUnit::Meters}));
		EXPECT_THROW((CopernicusDEM{file}), TerrainException);
	}

	TEST_F(GeoTIFFTest, RejectsUnknownProjectedMismatchedRotatedAndReversedGrids)
	{
		EXPECT_THROW((Ground{file, RasterUnit::Meters}), TerrainException);
		write(nullptr);
		expectWrongReference();
		write("EPSG:3857");
		expectWrongReference();
		write("EPSG:4269");
		expectWrongReference();
		transform[2] = 0.01;
		write();
		expectWrongReference();
		transform[2] = 0;
		transform[5] = 0.125;
		write();
		expectWrongReference();
	}
}
#endif
