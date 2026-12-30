//--------------------------------------------------------------------------------------------------
//
//	Coordinates: A compile-time c++23 coordinate conversion library based on `units`
//
//--------------------------------------------------------------------------------------------------
//
// The MIT License (MIT)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software
// and associated documentation files (the "Software"), to deal in the Software without
// restriction, including without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or
// substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
// BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
// DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
//--------------------------------------------------------------------------------------------------
//
// Copyright (c) 2016 Nic Holthaus
//
//--------------------------------------------------------------------------------------------------

#ifndef entityTest_h
#define entityTest_h

//------------------------
//	INCLUDES
//------------------------

#include <gtest/gtest.h>

#include "gtest_units.h"
#include "entity.h"

inline namespace coordinates
{
	using namespace units::literals;

	//	----------------------------------------------------------------------------
	//	CLASS		EntityTest
	//  ----------------------------------------------------------------------------
	///	@brief		Unit tests for the Entity composable type: construction, world resolution, and attachment.
	//  ----------------------------------------------------------------------------
	class EntityTest : public ::testing::Test
	{
	protected:
		using Wgs = datums::WGS84_G1674;
	};

	// A bare point entity reports its own position; a root has no parent.
	TEST_F(EntityTest, waypointReportsItsPosition)
	{
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       wp(p);
		EXPECT_UNITS_NEAR(6378137.0_m, wp.position().x(), 1e-6_m);
		EXPECT_EQ(wp.parent(), nullptr);
		EXPECT_TRUE(wp.children().empty());
	}

	// The trailing-default constructor covers the posed and moving use cases.
	TEST_F(EntityTest, constructsPosedAndMoving)
	{
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       posed(p, Pose::identity());
		EXPECT_UNITS_NEAR(6378137.0_m, posed.position().x(), 1e-6_m);

		using mps = units::velocity::meters_per_second<>;
		Entity<Wgs> ac(p, Pose::identity(), VelocityVector<Entity<Wgs>::frame_type>(mps(250.0), mps(0.0), mps(0.0)), AngularRateVector<Entity<Wgs>::frame_type>());
		EXPECT_UNITS_NEAR(mps(250.0), std::get<0>(ac.velocity().vector()), 1e-9_mps);
	}

	// A child attached at a body offset resolves its position to WORLD through the parent chain.
	TEST_F(EntityTest, childResolvesToWorld)
	{
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       aircraft(p, Pose::identity());
		Entity<Wgs>&      pod = aircraft.attach({CartesianTuple(0.0_m, 2.5_m, 0.0_m), Pose::identity()});

		const auto world = pod.position();
		EXPECT_UNITS_NEAR(6378137.0_m, world.x(), 1e-6_m);
		EXPECT_UNITS_NEAR(2.5_m, world.y(), 1e-6_m);
		EXPECT_EQ(pod.parent(), &aircraft);
		EXPECT_EQ(aircraft.children().size(), 1u);
	}

	// A bare CartesianTuple promotes to a Mount, so a single point attaches with no Mount spelled out.
	TEST_F(EntityTest, attachPromotesTupleToMount)
	{
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       aircraft(p, Pose::identity());
		Entity<Wgs>&      pod = aircraft.attach(CartesianTuple(0.0_m, 2.5_m, 0.0_m));

		EXPECT_UNITS_NEAR(2.5_m, pod.position().y(), 1e-6_m);
		EXPECT_EQ(aircraft.children().size(), 1u);
	}

	// A whole outline attaches as an ordered set of child entities in one call, each resolving through the parent.
	TEST_F(EntityTest, attachOutlineAddsChildrenInOrder)
	{
		PositionECEF<Wgs>     p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>           aircraft(p, Pose::identity());
		const CartesianVector outline{{0.0_m, 1.0_m, 0.0_m}, {0.0_m, 2.0_m, 0.0_m}, {0.0_m, 3.0_m, 0.0_m}};

		const std::vector<Entity<Wgs>*> vertices = aircraft.attach(outline);

		EXPECT_EQ(vertices.size(), 3u);
		EXPECT_EQ(aircraft.children().size(), 3u);
		// Same y-mapping the single-child test proves, now per vertex and IN ORDER.
		EXPECT_UNITS_NEAR(1.0_m, vertices[0]->position().y(), 1e-6_m);
		EXPECT_UNITS_NEAR(2.0_m, vertices[1]->position().y(), 1e-6_m);
		EXPECT_UNITS_NEAR(3.0_m, vertices[2]->position().y(), 1e-6_m);
	}

	// A yawed parent rotates the child's body offset into world: +y-body offset under 90 deg yaw points -x world.
	TEST_F(EntityTest, yawedParentRotatesChildOffset)
	{
		PositionECEF<Wgs> p(0.0_m, 0.0_m, 0.0_m);
		const auto        yaw = rotation::toQuaternion(rotation::EulerAngles(90.0_deg, 0.0_deg, 0.0_deg));
		Entity<Wgs>       aircraft(p, Pose(CartesianTuple(0.0_m, 0.0_m, 0.0_m), yaw));
		Entity<Wgs>&      pod = aircraft.attach({CartesianTuple(1.0_m, 0.0_m, 0.0_m), Pose::identity()});    // 1 m forward in body

		// Body forward (+x) under 90 deg yaw maps to world +y.
		const auto world = pod.position();
		EXPECT_UNITS_NEAR(0.0_m, world.x(), 1e-9_m);
		EXPECT_UNITS_NEAR(1.0_m, world.y(), 1e-9_m);
	}

	// A child reported relative to its own parent is just its mount offset (round-trips the world resolution).
	TEST_F(EntityTest, childRelativeToParentIsMount)
	{
		PositionECEF<Wgs> p(6378137.0_m, 100.0_m, 0.0_m);
		Entity<Wgs>       aircraft(p, Pose::identity());
		Entity<Wgs>&      pod = aircraft.attach({CartesianTuple(0.0_m, 2.5_m, 0.0_m), Pose::identity()});

		const auto rel = pod.position(aircraft);
		EXPECT_UNITS_NEAR(0.0_m, rel.x(), 1e-6_m);
		EXPECT_UNITS_NEAR(2.5_m, rel.y(), 1e-6_m);
	}

	// Nesting composes: a camera on a pod on an aircraft resolves through both parents.
	TEST_F(EntityTest, nestedChildrenCompose)
	{
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       aircraft(p, Pose::identity());
		Entity<Wgs>&      pod    = aircraft.attach({CartesianTuple(0.0_m, 2.5_m, 0.0_m), Pose::identity()});
		Entity<Wgs>&      camera = pod.attach({CartesianTuple(0.0_m, 0.5_m, 0.0_m), Pose::identity()});

		const auto world = camera.position();
		EXPECT_UNITS_NEAR(3.0_m, world.y(), 1e-6_m);    // 2.5 + 0.5, both +y with identity attitudes
	}

	// The boresight ray is the entity's forward (+x) world axis; an identity pose points along world +x.
	TEST_F(EntityTest, rayIsForwardBoresight)
	{
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       e(p, Pose::identity());
		const auto        r = e.ray();
		EXPECT_NEAR(std::get<0>(r.direction().vector()).value(), 1.0, 1e-9);
		EXPECT_NEAR(std::get<1>(r.direction().vector()).value(), 0.0, 1e-9);
	}

	// No field of view = omnidirectional: sees() is pure line of sight. A target far along the boresight, well
	// above the ellipsoid, is visible; there is no cone to exclude it.
	TEST_F(EntityTest, seesWithoutFieldOfViewIsLineOfSight)
	{
		PositionECEF<Wgs> here(6378137.0_m, 0.0_m, 0.0_m);
		PositionECEF<Wgs> ahead(6478137.0_m, 0.0_m, 0.0_m);    // 100 km further out along +x
		Entity<Wgs>       viewer(here, Pose::identity());
		Entity<Wgs>       target(ahead);
		EXPECT_TRUE(viewer.sees(target));
		EXPECT_FALSE(viewer.fieldOfView().has_value());
	}

	// A narrow field of view excludes a target off the boresight even when line of sight is clear.
	TEST_F(EntityTest, fieldOfViewExcludesOffAxisTarget)
	{
		PositionECEF<Wgs> here(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       viewer(here, Pose::identity());
		viewer.setFieldOfView(FieldOfView(5.0_deg, 5.0_deg));    // narrow, about forward (+x)

		Entity<Wgs> ahead(PositionECEF<Wgs>(6478137.0_m, 0.0_m, 0.0_m));       // dead ahead
		Entity<Wgs> aside(PositionECEF<Wgs>(6378137.0_m, 100000.0_m, 0.0_m));  // 100 km to the side (+y)
		EXPECT_TRUE(viewer.sees(ahead));
		EXPECT_FALSE(viewer.sees(aside));    // outside the 5 deg cone
	}

	template<class Body, class Linear, class Angular>
	concept CanDifferentiate = requires(const Body& body, Linear a, Angular alpha) { body.derivative(a, alpha); };

	TEST_F(EntityTest, derivativeSeparatesWorldAccelerationAndBodyRate)
	{
		using Body = Entity<Wgs>;
		static_assert(CanDifferentiate<Body, Body::acceleration_type, Body::angular_acceleration_type>);
		static_assert(!CanDifferentiate<Body, Body::velocity_type, Body::angular_acceleration_type>);
		static_assert(!CanDifferentiate<Body, Body::acceleration_type, Body::rate_type>);
		constexpr auto zero = 0_rad / 1_s;
		constexpr Body::rate_type yaw(zero, zero, 2_rad / 1_s);
		constexpr auto qd = attitudeDerivative(rotation::Quaternion{}, yaw);
		static_assert(qd.w.value() == 0 && qd.x.value() == 0 && qd.y.value() == 0 && qd.z.value() == 1);

		// A yawed body rolling about body X has positive Y in q_dot. Swapping factors flips the sign.
		const Pose pose({}, rotation::EulerAngles(90_deg, 0_deg, 0_deg));
		const Body aircraft(PositionECEF<Wgs>(6378137_m, 0_m, 0_m), pose,
		                    {10_mps, 20_mps, 30_mps}, {2_rad / 1_s, zero, zero});
		const auto d = aircraft.derivative({0_mps / 1_s, 3_mps / 1_s, 0_mps / 1_s},
		                                   {zero / 1_s, zero / 1_s, -4_rad / 1_s / 1_s});
		EXPECT_EQ(d.velocity.components().z(), 30_mps);
		EXPECT_NEAR(d.attitudeRate.w.value(), 0.0, 1e-14);
		EXPECT_NEAR(d.attitudeRate.x.value(), 0.7071067811865475, 1e-14);
		EXPECT_NEAR(d.attitudeRate.y.value(), 0.7071067811865475, 1e-14);
		EXPECT_NEAR(d.attitudeRate.z.value(), 0.0, 1e-14);
		EXPECT_EQ(d.acceleration.components().y(), 3_mps / 1_s);
		EXPECT_EQ(d.angularAcceleration.z(), -4_rad / 1_s / 1_s);
		EXPECT_EQ(aircraft.position().x(), 6378137_m);
	}

	TEST_F(EntityTest, poseRotatesVelocityAndRateWithoutTranslation)
	{
		const Pose pose({100_m, -40_m, 32_m}, rotation::EulerAngles(90_deg, 0_deg, 0_deg));
		const Vector3 velocity(10_mps, 0_mps, 0_mps);
		const Vector3 rate(0_rad / 1_s, 2_rad / 1_s, 0_rad / 1_s);
		const auto v = pose.rotateDirection(velocity);
		const auto w = pose.rotateDirection(rate);
		static_assert(std::same_as<decltype(v), decltype(velocity)> && std::same_as<decltype(w), decltype(rate)>);
		EXPECT_NEAR(v.x().value(), 0.0, 1e-12);
		EXPECT_NEAR(v.y().value(), 10.0, 1e-12);
		EXPECT_NEAR(w.x().value(), -2.0, 1e-12);
		EXPECT_NEAR(w.y().value(), 0.0, 1e-12);
		EXPECT_NEAR(pose.inverse().rotateDirection(w).y().value(), 2.0, 1e-12);
		EXPECT_NEAR(pose.inverse().rotateDirection(v).x().value(), 10.0, 1e-12);
	}

	TEST_F(EntityTest, mountedPositionsKeepTheObservationDate)
	{
		Entity<Wgs> aircraft(PositionECEF<Wgs>(6378137_m, 0_m, 0_m, 2024.25_yr));
		auto& pod    = aircraft.attach(CartesianTuple(0_m, 2_m, 0_m));
		auto& sensor = pod.attach(CartesianTuple(0_m, 0_m, 3_m));
		EXPECT_EQ(sensor.position().date(), 2024.25_yr);
		EXPECT_EQ(sensor.position(aircraft).date(), 2024.25_yr);
		EXPECT_THROW((void)sensor.derivative(), std::logic_error);
	}

	TEST_F(EntityTest, rigidMountsShareTheWorldRateButPointAlongTheirOwnAxes)
	{
		using Body = Entity<Wgs>;
		const PositionGeodetic<Wgs> site(0_deg, 0_deg, 0_m, 2024.25_yr);
		const auto yaw = rotation::toQuaternion(rotation::EulerAngles(90_deg, 0_deg, 0_deg));
		const auto zero = 0_rad / 1_s;
		Body aircraft(site, yaw, {10_mps, 0_mps, 0_mps}, {2_rad / 1_s, zero, zero});
		auto& wing = aircraft.attach({CartesianTuple(2_m, 0_m, 0_m), Pose({}, yaw)});
		auto& pod = wing.attach(CartesianTuple(3_m, 0_m, 0_m));

		// Aircraft X maps to world Y. The second yaw changes the pod's axes only.
		const auto rate = aircraft.worldAngularRate();
		static_assert(std::same_as<decltype(rate), const AngularRateVector<Body::frame_type>>);
		EXPECT_EQ(aircraft.angularRate().components().x(), 2_rad / 1_s);
		EXPECT_NEAR(rate.components().x().value(), 0.0, 1e-12);
		EXPECT_NEAR(rate.components().y().value(), 2.0, 1e-12);
		EXPECT_NEAR(rate.components().z().value(), 0.0, 1e-12);
		const auto mounted = pod.worldAngularRate();
		EXPECT_EQ(mounted.date(), site.date());
		EXPECT_EQ(mounted.components(), rate.components());

		// Two quarter turns take the pod's +Y to world -Y. Normalize the 3-4-5 edge.
		const CartesianTuple edge(0_m, 4_m, 3_m);
		const auto beam = pod.ray(edge);
		static_assert(std::same_as<decltype(beam), const RayECEF<Wgs>>);
		EXPECT_EQ(beam.origin().date(), site.date());
		EXPECT_EQ(beam.direction().date(), site.date());
		const auto hit = beam.pointAt(5_m);
		EXPECT_UNITS_NEAR(6378134_m, hit.x(), 1e-8_m);
		EXPECT_UNITS_NEAR(-2_m, hit.y(), 1e-9_m);
		EXPECT_UNITS_NEAR(3_m, hit.z(), 1e-9_m);
	}

#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
	template<class View, class Beam>
	concept Marchable = requires(const View& view, const Beam& beam) {
		view.tryTerrainIntersection(beam);
		view.terrainIntersection(beam);
		terrainIntersection(beam);
	};
#endif

	TEST_F(EntityTest, relativeRaysCannotMasqueradeAsEarthFixed)
	{
		using Body = Entity<Wgs>;
		Body vehicle(PositionECEF<Wgs>(6378137_m, 0_m, 0_m, 2024.25_yr));
		auto& sensor = vehicle.attach(CartesianTuple(5_m, 0_m, 0_m));
		const auto world = sensor.ray();
		const auto local = sensor.ray(vehicle);
		const auto mount = vehicle.pose().transformPoint(PositionECEF<Wgs>(5_m, 0_m, 0_m, 2024.25_yr));
		EXPECT_EQ(mount.x(), world.origin().x());
		EXPECT_EQ(mount.date(), world.origin().date());
		static_assert(!std::same_as<decltype(world), decltype(local)>);
		static_assert(!traits::is_convertible_point<decltype(sensor.position(vehicle)), PositionECEF<Wgs>>);
#if defined(COORDINATES_ENABLE_LOS) && COORDINATES_ENABLE_LOS
		using View = LineOfSight<Wgs>;
		static_assert(Marchable<View, decltype(world)>);
		static_assert(!Marchable<View, decltype(local)>);
		static_assert(!Marchable<View, Ray<ENUFrame<Wgs>>>);
#endif
		EXPECT_EQ(world.origin().date(), 2024.25_yr);
		EXPECT_EQ(world.direction().date(), 2024.25_yr);
		EXPECT_EQ(world.pointAt(2_m).x(), 6378144_m);
		EXPECT_EQ(local.origin().date(), 2024.25_yr);
		EXPECT_EQ(local.direction().date(), 2024.25_yr);
		EXPECT_EQ(local.pointAt(2_m).x(), 7_m);
		const Body older(PositionECEF<Wgs>(6378137_m, 0_m, 0_m, 2020_yr));
		EXPECT_THROW((void)sensor.position(older), std::invalid_argument);
		EXPECT_THROW((void)sensor.ray(older), std::invalid_argument);
		EXPECT_THROW(sensor.propagate(1_s), std::logic_error);
	}

	TEST_F(EntityTest, relativeReadingsRequireTheSameObserver)
	{
		using Body = Entity<Wgs>;
		using Beam = Ray<Body::observer_frame>;
		Body a(PositionECEF<Wgs>(6378137_m, 0_m, 0_m, 2024.25_yr));
		Body b(PositionECEF<Wgs>(6378137_m, 100_m, 0_m, 2024.25_yr));
		const auto& left = a.attach(CartesianTuple(5_m, 0_m, 0_m));
		const auto& right = b.attach(CartesianTuple(5_m, 0_m, 0_m));
		const auto p = left.position(a);
		const auto q = right.position(b);
		const auto fromA = left.ray(a);
		const auto fromB = right.ray(b);
		EXPECT_EQ(p.point(), q.point());
		EXPECT_THROW((void)(p == q), std::logic_error);
		EXPECT_THROW((void)(p - q), std::logic_error);
		EXPECT_THROW((void)distance(p, q), std::logic_error);
		EXPECT_THROW((void)distanceSquared(p, q), std::logic_error);
		EXPECT_THROW((void)p.distance(q), std::logic_error);
		EXPECT_THROW((void)p.distanceSquared(q), std::logic_error);
		EXPECT_THROW((void)Beam(p, fromB.direction()), std::logic_error);
		EXPECT_THROW((void)(p + fromB.direction()), std::logic_error);
		EXPECT_THROW((void)(fromA.direction() - fromB.direction()), std::logic_error);
		EXPECT_THROW((void)fromA.direction().dot(fromB.direction()), std::logic_error);
		EXPECT_THROW((void)(fromA.pointAt(2_m) == fromB.pointAt(2_m)), std::logic_error);

		// Re-express both positions in one observer or in world axes.
		const auto other = right.position(a);
		EXPECT_EQ(100_m, distance(p, other));
		EXPECT_EQ(100_m, distance(left.position(b), q));
		EXPECT_EQ(100_m, distance(left.position(), right.position()));
		EXPECT_EQ(10000_m2, distanceSquared(p, other));
		EXPECT_EQ(100_m, p.distance(other).to<meters<>>());
		EXPECT_EQ(other, p + (other - p));
		EXPECT_EQ(p, fromA.origin());
		const Beam scaled(p, fromA.direction() * units::dimensionless<>(3.0));
		EXPECT_EQ(1_m, scaled.direction().magnitude());
		EXPECT_EQ(7_m, scaled.pointAt(2_m).x());
		EXPECT_EQ(fromA.pointAt(2_m), scaled.pointAt(2_m));
	}

	TEST_F(EntityTest, observerSnapshotsSurviveCopiesAndPoseChanges)
	{
		using Body = Entity<Wgs>;
		const PositionECEF<Wgs> site(6378137_m, 0_m, 0_m, 2024.25_yr);
		Body vehicle(site);
		const auto& observer = vehicle.attach(CartesianTuple(0_m, 0_m, 0_m));
		const auto& sensor = vehicle.attach(CartesianTuple(5_m, 0_m, 0_m));
		const auto initial = sensor.position(observer);
		const auto copy = initial;
		EXPECT_EQ(initial, copy);
		vehicle.setVelocity({0_mps, 2_mps, 0_mps});
		vehicle.propagate(1_s);
		const auto moved = sensor.position(observer);
		EXPECT_EQ(initial.date(), moved.date());
		EXPECT_EQ(initial.point(), moved.point());
		EXPECT_THROW((void)(initial == moved), std::logic_error);
		vehicle.setPose(Pose({}, rotation::EulerAngles(90_deg, 0_deg, 0_deg)));
		EXPECT_THROW((void)(moved - sensor.position(observer)), std::logic_error);

		const auto detached = [&] {
			Body other(site);
			const auto& child = other.attach(CartesianTuple(5_m, 0_m, 0_m));
			return child.ray(other);
		};
		const auto old = detached();
		const auto saved = old;
		EXPECT_EQ(saved.pointAt(2_m), old.pointAt(2_m));
		EXPECT_EQ(7_m, saved.pointAt(2_m).x());
		EXPECT_THROW((void)(saved.origin() == detached().origin()), std::logic_error);
		Body rotated(site, Pose({}, rotation::EulerAngles(90_deg, 0_deg, 0_deg)));
		EXPECT_THROW((void)(saved.origin() == sensor.position(rotated)), std::logic_error);
	}

	TEST_F(EntityTest, lookAnglesKeepSiteEpochAndHorizontalFrame)
	{
		const PositionGeodetic<Wgs> site(0_deg, 0_deg, 100_m, 2024.25_yr);
		const auto beam = site.ray(90_deg, 0_deg);
		static_assert(std::same_as<decltype(beam), const RayECEF<Wgs>>);
		EXPECT_EQ(beam.origin().date(), site.date());
		EXPECT_EQ(beam.direction().date(), site.date());
		EXPECT_EQ(beam.pointAt(10_m).date(), site.date());
		EXPECT_NEAR(beam.pointAt(10_m).y().raw(), 10, 1e-9);
		const PositionECEF<Wgs> ecef = site;
		const auto other = ecef.ray(90_deg, 0_deg);
		EXPECT_EQ(other.origin().date(), site.date());
		EXPECT_EQ(other.direction().date(), site.date());
		EXPECT_NEAR(other.pointAt(10_m).y().raw(), 10, 1e-9);
	}

	TEST_F(EntityTest, propagationSeparatesTranslationCopyAndUpdate)
	{
		using Body = Entity<Wgs>;
		const PositionECEF<Wgs> start(6378137_m, 0_m, 0_m, 2024.25_yr);
		constexpr auto zero = 0_rad / 1_s;
		Body aircraft(start, Pose::identity(), {1_mps, -2_mps, 3_mps}, {zero, zero, 1_rad / 1_s});
		auto& pod = aircraft.attach(CartesianTuple(2_m, 0_m, 0_m));
		auto& lens = pod.attach(CartesianTuple(1_m, 0_m, 0_m));
		const Body& original = aircraft;

		const auto step = original.displacement(2_s);
		static_assert(std::same_as<decltype(step), const Vector<Body::frame_type>>);
		EXPECT_EQ(step.x(), 2_m);
		EXPECT_EQ(step.y(), -4_m);
		EXPECT_EQ(step.z(), 6_m);
		EXPECT_EQ(step.date(), start.date());

		const auto next = original.propagated(2_s);
		EXPECT_EQ(original.position(), start);
		EXPECT_EQ(lens.position().x(), 6378140_m);
		EXPECT_EQ(next.position(), start + step);
		EXPECT_EQ(next.position().date(), start.date());
		ASSERT_EQ(next.children().size(), 1u);
		const auto& nextPod = *next.children().front();
		ASSERT_EQ(nextPod.children().size(), 1u);
		const auto& nextLens = *nextPod.children().front();
		EXPECT_NE(&nextPod, &pod);
		EXPECT_NE(&nextLens, &lens);
		EXPECT_EQ(nextPod.parent(), &next);
		EXPECT_EQ(nextLens.parent(), &nextPod);
		EXPECT_EQ(nextLens.position().date(), start.date());
		// The normalized quaternion step turns the three-metre mount from +X to +Y.
		EXPECT_UNITS_NEAR(-1_m, nextLens.position().y(), 1e-12_m);

		aircraft.propagate(2_s);
		EXPECT_EQ(aircraft.position(), next.position());
		EXPECT_EQ(aircraft.position().date(), start.date());
		EXPECT_EQ(lens.position(), nextLens.position());
		aircraft.propagate(2_s);
		EXPECT_EQ(nextLens.position().z(), 6_m);
		EXPECT_EQ(lens.position().z(), 12_m);
	}

	TEST_F(EntityTest, propagationRequiresTheAssemblyRootEvenForCopies)
	{
		Entity<Wgs> aircraft(PositionECEF<Wgs>(6378137_m, 0_m, 0_m));
		auto& pod = aircraft.attach(CartesianTuple(2_m, 0_m, 0_m));
		pod.attach(CartesianTuple(1_m, 0_m, 0_m));
		EXPECT_THROW((void)pod.displacement(1_s), std::logic_error);
		EXPECT_THROW((void)pod.propagated(1_s), std::logic_error);
		EXPECT_THROW(pod.propagate(1_s), std::logic_error);
		EXPECT_EQ(pod.parent(), &aircraft);
		EXPECT_EQ(pod.position().x(), 6378139_m);
	}

	// propagate advances position by velocity * dt.
	TEST_F(EntityTest, propagateAdvancesPositionByVelocity)
	{
		using mps = units::velocity::meters_per_second<>;
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       e(p, Pose::identity(), VelocityVector<Entity<Wgs>::frame_type>(mps(10.0), mps(0.0), mps(0.0)), AngularRateVector<Entity<Wgs>::frame_type>());
		e.propagate(2.0_s);
		EXPECT_UNITS_NEAR(units::length::meters<>(6378137.0 + 20.0), e.position().x(), 1e-9_m);
	}

	// A constant body yaw rate integrates to the expected angle over many small steps, staying a unit quaternion.
	TEST_F(EntityTest, propagateIntegratesYawRate)
	{
		using rps = units::angular_velocity::radians_per_second<>;
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       e(p, Pose::identity(), VelocityVector<Entity<Wgs>::frame_type>(), AngularRateVector<Entity<Wgs>::frame_type>(rps(0.0), rps(0.0), rps(0.1)));
		for (int i = 0; i < 1000; ++i)
			e.propagate(0.001_s);
		const auto   euler = e.pose().orientation();
		const double yaw   = units::angle::radians<>(euler.yaw()).value();
		EXPECT_NEAR(yaw, 0.1, 1e-4);
		EXPECT_NEAR(e.pose().rotation().norm().value(), 1.0, 1e-9);
	}

	// A rigidly-attached child moves WITH the parent: after the parent translates, the child's world position
	// has shifted by the same amount (the assembly is rigid).
	TEST_F(EntityTest, propagateMovesTheAssembly)
	{
		using mps = units::velocity::meters_per_second<>;
		PositionECEF<Wgs> p(6378137.0_m, 0.0_m, 0.0_m);
		Entity<Wgs>       aircraft(p, Pose::identity(), VelocityVector<Entity<Wgs>::frame_type>(mps(0.0), mps(0.0), mps(5.0)), AngularRateVector<Entity<Wgs>::frame_type>());
		Entity<Wgs>&      pod = aircraft.attach({CartesianTuple(0.0_m, 2.5_m, 0.0_m), Pose::identity()});

		const auto before = pod.position();
		aircraft.propagate(2.0_s);    // +z by 10 m
		const auto after = pod.position();
		EXPECT_UNITS_NEAR(units::length::meters<>(before.z().value() + 10.0), after.z(), 1e-6_m);
		EXPECT_UNITS_NEAR(before.y(), after.y(), 1e-6_m);    // still 2.5 m offset, unchanged
	}
}    // namespace coordinates

#endif    // entityTest_h
