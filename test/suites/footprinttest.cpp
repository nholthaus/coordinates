// SPDX-License-Identifier: MIT
#include "coordinates.h"

#include <gtest/gtest.h>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace
{
	using namespace units::literals;

	TEST(FieldOfView, DegenerateBoundariesVisitEachDirectionOnce)
	{
		for (const auto& view : {FieldOfView(10_deg, 0_deg), FieldOfView(0_deg, 10_deg), FieldOfView(0_deg, 0_deg)})
		{
			std::vector<CartesianTuple> grid, boundary;
			view.forEachDirection(6_deg, [&](const auto& direction) { grid.push_back(direction); });
			view.forEachBoundaryDirection(6_deg, [&](const auto& direction) { boundary.push_back(direction); });
			EXPECT_EQ(grid, boundary);
			EXPECT_EQ(view.horizontalHalfAngle() + view.verticalHalfAngle() == 0_deg ? 1u : 5u, boundary.size());
		}
	}

#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
	struct Level
	{
		using reference_ellipsoid = ellipsoids::WGS84;
		static constexpr units::length::meters<> undulation(units::angle::degrees<>, units::angle::degrees<>) { return 0_m; }
	};

	// Precisely zero ellipsoidal height. A gap starts south of the observer.
	struct Coast
	{
		using Reading = Elevation<horizontalDatums::WGS84_G1674, Level, TerrainSurface::Ground>;
		int& origins;
		TerrainResult<Reading> sample(angles::Latitude latitude, angles::Longitude longitude) const
		{
			if (std::abs(latitude.raw()) < 1e-10 && std::abs(longitude.raw()) < 1e-10)
				++origins;
			if (latitude.raw() < -1e-6)
				return std::unexpected(TerrainError::NoData);
			return Reading{0_m};
		}
	};

	TEST(TerrainFootprint, MountedPerimeterKeepsCrossingsMissesAndGapsInAngularOrder)
	{
		using Body = Entity<datums::WGS84_G1674>;
		const auto yaw = rotation::toQuaternion(rotation::EulerAngles(90_deg, 0_deg, 0_deg));
		Body platform(ECEF(6378147_m, -5_m, 0_m), Pose(CartesianTuple(0_m, 0_m, 0_m), yaw));
		auto& sensor = platform.attach(CartesianTuple(5_m, 0_m, 0_m));
		int origins = 0;
		const Terrain terrain{Coast{origins}};
		EXPECT_THROW((void)sensor.terrainFootprint(terrain, 30_deg), std::logic_error);
		sensor.setFieldOfView(FieldOfView(45_deg, 10_deg));
		EXPECT_THROW((void)sensor.terrainFootprint(terrain, 0_deg), std::invalid_argument);
		LineOfSightOptions options;
		options.useEarthCurvature = false;
		options.initialBracketStep = 10_m;
		options.maxRange = 50_m;
		const auto edge = sensor.terrainFootprint(terrain, 30_deg, options);
		constexpr std::array<int, 12> perimeter{0, 1, 2, 3, 4, 9, 14, 13, 12, 11, 10, 5};
		ASSERT_EQ(perimeter.size(), edge.size());
		EXPECT_EQ(12, origins);
		const auto mask = sensor.terrainMask(terrain, 30_deg, options);
		ASSERT_EQ(15u, mask.size());
		for (std::size_t i = 0; i < edge.size(); ++i)
		{
			const auto& sample = edge[i];
			const auto& cell = mask[perimeter[i]];
			EXPECT_EQ(cell.azimuth, sample.azimuth);
			EXPECT_EQ(cell.elevation, sample.elevation);
			ASSERT_EQ(cell.range.has_value(), sample.hit.has_value());
			if (!sample.hit)
			{
				EXPECT_EQ(cell.range.error(), sample.hit.error());
				continue;
			}
			ASSERT_EQ(cell.range->has_value(), sample.hit->has_value());
			if (*sample.hit)
			{
				EXPECT_EQ(**cell.range, (**sample.hit).slantRange);
			}
		}
		// South crosses the gap, east and up misses, east and down reaches the plane.
		ASSERT_FALSE(edge.front().hit);
		EXPECT_EQ(TerrainError::NoData, edge.front().hit.error());
		ASSERT_TRUE(edge[5].hit);
		EXPECT_FALSE(*edge[5].hit);
		const auto& down = edge.back();
		EXPECT_NEAR(90, down.azimuth.raw(), 1e-10);
		EXPECT_NEAR(-45, down.elevation.raw(), 1e-10);
		ASSERT_TRUE(down.hit && *down.hit);
		const auto& hit = **down.hit;
		static_assert(std::same_as<decltype(hit.position), PositionGeodetic<datums::WGS84_G1674>>);
		static_assert(std::same_as<decltype(hit.slantRange), ranges::Euclidean>);
		// Independent equatorial control. A 45-degree descent from 10 m travels 10 m east.
		constexpr double radius = 6378137, angle = 10 / radius;
		EXPECT_NEAR(0, hit.position.latitude().raw(), 1e-10);
		EXPECT_NEAR(angle * 180 / std::numbers::pi, hit.position.longitude().raw(), 1e-10);
		EXPECT_NEAR(0, hit.position.altitude().raw(), 1e-5);
		EXPECT_NEAR(std::hypot(radius + 10 - radius * std::cos(angle), radius * std::sin(angle)), hit.slantRange.raw(), 1e-5);
	}

#if !defined(COORDINATES_ENABLE_EGM96) || !COORDINATES_ENABLE_EGM96
	TEST(TerrainFootprint, UnavailableObserverCorrectionPreservesLookAngles)
	{
		struct Ground
		{
			using Reading = Elevation<horizontalDatums::WGS84_G1674, geoids::EGM96, TerrainSurface::Ground>;
			TerrainResult<Reading> sample(angles::Latitude, angles::Longitude) const { return Reading{0_m}; }
		};
		Entity<datums::WGS84_G1674_MSL> sensor(ECEF(6378147_m, 0_m, 0_m));
		sensor.setFieldOfView(FieldOfView(CartesianTuple(0_m, 1_m, 0_m), 5_deg, 0_deg));
		const auto edge = sensor.terrainFootprint(Terrain{Ground{}}, 5_deg);
		ASSERT_EQ(3u, edge.size());
		EXPECT_NEAR(90, edge[1].azimuth.raw(), 1e-10);
		EXPECT_NEAR(-5, edge[0].elevation.raw(), 1e-10);
		for (const auto& sample : edge)
		{
			ASSERT_FALSE(sample.hit);
			EXPECT_EQ(TerrainError::ConversionUnavailable, sample.hit.error());
		}
	}
#endif
#endif
}
