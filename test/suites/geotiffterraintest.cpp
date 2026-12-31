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
#include <span>
#include <string>
#include <string_view>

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
		const std::array<std::filesystem::path, 4> tiles{file + ".nw.tif", file + ".ne.tif", file + ".sw.tif", file + ".se.tif"};
		std::array<double, 6> transform{179.375, 0.25, 0, 72.0625, 0, -0.125};
		std::array<float, 6> pixels{-2, 0, 2, 6, 8, 10};

		void SetUp() override
		{
			GDALRegister_GTiff();
			GDALRegister_COG();
		}

		void TearDown() override
		{
			for (const auto& tile : tiles)
				std::filesystem::remove(tile);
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
			writeGrid(file, 3, 2, pixels, crs, registration, unit, scaled, mask, fill);
		}

		void writeGrid(const std::string& path, int width, int height, std::span<float> values,
		               const char* crs, const char* registration, const char* unit, bool scaled, bool mask, bool fill)
		{
			ASSERT_EQ(values.size(), static_cast<std::size_t>(width * height));
			Handle dataset(GDALCreate(GDALGetDriverByName("GTiff"), path.c_str(), width, height, 1, GDT_Float32, nullptr), GDALClose);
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
			ASSERT_EQ(CE_None, GDALRasterIO(band, GF_Write, 0, 0, width, height, values.data(), width, height, GDT_Float32, 0, 0));
			if (mask)
			{
				ASSERT_EQ(CE_None, GDALCreateMaskBand(band, GMF_PER_DATASET));
				std::array<unsigned char, 6> valid{255, 255, 255, 255, 0, 255};
				ASSERT_EQ(CE_None, GDALRasterIO(GDALGetMaskBand(band), GF_Write, 0, 0, 3, 2, valid.data(), 3, 2, GDT_Byte, 0, 0));
			}
		}

		// Same asymmetric plane as the small fixture. Adjacent tiles omit shared posts.
		void plane(const char* registration, int missing = -1)
		{
			transform = {169.875, 0.25, 0, 72.0625, 0, -0.125};
			std::array<float, 24> whole{};
			for (int i = 0; i < 24; ++i)
				whole[i] = static_cast<float>(-2 + 2 * (i % 6) + 8 * (i / 6));
			writeGrid(file, 6, 4, whole, "EPSG:4326", registration, "m", false, false, false);
			for (int i = 0; i < 4; ++i)
			{
				const int x = 3 * (i % 2), y = 2 * (i / 2);
				transform[0] = 169.875 + x * 0.25;
				transform[3] = 72.0625 - y * 0.125;
				// Store the eastern tiles with a different scale and offset.
				for (int j = 0; j < 6; ++j)
				{
					const auto h = whole[(y + j / 3) * 6 + x + j % 3];
					pixels[j] = x ? (h + 10) / 2 : h;
				}
				if (i == missing)
					pixels[0] = -9999;
				writeGrid(tiles[i].string(), 3, 2, pixels, "EPSG:4326", registration, "m", x != 0, false, i == missing);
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

	TEST_F(GeoTIFFTest, TileEdgesAndFourWayCornerMatchOneGridRegardlessOfFileOrder)
	{
		plane("Point");
		const Terrain whole{CopernicusDEM{file}};
		const Terrain forward{CopernicusDEM{tiles}};
		const CopernicusDEM reversed{tiles[3], tiles[2], tiles[1], tiles[0]};
		const Terrain backward{reversed};
		EXPECT_EQ(reversed.grid().file, tiles[3]);
		EXPECT_EQ(reversed.grid(3).file, tiles[0]);
		for (int i = 0; i <= 20; ++i)
			for (int j = 0; j <= 12; ++j)
			{
				const Native p(degrees<>(72 - j / 32.), degrees<>(170 + i / 16.), 0_m);
				const double expected = whole.elevation(p).value().height.raw();
				EXPECT_DOUBLE_EQ(-2 + i / 2. + 2 * j, expected);
				EXPECT_DOUBLE_EQ(expected, forward.elevation(p).value().height.raw());
				EXPECT_DOUBLE_EQ(expected, backward.elevation(p).value().height.raw());
			}
	}

	TEST_F(GeoTIFFTest, AreaSeamsRequireOnlyContributingNeighboursAndPropagateVoids)
	{
		plane("Area", 3);
		const Terrain incomplete{Ground{{tiles[0], tiles[1], tiles[2]}, RasterUnit::Meters}};
		const Terrain field{Ground{tiles, RasterUnit::Meters}};
		EXPECT_DOUBLE_EQ(11, incomplete.elevation(71.875_deg, 170.625_deg).value().height.raw());
		EXPECT_DOUBLE_EQ(14, field.elevation(71.8125_deg, 170.5_deg).value().height.raw());
		EXPECT_EQ(incomplete.elevation(71.8125_deg, 170.625_deg), std::unexpected(TerrainError::OutsideCoverage));
		EXPECT_EQ(field.elevation(71.8125_deg, 170.625_deg), std::unexpected(TerrainError::NoData));
		EXPECT_EQ(field.elevation(71.75_deg, 170.75_deg), std::unexpected(TerrainError::NoData));
		EXPECT_EQ(field.elevation(72_deg, 171.375_deg), std::unexpected(TerrainError::OutsideCoverage));
	}

	TEST_F(GeoTIFFTest, AdjacentPostsAndAreaCentresCanStraddleTheAntimeridian)
	{
		// The GLO-90 files at 71 N are spaced 9 arcseconds across and 3 down.
		constexpr double dx = 1. / 400, dy = 1. / 1200;
		for (const auto registration : {"Point", "Area"})
		{
			const double shift = std::string_view(registration) == "Point" ? 0. : dx / 2;
			transform = {180 - 3.5 * dx + shift, dx, 0, 72 + dy / 2, 0, -dy};
			pixels = {-2, 0, 2, 6, 8, 10};
			writeGrid(file, 3, 2, pixels, "EPSG:4326", registration, "m", false, false, false);
			transform[0] = -180 - dx / 2 + shift;
			pixels = {4, 6, 8, 12, 14, 16};
			writeGrid(cog, 3, 2, pixels, "EPSG:4326", registration, "m", false, false, false);
			const Terrain field{Ground{{file, cog}, RasterUnit::Meters}};
			EXPECT_NEAR(3, field.elevation(72_deg, degrees<>(180 - dx / 2 + shift)).value().height.raw(), 1e-9);
			EXPECT_NEAR(shift == 0 ? 4 : 3, field.elevation(72_deg, -180_deg).value().height.raw(), 1e-9);
			EXPECT_EQ(field.elevation(72_deg, -180_deg)->height.raw(), field.elevation(72_deg, 180_deg)->height.raw());
			EXPECT_EQ(field.elevation(72_deg, 0_deg), std::unexpected(TerrainError::OutsideCoverage));
		}
	}

#ifdef COORDINATES_TEST_COPERNICUS_DIR
	TEST_F(GeoTIFFTest, CopernicusGLO90AcrossTheDateLineMatchesNativeEdgeColumns)
	{
		const std::filesystem::path directory{COORDINATES_TEST_COPERNICUS_DIR};
		const auto left = directory / "Copernicus_DSM_COG_30_N71_00_E179_00_DEM.tif";
		const auto right = directory / "Copernicus_DSM_COG_30_N71_00_W180_00_DEM.tif";
		const Terrain eastward{CopernicusDEM{left, right}};
		const Terrain westward{CopernicusDEM{right, left}};
		std::array<double, 1200> a{}, b{};
		const auto column = [](const std::filesystem::path& path, int x, auto& raw)
		{
			const Handle input(GDALOpen(path.string().c_str(), GA_ReadOnly), GDALClose);
			ASSERT_TRUE(input);
			ASSERT_EQ(400, GDALGetRasterXSize(input.get()));
			ASSERT_EQ(1200, GDALGetRasterYSize(input.get()));
			ASSERT_EQ(CE_None, GDALRasterIO(GDALGetRasterBand(input.get(), 1), GF_Read, x, 0, 1, 1200,
			                                raw.data(), 1, 1200, GDT_Float64, 0, 0));
		};
		ASSERT_NO_FATAL_FAILURE(column(left, 399, a));
		ASSERT_NO_FATAL_FAILURE(column(right, 0, b));
		EXPECT_NE(a, b);
		for (int i = 0; i < 1200; ++i)
		{
			const degrees<> lat(72 - i / 1200.);
			for (const double f : {0., 0.25, 0.5, 0.75, 1.})
			{
				const degrees<> lon(180 - (1 - f) / 400.);
				const double h = (1 - f) * a[i] + f * b[i];
				ASSERT_NEAR(h, eastward.elevation(lat, lon).value().height.raw(), 1e-7);
				ASSERT_NEAR(h, westward.elevation(lat, lon).value().height.raw(), 1e-7);
			}
		}
	}
#endif

	TEST_F(GeoTIFFTest, RejectsConflictingReferencesRegistrationSpacingPhaseAndDuplicatePosts)
	{
		plane("Point");
		const auto check = [&]
		{
			try
			{
				const Ground source{{tiles[0], file}, RasterUnit::Meters};
				FAIL() << "Incompatible terrain grids were accepted.";
			}
			catch (const TerrainException& error)
			{
				EXPECT_EQ(TerrainError::WrongReference, error.error());
			}
		};
		check(); // The whole grid overlaps the northwest tile.
		write("EPSG:4326+3855");
		check();
		write("EPSG:4326", "Area");
		check();
		transform[1] = 0.125;
		write();
		check();
		transform[1] = 0.25;
		transform[0] += 0.03125;
		write();
		check();
	}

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

	template<class P>
	concept samplesUSGS = requires(const Terrain<USGS3DEP>& field, const P& p) { field.elevation(p); };

	using USGSElevation = Terrain<USGS3DEP>::elevation_type;
	static_assert(!is_horizontal_datum<terrainReferences::NAD83>);
	static_assert(!is_vertical_datum<terrainReferences::NAVD88>);
	static_assert(std::same_as<USGSElevation::horizontal_datum, terrainReferences::NAD83>);
	static_assert(std::same_as<USGSElevation::vertical_reference, terrainReferences::NAVD88>);
	static_assert(std::same_as<USGSElevation::height_type, heights::Orthometric>);
	static_assert(USGSElevation::surface == TerrainSurface::Ground);
	static_assert(!samplesUSGS<Native> && !samplesUSGS<PositionGeodetic<datums::NAD83>>);

	TEST_F(GeoTIFFTest, NativeNAD83SamplesRequireMatchingAreaMetadata)
	{
		transform = {-71.125, 0.25, 0, 42.0625, 0, -0.125};
		pixels[2] = -9999;
		write("EPSG:4269", "Area", "m", false, false, true);
		expectWrongReference();
		{
			const Terrain terrain{USGS3DEP{file}};
			EXPECT_DOUBLE_EQ(-2, terrain.elevation(42_deg, -71_deg).value().height.raw());
			EXPECT_DOUBLE_EQ(0, terrain.elevation(42_deg, -70.75_deg).value().height.raw());
			EXPECT_DOUBLE_EQ(3, terrain.elevation(41.9375_deg, -70.875_deg).value().height.raw());
			EXPECT_EQ(terrain.elevation(42_deg, -70.5_deg), std::unexpected(TerrainError::NoData));
			EXPECT_EQ(terrain.elevation(42_deg, -70.625_deg), std::unexpected(TerrainError::NoData));
		}
		write("EPSG:4269+5703", "Area", "m", false, false, true);
		EXPECT_NO_THROW((USGS3DEP{file}));
		write("EPSG:4269+5773", "Area", "m", false, false, true);
		EXPECT_THROW((USGS3DEP{file}), TerrainException);
		write("EPSG:4326", "Area", "m", false, false, true);
		EXPECT_THROW((USGS3DEP{file}), TerrainException);
		write("EPSG:6318", "Area", "m", false, false, true);
		EXPECT_THROW((USGS3DEP{file}), TerrainException);
		write(nullptr, "Area", "m", false, false, true);
		EXPECT_THROW((USGS3DEP{file}), TerrainException);
		write("EPSG:4269", "Point", "m", false, false, true);
		EXPECT_THROW((USGS3DEP{file}), TerrainException);
		write("EPSG:4269", "Area", "ft", false, false, true);
		EXPECT_THROW((USGS3DEP{file}), TerrainException);
		write("EPSG:4269", "Area", "m");
		EXPECT_THROW((USGS3DEP{file}), TerrainException);
	}

#ifdef COORDINATES_TEST_3DEP_FILE
	TEST_F(GeoTIFFTest, CapeCodMatchesIndependentTIFFSamples)
	{
		// Values decoded directly with libtiff. See docs/geotiff.md for the pixel indices and weights.
		const USGS3DEP source{COORDINATES_TEST_3DEP_FILE};
		const Terrain terrain{source};
		const auto& grid = source.grid();
		EXPECT_EQ(3612, grid.rows);
		EXPECT_EQ(3612, grid.columns);
		EXPECT_FALSE(grid.pointRegistered);
		EXPECT_EQ(-999999, grid.noData);
		EXPECT_NEAR(42.001527777695408, grid.north.raw(), 1e-12);
		EXPECT_NEAR(-70.001527778193349, grid.west.raw(), 1e-12);
		EXPECT_DOUBLE_EQ(0, terrain.elevation(42.001527777695408_deg, -70.001527778193349_deg).value().height.raw());
		EXPECT_EQ(terrain.elevation(42.001527777695408_deg, -70.0016_deg), std::unexpected(TerrainError::OutsideCoverage));
		EXPECT_DOUBLE_EQ(0, terrain.elevation(42.001249999917619_deg, -69.998472222634945_deg).value().height.raw());
		EXPECT_EQ(terrain.elevation(42.001249999917619_deg, -69.998194444856907_deg), std::unexpected(TerrainError::NoData));
		EXPECT_EQ(terrain.elevation(42.001249999917619_deg, -69.998333333745926_deg), std::unexpected(TerrainError::NoData));
		EXPECT_DOUBLE_EQ(-0.0051394100300967693,
		                 terrain.elevation(41.984305555472609_deg, -69.984027778177079_deg).value().height.raw());
		EXPECT_DOUBLE_EQ(6.3447914123535156,
		                 terrain.elevation(41.971805555472194_deg, -70.001250000415311_deg).value().height.raw());
		EXPECT_NEAR(8.988998696208, terrain.elevation(41.971597222138854_deg, -70.001180555970805_deg).value().height.raw(), 1e-8);
	}
#endif
}
#endif
