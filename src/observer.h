// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <cstdint>
#include <stdexcept>

#include "pose.h"
#include "ranges.h"
#include "ray.h"

inline namespace coordinates
{
	/// Cartesian axes of a runtime observer. There is no fixed edge to Earth.
	template<class HorizontalDatum>
	struct ObserverFrame : frameOfReference<HorizontalDatum, ObserverFrame<HorizontalDatum>, CartesianTuple>
	{
		static constexpr CartesianTuple convertToBaseFrame(const CartesianTuple& p, const FrameData&) { return p; }
		static constexpr CartesianTuple convertFromBaseFrame(const CartesianTuple& p, const FrameData&) { return p; }
	};

	namespace observerDetail
	{
		// Assign an identity only to an entity used as an observer. A reading owns its
		// key, pose and date, so it never consults a moved or destroyed entity.
		class Identity
		{
		public:
			[[nodiscard]] std::uint64_t get() const
			{
				if (const auto current = m_id.load(std::memory_order_relaxed))
					return current;
				static std::atomic<std::uint64_t> next{1};
				const auto candidate = next.fetch_add(1, std::memory_order_relaxed);
				std::uint64_t empty = 0;
				return m_id.compare_exchange_strong(empty, candidate, std::memory_order_relaxed) ? candidate : empty;
			}

		private:
			mutable std::atomic<std::uint64_t> m_id{};
		};

		// A root's date stays fixed through propagation. Compare the resolved pose
		// as well, so that moving or rotating an ancestor changes a mounted frame.
		struct Observation : FrameData
		{
			explicit constexpr Observation(years<> when) : FrameData(when) {}
			Observation(const Identity& observer, const Pose& pose, years<> when)
			    : FrameData(when), key(observer.get()), world(pose) {}

			[[nodiscard]] friend constexpr bool operator==(const Observation& a, const Observation& b)
			{
				const auto& x = a.world.rotation();
				const auto& y = b.world.rotation();
				const auto& p = a.world.translation();
				const auto& q = b.world.translation();
				return a.key == b.key && a.date.raw() == b.date.raw() &&
				       p.x().raw() == q.x().raw() && p.y().raw() == q.y().raw() && p.z().raw() == q.z().raw() &&
				       x.w().raw() == y.w().raw() && x.x().raw() == y.x().raw() &&
				       x.y().raw() == y.y().raw() && x.z().raw() == y.z().raw();
			}

			friend constexpr void requireSameFrameData(const Observation& a, const Observation& b, const char* message)
			{
				if (!a.key || a != b)
					throw std::logic_error(message);
			}

		private:
			std::uint64_t key{};
			Pose          world{};
		};
	}

	template<class HorizontalDatum>
	struct traits::detail::vector_data<ObserverFrame<HorizontalDatum>> { using type = observerDetail::Observation; };

	/// A local reading from one observer. This is deliberately outside the static
	/// point graph, which has no world transform for two different observations.
	template<class HorizontalDatum>
	class ObserverPosition
	{
	public:
		using reference_frame = ObserverFrame<HorizontalDatum>;
		using frame_data_type = observerDetail::Observation;

		constexpr ObserverPosition(const CartesianTuple& point, const frame_data_type& observation)
		    : m_point(point), m_observation(observation) {}

		[[nodiscard]] constexpr auto x() const { return m_point.x(); }
		[[nodiscard]] constexpr auto y() const { return m_point.y(); }
		[[nodiscard]] constexpr auto z() const { return m_point.z(); }
		[[nodiscard]] constexpr auto point() const { return m_point; }
		[[nodiscard]] constexpr auto date() const { return m_observation.date; }
		[[nodiscard]] constexpr auto frameData() const { return m_observation; }

		[[nodiscard]] constexpr ranges::Euclidean distance(const ObserverPosition& other) const
		{ return ranges::Euclidean((*this - other).magnitude()); }

		[[nodiscard]] constexpr auto distanceSquared(const ObserverPosition& other) const
		{ return (*this - other).magnitudeSquared(); }

		[[nodiscard]] constexpr bool operator==(const ObserverPosition& other) const
		{
			check(other.m_observation);
			return m_point == other.m_point;
		}

		[[nodiscard]] constexpr Vector<reference_frame> operator-(const ObserverPosition& other) const
		{
			check(other.m_observation);
			Vector<reference_frame> offset(m_point - other.m_point);
			offset.setFrameData(m_observation);
			return offset;
		}

		template<units::Length Unit>
		constexpr ObserverPosition& operator+=(const Vector<reference_frame, Unit>& step)
		{
			check(step.frameData());
			m_point += CartesianTuple(step.x(), step.y(), step.z());
			return *this;
		}

		template<units::Length Unit>
		constexpr ObserverPosition& operator-=(const Vector<reference_frame, Unit>& step)
		{
			check(step.frameData());
			m_point -= CartesianTuple(step.x(), step.y(), step.z());
			return *this;
		}

		template<units::Length Unit>
		[[nodiscard]] friend constexpr ObserverPosition operator+(ObserverPosition point, const Vector<reference_frame, Unit>& step)
		{ return point += step; }

		template<units::Length Unit>
		[[nodiscard]] friend constexpr ObserverPosition operator-(ObserverPosition point, const Vector<reference_frame, Unit>& step)
		{ return point -= step; }

	private:
		constexpr void check(const frame_data_type& data) const
		{ requireSameFrameData(m_observation, data, "Positions require the same observer pose and date"); }

		CartesianTuple  m_point;
		frame_data_type m_observation;
	};

	template<class HorizontalDatum>
	[[nodiscard]] constexpr auto distanceSquared(const ObserverPosition<HorizontalDatum>& a, const ObserverPosition<HorizontalDatum>& b)
	{ return a.distanceSquared(b); }

	template<class HorizontalDatum>
	[[nodiscard]] constexpr auto distance(const ObserverPosition<HorizontalDatum>& a, const ObserverPosition<HorizontalDatum>& b)
	{ return (a - b).magnitude(); }

	/// A relative ray never loses the observation when normalizing or marching.
	template<class HorizontalDatum>
	class Ray<ObserverFrame<HorizontalDatum>>
	{
	public:
		using reference_frame = ObserverFrame<HorizontalDatum>;
		using origin_type     = ObserverPosition<HorizontalDatum>;
		using direction_type  = Vector<reference_frame>;

		constexpr Ray(const origin_type& origin, const direction_type& direction)
		    : m_origin(origin), m_direction(direction)
		{
			requireSameFrameData(origin.frameData(), direction.frameData(), "Ray requires the same observer pose and date");
			const auto length = direction.magnitude();
			if (length != 0_m)
				m_direction /= length / 1_m;
		}

		[[nodiscard]] constexpr const origin_type& origin() const { return m_origin; }
		[[nodiscard]] constexpr const direction_type& direction() const { return m_direction; }
		[[nodiscard]] constexpr origin_type pointAt(meters<> range) const { return m_origin + m_direction * (range / 1_m); }

	private:
		origin_type    m_origin;
		direction_type m_direction;
	};
}    // namespace coordinates
