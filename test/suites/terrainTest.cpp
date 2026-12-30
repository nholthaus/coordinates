// SPDX-License-Identifier: MIT
#include "terrain.h"
#include "coordinates.h"

#include <gtest/gtest.h>
#include <limits>

namespace
{
	using namespace units::literals;
	using units::angle::degrees;
	using units::length::meters;

	using Frame = horizontalDatums::WGS84_G1674;
	using Ground = Elevation<Frame, geoids::EGM96, TerrainSurface::Ground>;
	using Roof = Elevation<Frame, ellipsoids::WGS84, TerrainSurface::TopSurface>;

	// A finite analytic surface with a missing strip. No tile, file, cache or process state.
	struct Plane
	{
		meters<> level;
		double west = 1;
		double east = 1;

		constexpr TerrainResult<Ground> sample(angles::Latitude lat, angles::Longitude lon) const
		{
			if (lat.raw() < -1 || lat.raw() > 1)
				return std::unexpected(TerrainError::OutsideCoverage);
			if (lon.raw() >= west && lon.raw() < east)
				return std::unexpected(TerrainError::NoData);
			return Ground{level};
		}
	};

	struct Canopy
	{
		constexpr TerrainResult<Roof> sample(angles::Latitude, angles::Longitude lon) const
		{ return Roof{lon.raw() == -180 ? 10_m : 20_m}; }
	};

	struct Untagged
	{
		meters<> sample(angles::Latitude, angles::Longitude) const;
	};

	template<class P>
	concept acceptsPoint = requires(const Terrain<Plane>& field, const P& p) { field.elevation(p); };

	template<class T>
	concept swapped = requires(const T& field, angles::Latitude lat, angles::Longitude lon) { field.elevation(lon, lat); };

	static_assert(is_terrain_source<Plane> && is_terrain_source<Canopy> && !is_terrain_source<Untagged>);
	static_assert(!std::constructible_from<Ground, heights::Ellipsoidal>);
	static_assert(!std::default_initializable<TerrainResult<Ground>>);
	static_assert(!std::convertible_to<Roof, Ground> && !swapped<Terrain<Plane>>);
	static_assert(acceptsPoint<LLA> && !acceptsPoint<PositionGeodetic<datums::NAD83>>);
	static_assert(Terrain{Plane{0_m}}.elevation(0_deg, 0_deg)->height.raw() == 0);
	static_assert(Terrain{Canopy{}}.elevation(0_deg, 180_deg)->height.raw() == 10);

	using SeaLevel = PositionGeodetic<datums::WGS84_G1674_MSL>;
	using heights::AboveGroundLevel;
	using ExplicitHeight = AboveGroundLevel<Terrain<Plane>>;
	static_assert(std::constructible_from<LLA, degrees<>, degrees<>, ExplicitHeight>);
	static_assert(!std::constructible_from<ECEF, meters<>, meters<>, ExplicitHeight>);
	static_assert(!std::constructible_from<PositionGeodetic<datums::NAD83>, degrees<>, degrees<>, ExplicitHeight>);
	static_assert(!std::constructible_from<LLA, degrees<>, degrees<>, AboveGroundLevel<Terrain<Canopy>>>);
	static_assert(!std::constructible_from<AboveGroundLevel<>, heights::Ellipsoidal>);
	static_assert(!std::constructible_from<AboveGroundLevel<>, heights::Orthometric>);
	static_assert(!std::convertible_to<ExplicitHeight, heights::Ellipsoidal>);
	static_assert(!std::convertible_to<ExplicitHeight, heights::Orthometric>);
	static_assert(!std::convertible_to<heights::Clearance, heights::Orthometric>);
#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
	static_assert(std::constructible_from<LLA, degrees<>, degrees<>, AboveGroundLevel<>>);
#else
	static_assert(!std::constructible_from<LLA, degrees<>, degrees<>, AboveGroundLevel<>>);
#endif

	template<class T>
	void expectError(const TerrainResult<T>& result, TerrainError error)
	{
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error(), error);
	}

	TEST(Terrain, ValidatesInputAndPreservesTheReasonForMissingData)
	{
		const Terrain field{Plane{-5_m, 0, 1}};
		const auto below = field.elevation(LLA(0_deg, -1_deg, 123_m));
		ASSERT_TRUE(below.has_value());
		EXPECT_EQ(-5, below->height.raw());
		expectError(field.elevation(0_deg, 0_deg), TerrainError::NoData);
		expectError(field.elevation(2_deg, 0_deg), TerrainError::OutsideCoverage);
		expectError(field.elevation(91_deg, 0_deg), TerrainError::InvalidLocation);
		expectError(field.elevation(0_deg, -181_deg), TerrainError::InvalidLocation);
		expectError(field.elevation(0_deg, degrees<>(std::numeric_limits<double>::quiet_NaN())), TerrainError::InvalidLocation);
		const Terrain invalid{Plane{meters<>(std::numeric_limits<double>::infinity())}};
		expectError(invalid.elevation(0_deg, 0_deg), TerrainError::ReadFailure);
	}

	TEST(Terrain, ResolvesClearanceAtTheSuppliedLocation)
	{
		const Terrain field{Plane{-5_m, 0.1, 0.2}};
		const SeaLevel mast(0_deg, 0_deg, AboveGroundLevel{100_ft, field}, 2020_yr);
		EXPECT_NEAR(25.48, mast.altitude().value(), 1e-10);
		EXPECT_EQ(2020_yr, mast.date());
		const auto height = field.heightAboveGround(mast);
		ASSERT_TRUE(height);
		EXPECT_NEAR(30.48, height->value(), 1e-10);
		EXPECT_DOUBLE_EQ(-5, SeaLevel(0_deg, 0_deg, AboveGroundLevel{0_m, field}).altitude().value());
		EXPECT_DOUBLE_EQ(-8, SeaLevel(0_deg, 0_deg, AboveGroundLevel{-3_m, field}).altitude().value());
		EXPECT_THROW((void)SeaLevel(0_deg, 0.15_deg, AboveGroundLevel{5_m, field}), TerrainException);
		EXPECT_THROW((void)SeaLevel(2_deg, 0_deg, AboveGroundLevel{5_m, field}), TerrainException);
		expectError(field.heightAboveGround(SeaLevel(0_deg, 0.15_deg, 3_m)), TerrainError::NoData);
#if defined(COORDINATES_ENABLE_EGM96) && COORDINATES_ENABLE_EGM96
		const LLA gps(0_deg, 0_deg, AboveGroundLevel{100_ft, field});
		EXPECT_NEAR(42.642, gps.altitude().value(), 1e-10);
		const auto clearance = field.heightAboveGround(gps);
		ASSERT_TRUE(clearance);
		EXPECT_NEAR(30.48, clearance->value(), 1e-10);
#else
		EXPECT_THROW((void)LLA(0_deg, 0_deg, AboveGroundLevel{5_m, field}), TerrainException);
		expectError(field.heightAboveGround(LLA(0_deg, 0_deg, 0_m)), TerrainError::ConversionUnavailable);
#endif
	}

#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
	TEST(Terrain, DtedIsASelectedSourceAndMissingGroundCannotDefineAGL)
	{
		const Terrain field{DTEDTiles{"resources"}};
		const auto site = field.elevation(LLA(-12.98_deg, 141.98_deg, 100_m));
		ASSERT_TRUE(site.has_value());
		EXPECT_NEAR(17.0, site->height.raw(), 1e-8);
		const SeaLevel mast(-12.98_deg, 141.98_deg, AboveGroundLevel{100_ft});
		const SeaLevel explicitMast(-12.98_deg, 141.98_deg, AboveGroundLevel{100_ft, field});
		EXPECT_NEAR(47.48, mast.altitude().value(), 1e-8);
		EXPECT_NEAR(47.48, explicitMast.altitude().value(), 1e-8);
		EXPECT_THROW((void)SeaLevel(-60_deg, 0_deg, AboveGroundLevel{100_ft}), TerrainException);
#if defined(COORDINATES_ENABLE_EGM96) && COORDINATES_ENABLE_EGM96
		const LLA gps(-12.98_deg, 141.98_deg, AboveGroundLevel{100_ft});
		EXPECT_NEAR(47.48, SeaLevel(gps).altitude().value(), 1e-8);
#endif
		const auto zero = field.elevation(-13_deg, 141_deg);
		ASSERT_TRUE(zero.has_value());
		EXPECT_EQ(0, zero->height.raw());
		expectError(field.elevation(-60_deg, 0_deg), TerrainError::OutsideCoverage);
		EXPECT_THROW((void)DTED::orthometricHeight(-60_deg, 0_deg), TerrainException);
	}
#endif

#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
	using Engine = LineOfSight<datums::WGS84_G1674, Terrain<Plane>>;
	static_assert(!std::constructible_from<Engine, LLA>);
	static_assert(!std::constructible_from<LineOfSight<datums::WGS84_G1674, Terrain<Canopy>>, LLA, Terrain<Canopy>>);
	static_assert(!std::constructible_from<LineOfSight<datums::NAD83, Terrain<Plane>>, PositionGeodetic<datums::NAD83>, Terrain<Plane>>);

	LineOfSightOptions flatOptions()
	{
		LineOfSightOptions options;
		options.useEarthCurvature = false;
		options.initialBracketStep = 30_m;
		options.maxRange = 100_m;
		return options;
	}

	// The flat reference and the WGS84 ellipsoid coincide. At the equator the front
	// of the ridge lies exactly 25 m east of the prime meridian.
	struct LevelReference
	{
		using reference_ellipsoid = ellipsoids::WGS84;
		static constexpr meters<> undulation(degrees<>, degrees<>) { return 0_m; }
	};

	struct Ridge
	{
		bool gap = false;
		static constexpr double west = 25.0 / 6378137.0 * 180.0 / std::numbers::pi;
		using Reading = Elevation<Frame, LevelReference, TerrainSurface::Ground>;
		TerrainResult<Reading> sample(angles::Latitude lat, angles::Longitude lon) const
		{
			if (lon.raw() < west || lat.raw() > 0.000001)
				return Reading{0_m};
			if (gap || lat.raw() < -0.000001)
				return std::unexpected(TerrainError::NoData);
			return Reading{50_m};
		}
	};

	TEST(Terrain, MountedVisibilityDistinguishesTheFirstDecisiveReason)
	{
		using Object = Entity<datums::WGS84_G1674>;
		const auto yaw = rotation::toQuaternion(rotation::EulerAngles(90_deg, 0_deg, 0_deg));
		Object base(ECEF(6378147_m, -5_m, 0_m), Pose(CartesianTuple(0_m, 0_m, 0_m), yaw));
		auto& sensor = base.attach(CartesianTuple(5_m, 0_m, 0_m));
		sensor.setFieldOfView(FieldOfView(5_deg, 5_deg));
		const Object east(ECEF(6378147_m, 80_m, 0_m));
		const Object ahead(ECEF(6378147_m, 15_m, 0_m));
		const Object aside(ECEF(6378147_m, 80_m, 40_m));
		const Object farSide(ECEF(-6378147_m, 0_m, 0_m));
		const Terrain field{Ridge{}};
		const Terrain missing{Ridge{true}};
		auto options = flatOptions();
		const auto blocked = sensor.visibility(east, field, options);
		ASSERT_TRUE(blocked);
		EXPECT_EQ(Visibility::BlockedByTerrain, blocked->status);
		ASSERT_TRUE(blocked->obstruction && blocked->slantRange);
		EXPECT_NEAR(Ridge::west, blocked->obstruction->longitude().value(), 1e-9);
		EXPECT_NEAR(25.0, blocked->slantRange->value(), 1e-3);
		const auto outside = sensor.visibility(aside, missing, options);
		ASSERT_TRUE(outside);
		EXPECT_EQ(Visibility::OutsideFieldOfView, outside->status);
		const auto clear = sensor.visibility(ahead, field, options);
		ASSERT_TRUE(clear);
		EXPECT_EQ(Visibility::Clear, clear->status);
		EXPECT_FALSE(clear->obstruction || clear->slantRange);
		expectError(sensor.visibility(east, missing, options), TerrainError::NoData);
		options.maxRange = 10_m;
		expectError(sensor.visibility(east, field, options), TerrainError::RangeLimit);
		const auto horizon = base.visibility(farSide, missing);
		ASSERT_TRUE(horizon);
		EXPECT_EQ(Visibility::BlockedByEllipsoid, horizon->status);
	}

	TEST(Terrain, TerrainMaskPreservesEachRayAndItsLocalAngles)
	{
		Entity<datums::WGS84_G1674> sensor(ECEF(6378147_m, 0_m, 0_m));
		const Terrain field{Ridge{}};
		EXPECT_THROW((void)sensor.terrainMask(field, 5_deg), std::logic_error);
		sensor.setFieldOfView(FieldOfView(CartesianTuple(0_m, 1_m, 0_m), 4_deg, 5_deg));
		EXPECT_THROW((void)sensor.terrainMask(field, 0_deg), std::invalid_argument);
		const auto mask = sensor.terrainMask(field, 5_deg, flatOptions());
		static_assert(std::same_as<decltype(mask[0].azimuth), angles::Azimuth>);
		static_assert(std::same_as<decltype(mask[0].elevation), angles::Elevation>);
		static_assert(std::same_as<decltype(mask[0].range), TerrainResult<std::optional<ranges::Euclidean>>>);
		ASSERT_EQ(9u, mask.size());
		EXPECT_NEAR(95.0, mask[1].azimuth.value(), 1e-9);
		EXPECT_NEAR(85.0, mask[7].azimuth.value(), 1e-9);
		EXPECT_NEAR(-4.0, mask[3].elevation.value(), 1e-9);
		EXPECT_NEAR(4.0, mask[5].elevation.value(), 1e-9);
		EXPECT_NEAR(90.0, mask[4].azimuth.value(), 1e-9);
		EXPECT_NEAR(0.0, mask[4].elevation.value(), 1e-9);
		for (const auto& sample : mask)
		{
			if (sample.azimuth.value() > 91.0)
				expectError(sample.range, TerrainError::NoData);
			else if (sample.azimuth.value() < 89.0)
			{
				ASSERT_TRUE(sample.range);
				EXPECT_FALSE(*sample.range);
			}
			else
			{
				ASSERT_TRUE(sample.range && *sample.range);
				const double elevation = sample.elevation.to<units::angle::radians<>>().value();
				EXPECT_NEAR(25.0 / std::cos(elevation), (**sample.range).value(), 1e-3);
			}
		}
	}

	TEST(Terrain, CoverageIsRequiredDuringSearchAndRefinement)
	{
		const SeaLevel site(0_deg, 0_deg, 20_m);
		const SeaLevel target(0_deg, 0.0006_deg, 20_m);
		const LineOfSight gap(site, Terrain{Plane{0_m, 0.0002, 0.0004}}, flatOptions());
		expectError(gap.tryTerrainIntersection(90_deg, 0_deg), TerrainError::NoData);
		expectError(gap.tryLineOfSightTerrain(target), TerrainError::NoData);
		EXPECT_THROW((void)gap.lineOfSightTerrain(target), TerrainException);
		EXPECT_THROW((void)gap.terrainIntersection(90_deg, 0_deg), TerrainException);

		// 30 m is blocked. Refinement at 15 m requires an unavailable sample.
		const LineOfSight refine(site, Terrain{Plane{0_m, 0.0001, 0.0002}}, flatOptions());
		expectError(refine.tryTerrainIntersection(90_deg, -45_deg), TerrainError::NoData);
		const LineOfSight outside(SeaLevel(2_deg, 0_deg, 20_m), Terrain{Plane{0_m}}, flatOptions());
		EXPECT_THROW((void)outside.observerAGL(), TerrainException);
		expectError(outside.tryTerrainIntersection(90_deg, 0_deg), TerrainError::OutsideCoverage);
		const LineOfSight missingOrigin(site, Terrain{Plane{0_m, -0.0001, 0.0001}}, flatOptions());
		expectError(missingOrigin.tryLineOfSightTerrain(target), TerrainError::NoData);
		EXPECT_TRUE(missingOrigin.lineOfSightTerrain(SeaLevel(0_deg, 0_deg, 50_m)));
		expectError(missingOrigin.tryTerrainIntersection(90_deg, 0_deg), TerrainError::NoData);
	}

	TEST(Terrain, CompleteMissAndConfirmedBlockageRemainDecisive)
	{
		const SeaLevel site(0_deg, 0_deg, 20_m);
		const LineOfSight los(site, Terrain{Plane{-5_m}}, flatOptions());
		EXPECT_EQ(25_m, los.observerAGL());
		const auto miss = los.tryTerrainIntersection(90_deg, 0_deg);
		ASSERT_TRUE(miss.has_value());
		EXPECT_FALSE(miss->has_value());
		EXPECT_TRUE(los.lineOfSightTerrain(SeaLevel(0_deg, 0.0006_deg, 20_m)));
		const auto hit = los.tryTerrainIntersection(90_deg, -45_deg);
		ASSERT_TRUE(hit && hit->has_value());
		EXPECT_NEAR(25.0, (**hit).range.value(), 0.001);
		expectError(los.tryLineOfSightTerrain(SeaLevel(0_deg, 0.002_deg, 20_m)), TerrainError::RangeLimit);
		EXPECT_FALSE(los.lineOfSightTerrain(SeaLevel(0_deg, 0.002_deg, -100_m)));
#if defined(COORDINATES_ENABLE_EGM96) && COORDINATES_ENABLE_EGM96
		const auto fromOtherSite = los.tryTerrainIntersection(ray(LLA(0_deg, 0_deg, 57.162_m), 90_deg, -45_deg));
		ASSERT_TRUE(fromOtherSite && fromOtherSite->has_value());
		EXPECT_NEAR(45.0, (**fromOtherSite).range.value(), 0.001);
#endif
	}

	TEST(Terrain, RespectsTheObserverAndTargetHeightReferences)
	{
		// EGM96 grid node (row 360, column 0) is +17.162 m. A GPS height of 20 m is 2.838 m MSL.
		const Terrain field{Plane{-5_m}};
		const LLA gps(0_deg, 0_deg, 20_m);
		const SeaLevel msl(0_deg, 0_deg, 2.838_m);
		const LineOfSight survey(gps, field, flatOptions());
		const LineOfSight site(msl, field, flatOptions());
		EXPECT_NEAR(7.838, site.observerAGL().value(), 1e-10);
		const auto beam = ray(gps, 90_deg, -45_deg);
#if defined(COORDINATES_ENABLE_EGM96) && COORDINATES_ENABLE_EGM96
		const Engine cartesian(ECEF(6378157_m, 0_m, 0_m), field, flatOptions());
		EXPECT_NEAR(7.838, survey.observerAGL().value(), 1e-10);
		EXPECT_NEAR(7.838, cartesian.observerAGL().value(), 1e-6);
		const auto hit = survey.terrainIntersection(90_deg, -45_deg);
		const auto fromRay = site.terrainIntersection(beam);
		ASSERT_TRUE(hit && fromRay);
		EXPECT_NEAR(7.838, hit->range.value(), 1e-4);
		EXPECT_NEAR(7.838, fromRay->range.value(), 1e-4);
		EXPECT_NEAR(-5, hit->rayHeight.value(), 1e-4);
		EXPECT_NEAR(-5, fromRay->hit.altitude().value(), 1e-4);
		EXPECT_NEAR(-5, SeaLevel(hit->hit).altitude().value(), 1e-4);
		// A target at 10 m ellipsoidal height is below this surface, one at 10 m MSL is above.
		const LLA low(0_deg, 0.0006_deg, 10_m);
		const SeaLevel high(0_deg, 0.0006_deg, 10_m);
		EXPECT_FALSE(survey.lineOfSightTerrain(low));
		EXPECT_FALSE(site.lineOfSightTerrain(low));
		EXPECT_TRUE(survey.lineOfSightTerrain(high));
		EXPECT_TRUE(site.lineOfSightTerrain(high));
#else
		EXPECT_THROW((void)survey.observerAGL(), TerrainException);
		expectError(survey.tryTerrainIntersection(90_deg, -45_deg), TerrainError::ConversionUnavailable);
		expectError(site.tryTerrainIntersection(beam), TerrainError::ConversionUnavailable);
		expectError(site.tryLineOfSightTerrain(gps), TerrainError::ConversionUnavailable);
		expectError(survey.tryLineOfSightTerrain(msl), TerrainError::ConversionUnavailable);
#endif
	}

	struct ThrowingModel
	{
		static meters<> orthometricHeight(degrees<>, degrees<>) { throw std::out_of_range("No elevation"); }
	};

	struct NonfiniteModel
	{
		static meters<> orthometricHeight(degrees<>, degrees<>) { return meters<>(std::numeric_limits<double>::quiet_NaN()); }
	};

	TEST(Terrain, LegacyFailuresNeverBecomeClearPaths)
	{
		const LLA site(0_deg, 0_deg, 20_m);
		const LineOfSight<datums::WGS84_G1674, ThrowingModel> broken(site, flatOptions());
		EXPECT_THROW((void)broken.terrainIntersection(90_deg, 0_deg), std::out_of_range);
		const LineOfSight<datums::WGS84_G1674, NonfiniteModel> invalid(site, flatOptions());
		expectError(invalid.tryTerrainIntersection(90_deg, 0_deg), TerrainError::ReadFailure);
#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED
		const LineOfSight<datums::WGS84_G1674_MSL> dted(SeaLevel(0_deg, 0_deg, 20_m), flatOptions());
		expectError(dted.tryTerrainIntersection(90_deg, 0_deg), TerrainError::OutsideCoverage);
#endif
	}
#endif
}
