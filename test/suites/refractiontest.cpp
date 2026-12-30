// SPDX-License-Identifier: MIT
#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
#include "lineOfSight.h"

#include <gtest/gtest.h>
#include <limits>

namespace
{
	using namespace units::literals;
	using units::length::meters;
	using units::angle::degrees;
	using units::angle::radians;
	using Site = PositionGeodetic<datums::WGS84_G1674>;
	constexpr double a = 6378137; // WGS 84 equatorial radius in metres
	constexpr EarthRadiusFactor standard{4.0 / 3.0};

	// Equatorial arcs give independent control over distance, without the navigation solver.
	Site east(meters<> distance, meters<> height = 10_m)
	{
		return Site(0_deg, radians<>(distance.raw() / a), height);
	}

	struct Level
	{
		using reference_ellipsoid = ellipsoids::WGS84;
		static meters<> undulation(degrees<>, degrees<>) { return 0_m; }
	};

	template<class Reference = Level>
	struct Profile
	{
		meters<> floor{};
		meters<> ridge{};
		bool gap = false;

		using Reading = Elevation<horizontalDatums::WGS84_G1674, Reference, TerrainSurface::Ground>;
		TerrainResult<Reading> sample(angles::Latitude, angles::Longitude lon) const
		{
			const double distance = a * lon.to<radians<>>().raw();
			if (distance < 9000 || distance > 11000)
				return Reading{floor};
			if (gap)
				return std::unexpected(TerrainError::NoData);
			return Reading{floor + ridge};
		}
	};

	LineOfSightOptions sampling()
	{
		LineOfSightOptions options;
		options.initialBracketStep = 250_m;
		options.bracketGrowth = 1;
		return options;
	}

	using Engine = LineOfSight<datums::WGS84_G1674, Terrain<Profile<>>>;
	template<class Factor>
	concept acceptsFactor = requires(const Engine& view, Site target, Factor factor) { view.visibility(target, factor); };

	static_assert(acceptsFactor<EarthRadiusFactor> && !acceptsFactor<double> && !acceptsFactor<meters<>>);
	static_assert(!std::convertible_to<double, EarthRadiusFactor>);

	TEST(Refraction, geometricDefaultAndPerQueryOverride)
	{
		const LineOfSight view(east(0_m), Terrain{Profile<>{}}, sampling());
		const auto target = east(24_km);
		const auto normal = view.visibility(target);
		const auto unit = view.visibility(target, EarthRadiusFactor{1});
		const auto longer = view.visibility(target, standard);
		ASSERT_TRUE(normal && unit && longer);
		EXPECT_EQ(Visibility::BlockedByEllipsoid, normal->status);
		EXPECT_EQ(normal->status, unit->status);
		EXPECT_EQ(Visibility::Clear, longer->status);
		EXPECT_FALSE(view.lineOfSightEllipsoid(target));
		EXPECT_FALSE(view.lineOfSightTerrain(target));

		const auto shorter = view.visibility(east(20_km), EarthRadiusFactor{0.7});
		ASSERT_TRUE(shorter);
		EXPECT_EQ(Visibility::BlockedByEllipsoid, shorter->status);
		EXPECT_TRUE(view.lineOfSightTerrain(east(20_km)));
	}

	TEST(Refraction, geometricLimbStillBlocksAfterCheckingTerrain)
	{
		const auto target = east(24_km);
		auto options = sampling();
		for (bool early : {true, false})
		{
			options.preferFastEarlyOut = early;
			// The chord dips below the ellipsoid but stays above the -5 m floor.
			const LineOfSight view(east(0_m), Terrain{Profile<>{-5_m}}, options);
			const auto blocked = view.visibility(target);
			ASSERT_TRUE(blocked);
			EXPECT_EQ(Visibility::BlockedByEllipsoid, blocked->status);
			EXPECT_FALSE(view.lineOfSightTerrain(target));
			EXPECT_TRUE(view.lineOfSightTerrain(east(20_km)));

			const LineOfSight ridge(east(0_m), Terrain{Profile<>{-5_m, 10_m}}, options);
			const auto result = ridge.visibility(target);
			ASSERT_TRUE(result);
			EXPECT_EQ(early ? Visibility::BlockedByEllipsoid : Visibility::BlockedByTerrain, result->status);
		}
	}

	TEST(Refraction, unequalHeightsAgainstExactSphericalHorizon)
	{
		// Exact tangent arcs on a sphere, independent of the implementation's quadratic profile.
		constexpr double radius = 4 * a / 3;
		const double horizon = radius * (std::acos(radius / (radius + 10)) + std::acos(radius / (radius + 40)));
		auto options = sampling();
		options.initialBracketStep = 50_km; // even the first interior sample would miss the limb
		for (bool early : {true, false})
		{
			options.preferFastEarlyOut = early;
			const LineOfSight view(east(0_m), Terrain{Profile<>{-5_m}}, options);
			const auto near = view.visibility(east(meters<>(horizon - 1), 40_m), standard);
			const auto far = view.visibility(east(meters<>(horizon + 1), 40_m), standard);
			ASSERT_TRUE(near && far);
			EXPECT_EQ(Visibility::Clear, near->status);
			EXPECT_EQ(Visibility::BlockedByEllipsoid, far->status);
		}
	}

	TEST(Refraction, knownRidgeAndFirstCrossing)
	{
		// The midpoint is 2.16 m above the ellipsoid geometrically and 4.12 m with k=4/3.
		const auto target = east(20_km);
		const LineOfSight ridge(east(0_m), Terrain{Profile<>{0_m, 3_m}}, sampling());
		const auto blocked = ridge.visibility(target);
		const auto clear = ridge.visibility(target, standard);
		ASSERT_TRUE(blocked && clear);
		EXPECT_EQ(Visibility::BlockedByTerrain, blocked->status);
		ASSERT_TRUE(blocked->obstruction);
		EXPECT_NEAR(9000, a * blocked->obstruction->longitude().to<radians<>>().raw(), 0.001);
		EXPECT_EQ(Visibility::Clear, clear->status);

		// Both profiles hit a 5 m plateau. The first root is before the midpoint.
		const LineOfSight plateau(east(0_m), Terrain{Profile<>{5_m}}, sampling());
		for (double k : {1.0, 4.0 / 3.0})
		{
			const auto hit = plateau.visibility(target, EarthRadiusFactor{k});
			ASSERT_TRUE(hit && hit->obstruction && hit->slantRange);
			EXPECT_EQ(Visibility::BlockedByTerrain, hit->status);
			const double arc = 10000 - std::sqrt(10000.0 * 10000 - 2 * k * a * 5);
			const double chord = std::hypot(5.0, 2 * std::sqrt((a + 10) * (a + 5)) * std::sin(arc / (2 * a)));
			EXPECT_NEAR(arc, a * hit->obstruction->longitude().to<radians<>>().raw(), 0.001);
			EXPECT_NEAR(5, hit->obstruction->altitude().raw(), 1e-5);
			EXPECT_NEAR(chord, hit->slantRange->raw(), 0.001);
		}
	}

	TEST(Refraction, geoidAndCoverageAreEvaluatedAlongThePath)
	{
		struct Raised : Level
		{
			static meters<> undulation(degrees<>, degrees<> lon)
			{
				const double distance = a * radians<>(lon).raw();
				return distance >= 9000 && distance <= 11000 ? 5_m : 0_m;
			}
		};
		const LineOfSight view(east(0_m), Terrain{Profile<Raised>{}}, sampling());
		for (auto factor : {EarthRadiusFactor{1}, standard})
		{
			const auto hit = view.visibility(east(20_km), factor);
			ASSERT_TRUE(hit && hit->obstruction);
			EXPECT_EQ(Visibility::BlockedByTerrain, hit->status);
			EXPECT_NEAR(9000, a * hit->obstruction->longitude().to<radians<>>().raw(), 0.001);
		}
		EXPECT_FALSE(view.lineOfSightTerrain(east(20_km)));
		// Aim a geometric ray along the same parabolic profile.
		const auto rayHit = view.terrainIntersection(90_deg, radians<>(std::atan(-10000 / a)));
		ASSERT_TRUE(rayHit);
		EXPECT_NEAR(9000, rayHit->range.raw(), 0.001);
		EXPECT_NEAR(5, rayHit->hit.altitude().raw() - rayHit->rayHeight.raw(), 1e-6);

		auto flat = sampling();
		flat.useEarthCurvature = false;
		const LineOfSight level(east(0_m), Terrain{Profile<Raised>{}}, flat);
		EXPECT_TRUE(level.lineOfSightTerrain(east(20_km)));

		const LineOfSight missing(east(0_m), Terrain{Profile<>{0_m, 0_m, true}}, sampling());
		const auto unknown = missing.visibility(east(24_km), standard);
		ASSERT_FALSE(unknown);
		EXPECT_EQ(TerrainError::NoData, unknown.error());
	}

	TEST(LineOfSightTerrain, verticalRaysUseTheSurfaceAtTheObserver)
	{
		struct Offset : Level
		{
			static meters<> undulation(degrees<>, degrees<>) { return 5_m; }
		};
		const Site observer(42_deg, -71_deg, 100_m, 2024.25_yr);
		for (bool curved : {true, false})
		{
			LineOfSightOptions options;
			options.useEarthCurvature = curved;
			const LineOfSight view(observer, Terrain{Profile<Offset>{15_m}}, options);
			const auto hit = view.terrainIntersection(90_deg, -90_deg);
			ASSERT_TRUE(hit);
			EXPECT_EQ(0_m, hit->range);
			EXPECT_EQ(15_m, hit->ground);
			EXPECT_EQ(hit->ground, hit->rayHeight);
			EXPECT_EQ(observer.latitude(), hit->hit.latitude());
			EXPECT_EQ(observer.longitude(), hit->hit.longitude());
			EXPECT_EQ(observer.date(), hit->hit.date());
			EXPECT_NEAR(20, hit->hit.altitude().raw(), 1e-8);
			EXPECT_NEAR(80, observer.slantRangeTo(hit->hit).raw(), 1e-6);
			EXPECT_FALSE(view.terrainIntersection(0_deg, 90_deg));
			const LineOfSight below(observer, Terrain{Profile<>{-5_m}}, options);
			EXPECT_EQ(!curved, below.terrainIntersection(90_deg, -90_deg).has_value());

			const auto beam = view.terrainIntersection(ray(observer, 37_deg, -90_deg));
			ASSERT_TRUE(beam);
			EXPECT_EQ(0_m, beam->range);
			EXPECT_NEAR(20, beam->hit.altitude().raw(), 1e-8);

			const LineOfSight missing(east(10_km), Terrain{Profile<>{0_m, 0_m, true}}, options);
			const auto unknown = missing.tryTerrainIntersection(90_deg, -90_deg);
			ASSERT_FALSE(unknown);
			EXPECT_EQ(TerrainError::NoData, unknown.error());
		}
	}

	TEST(LineOfSightTerrain, nearlyVerticalRayStillTravelsAlongTheSurface)
	{
		for (bool curved : {true, false})
		{
			LineOfSightOptions options;
			options.useEarthCurvature = curved;
			const LineOfSight view(east(0_m, 100_m), Terrain{Profile<>{20_m}}, options);
			const auto hit = view.terrainIntersection(90_deg, -89.999999_deg);
			ASSERT_TRUE(hit);
			EXPECT_NEAR(80 * std::tan(radians<>(0.000001_deg).raw()), hit->range.raw(), 1e-11);
			EXPECT_GT(hit->hit.longitude().raw(), 0);
			EXPECT_NEAR(20, hit->hit.altitude().raw(), 1e-5);
		}
	}

	TEST(Refraction, rejectsInvalidOrContradictoryOptions)
	{
		auto options = sampling();
		LineOfSight view(east(0_m), Terrain{Profile<>{}}, options);
		for (double k : {0.0, -0.1, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
			EXPECT_THROW((void)view.visibility(east(20_km), EarthRadiusFactor{k}), std::invalid_argument);
		const auto invalid = view.visibility(east(20_km, meters<>(std::numeric_limits<double>::quiet_NaN())), standard);
		ASSERT_FALSE(invalid);
		EXPECT_EQ(TerrainError::InvalidLocation, invalid.error());
		options.maxRange = 5_km;
		view.setOptions(options);
		const auto incomplete = view.visibility(east(20_km), standard);
		ASSERT_FALSE(incomplete);
		EXPECT_EQ(TerrainError::RangeLimit, incomplete.error());

		options = sampling();
		options.useEarthCurvature = false;
		view.setOptions(options);
		EXPECT_THROW((void)view.visibility(east(20_km), standard), std::invalid_argument);
		EXPECT_TRUE(view.lineOfSightTerrain(east(24_km)));
	}
}
#endif
