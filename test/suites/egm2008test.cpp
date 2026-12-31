// SPDX-License-Identifier: MIT
#if defined(COORDINATES_ENABLE_GEOTIFF) && COORDINATES_ENABLE_GEOTIFF
#include "geotiffterrain.h"
#include "coordinates.h"

#include <gdal.h>
#include <gdal_frmts.h>
#include <ogr_srs_api.h>
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <type_traits>

namespace
{
	using namespace units::literals;
	using Model = geoids::EGM2008;
	using Surface = Terrain<CopernicusDEM>;
	using Frame = horizontalDatums::WGS84_G1150;
	using EllipsoidalSurface = Elevation<Frame, ellipsoids::WGS84, TerrainSurface::TopSurface>;

	template<class Grid, class Correction>
	concept corrects = requires(const Grid& grid, const Correction& model) {
		{ grid.elevation(0_deg, 0_deg, model) } -> std::same_as<TerrainResult<EllipsoidalSurface>>;
	};
	static_assert(corrects<Surface, Model> && !corrects<Surface, geoids::EGM96>);
	template<class P>
	concept acceptsSite = requires(const Surface& field, const P& p, const Model& model) {
		{ field.elevation(p, model) } -> std::same_as<TerrainResult<EllipsoidalSurface>>;
	};
	using Native = PositionGeodetic<Datum<Frame>>;
	static_assert(acceptsSite<Native> && !acceptsSite<LLA>);
	static_assert(!corrects<Terrain<GeoTIFF<Frame, geoids::EGM96, TerrainSurface::Ground>>, Model>);
	static_assert(!std::is_invocable_v<decltype(&Model::ellipsoidal), Model, angles::Latitude,
	                                   angles::Longitude, heights::Ellipsoidal>);

	class EGM2008Test : public testing::Test
	{
	protected:
		const std::string file = std::string(testing::UnitTest::GetInstance()->current_test_info()->name()) + ".tif";

		void TearDown() override
		{
			std::filesystem::remove(file);
			std::filesystem::remove(file + ".aux.xml");
		}

		// Sparse global grid. The four written posts straddle the antimeridian.
		void write(const char* target = "3855")
		{
			GDALRegister_GTiff();
			char sparse[] = "SPARSE_OK=YES", tiled[] = "TILED=YES";
			char* options[] = {sparse, tiled, nullptr};
			const std::unique_ptr<void, decltype(&GDALClose)> grid(
			    GDALCreate(GDALGetDriverByName("GTiff"), file.c_str(), 8640, 4321, 1, GDT_Float32, options), GDALClose);
			ASSERT_TRUE(grid);
			const std::unique_ptr<void, decltype(&OSRDestroySpatialReference)> srs(
			    OSRNewSpatialReference(nullptr), OSRDestroySpatialReference);
			ASSERT_EQ(OGRERR_NONE, OSRImportFromEPSG(srs.get(), 4979));
			ASSERT_EQ(CE_None, GDALSetSpatialRef(grid.get(), srs.get()));
			constexpr double step = 1. / 24;
			std::array<double, 6> transform{-180 - step / 2, step, 0, 90 + step / 2, 0, -step};
			ASSERT_EQ(CE_None, GDALSetGeoTransform(grid.get(), transform.data()));
			ASSERT_EQ(CE_None, GDALSetMetadataItem(grid.get(), "AREA_OR_POINT", "Point", nullptr));
			ASSERT_EQ(CE_None, GDALSetMetadataItem(grid.get(), "TYPE", "VERTICAL_OFFSET_GEOGRAPHIC_TO_VERTICAL", nullptr));
			ASSERT_EQ(CE_None, GDALSetMetadataItem(grid.get(), "target_crs_epsg_code", target, nullptr));
			const auto band = GDALGetRasterBand(grid.get(), 1);
			GDALSetDescription(band, "geoid_undulation");
			ASSERT_EQ(CE_None, GDALSetRasterUnitType(band, "metre"));
			ASSERT_EQ(CE_None, GDALSetRasterNoDataValue(band, -9999));
			std::array<float, 2> west{4, 8}, east{-8, -4};
			ASSERT_EQ(CE_None, GDALRasterIO(band, GF_Write, 0, 2160, 1, 2, west.data(), 1, 2, GDT_Float32, 0, 0));
			ASSERT_EQ(CE_None, GDALRasterIO(band, GF_Write, 8639, 2160, 1, 2, east.data(), 1, 2, GDT_Float32, 0, 0));
		}
	};

	TEST_F(EGM2008Test, LocalGridOrExplicitFailure)
	{
		EXPECT_EQ(Model{}.undulation(0_deg, 0_deg), std::unexpected(TerrainError::ConversionUnavailable));
		EXPECT_THROW((void)Model{file}, TerrainException);
		write("5773");
		try
		{
			(void)Model{file};
			FAIL() << "The EGM96 target was accepted";
		}
		catch (const TerrainException& e)
		{
			EXPECT_EQ(e.error(), TerrainError::WrongReference);
		}
	}

	TEST_F(EGM2008Test, InterpolatesAcrossLongitudeWrap)
	{
		write();
		const Model model(file);
		using DEM = GeoTIFF<Frame, ellipsoids::WGS84, TerrainSurface::Ground>;
		EXPECT_THROW((void)DEM(file, RasterUnit::Meters), TerrainException);
		EXPECT_EQ(model.undulation(0_deg, 0_deg), std::unexpected(TerrainError::NoData));
		EXPECT_EQ(model.undulation(91_deg, 0_deg), std::unexpected(TerrainError::InvalidLocation));
		for (const auto lon : {-180_deg, 180_deg})
		{
			const auto n = model.undulation(0_deg, lon);
			ASSERT_TRUE(n);
			EXPECT_DOUBLE_EQ(n->value(), 4);
		}
		const auto lat = -1_deg / 48., lon = 180_deg - 1_deg / 32.;
		const auto n = model.undulation(lat, lon);
		ASSERT_TRUE(n);
		EXPECT_NEAR(n->value(), -3, 1e-10);
		const auto h = model.ellipsoidal(lat, lon, heights::Orthometric(30_m));
		const auto H = model.orthometric(lat, lon, heights::Ellipsoidal(30_m));
		ASSERT_TRUE(h && H);
		EXPECT_NEAR(h->raw(), 27, 1e-10);
		EXPECT_NEAR(H->raw(), 33, 1e-10);
	}

	TEST_F(EGM2008Test, ConvertsOnlyAfterSuccessfulSurfaceLookup)
	{
		struct Posts
		{
			[[nodiscard]] Surface::result_type sample(angles::Latitude lat, angles::Longitude) const
			{
				if (lat.raw() != 0)
					return std::unexpected(TerrainError::OutsideCoverage);
				return Surface::elevation_type{heights::Orthometric(30_m)};
			}
		};
		write();
		const Model model(file);
		const Terrain terrain{Posts{}};
		EXPECT_EQ(terrain.elevation(0_deg, 180_deg, Model{}), std::unexpected(TerrainError::ConversionUnavailable));
		EXPECT_EQ(terrain.elevation(1_deg, 180_deg, model), std::unexpected(TerrainError::OutsideCoverage));
		EXPECT_EQ(terrain.elevation(0_deg, 0_deg, model), std::unexpected(TerrainError::NoData));
		const auto height = terrain.elevation(0_deg, 180_deg, model);
		ASSERT_TRUE(height);
		EXPECT_DOUBLE_EQ(height->height.raw(), 34);
		const Native site(0_deg, -180_deg, 800_m);
		const auto typed = terrain.elevation(site, model);
		ASSERT_TRUE(typed);
		EXPECT_DOUBLE_EQ(typed->height.raw(), 34);
	}

#ifdef COORDINATES_TEST_EGM2008_FILE
	TEST(EGM2008Grid, IndependentGridInterpolation)
	{
		// Run the same input posts through PROJ's independent vertical grid evaluator.
		const std::filesystem::path path(COORDINATES_TEST_EGM2008_FILE);
		const Model model(path);
		const auto operation = "+proj=pipeline +step +proj=unitconvert +xy_in=deg +xy_out=rad "
		                       "+step +proj=vgridshift +multiplier=1 +grids=\"" + path.generic_string() +
		                       "\" +step +proj=unitconvert +xy_in=rad +xy_out=deg";
		const std::unique_ptr<std::remove_pointer_t<OGRCoordinateTransformationOptionsH>, decltype(&OCTDestroyCoordinateTransformationOptions)> options(
		    OCTNewCoordinateTransformationOptions(), OCTDestroyCoordinateTransformationOptions);
		ASSERT_TRUE(options);
		ASSERT_TRUE(OCTCoordinateTransformationOptionsSetOperation(options.get(), operation.c_str(), false));
		const std::unique_ptr<void, decltype(&OCTDestroyCoordinateTransformation)> transform(
		    OCTNewCoordinateTransformationEx(nullptr, nullptr, options.get()), OCTDestroyCoordinateTransformation);
		ASSERT_TRUE(transform);
		for (double lat : {-89.991, -42.36, -25.358, 0., 41.903, 71.003, 89.991})
			for (double lon : {-180., -179.999, -74.006, 0., 12.496, 147.1, 179.991, 180.})
			{
				double x = lon, y = lat, z = 0;
				ASSERT_TRUE(OCTTransform(transform.get(), 1, &x, &y, &z));
				const auto n = model.undulation(units::angle::degrees<>(lat), units::angle::degrees<>(lon));
				ASSERT_TRUE(n);
				EXPECT_NEAR(n->value(), z, 0.00002) << lat << ", " << lon;
			}
	}

	TEST(EGM2008Grid, PublishedHarmonicCheckpoints)
	{
		const Model model(COORDINATES_TEST_EGM2008_FILE);
		// NGA HARMONIC_SYNTH_WGS84, OUTPUT.DAT. Reported longitudes converted to signed degrees.
		for (const auto& [lat, lon, offset] : std::array{
		         std::array{37., -119., -26.151}, std::array{36., -117.016667, -29.170},
		         std::array{90., 0., 14.899}, std::array{-90., 0., -30.150}})
		{
			using units::angle::degrees;
			const auto h = model.ellipsoidal(degrees<>(lat), degrees<>(lon), heights::Orthometric(100_m));
			const auto H = model.orthometric(degrees<>(lat), degrees<>(lon), heights::Ellipsoidal(100_m));
			ASSERT_TRUE(h && H);
			EXPECT_NEAR(h->raw(), 100 + offset, 0.011);
			EXPECT_NEAR(H->raw(), 100 - offset, 0.011);
		}
	}
#endif
}
#endif
