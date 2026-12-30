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
//
//  Constant-velocity propagation in one terrestrial frame and estimation of a local horizontal field.
//
//--------------------------------------------------------------------------------------------------

#ifndef stationMotion_h
#define stationMotion_h

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <numeric>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <vector>

#include "kinematics.h"
#include "positionECEF.h"

inline namespace coordinates
{
	namespace motion_detail
	{
		template<class P>
		concept ecef_position = std::same_as<P, Coordinate<ECEFFrame<typename P::datum_type>, typename P::tuple_type>>;

		template<class P>
		concept local_axes = ecef_position<P> && traits::is_ellipsoid<typename P::datum_type::reference_ellipsoid>;

		/// Convert the anchor through the frame graph once. Displacements need only a rotation.
		template<local_axes P>
		[[nodiscard]] FrameData localAxes(const P& anchor)
		{
			const PositionGeodetic<Datum<typename P::datum_type>> origin(anchor);
			return FrameData(origin.point(), origin.date());
		}

		// Epochs are decimal year labels. A unit difference denotes 31,557,600 seconds.
		[[nodiscard]] constexpr auto epochInterval(years<> to, years<> from)
		{
			return julian_years<>(to.raw() - from.raw());
		}

		// Calendar dates label the frame epochs independently of the physical interval.
		template<ecef_position P>
		[[nodiscard]] constexpr P advanceStation(P position, const traits::detail::displacement_for<typename P::reference_frame> auto& delta, years<> epoch)
		{
			position += delta;
			auto data = position.frameData();
			data.date = epoch;
			position.setFrameData(data);
			return position;
		}
	}    // namespace motion_detail

	/// Signed ECEF displacement between decimal epochs. Keep even a change smaller than
	/// the spacing of representable station coordinates.
	template<motion_detail::ecef_position P, class Frame, class Unit, std::same_as<years<>> Epoch>
	    requires std::same_as<Frame, typename P::reference_frame> && units::same_dimension<Unit, meters_per_second<>>
	[[nodiscard]] constexpr auto displacement(const P& position, const Vector<Frame, Unit>& velocity, Epoch epoch)
	{
		return motion_detail::linearDisplacement(position, velocity, motion_detail::epochInterval(epoch, position.date()));
	}

	/// Advance a dated ECEF position at constant velocity in its own realization. A negative interval
	/// goes backwards. Transform the result at its new epoch if a different realization is wanted.
	template<motion_detail::ecef_position P, class Frame, class Unit, std::same_as<years<>> Epoch>
	    requires std::same_as<Frame, typename P::reference_frame> && units::same_dimension<Unit, meters_per_second<>>
	[[nodiscard]] constexpr P propagate(P position, const Vector<Frame, Unit>& velocity, Epoch epoch)
	{
		return motion_detail::advanceStation(position, displacement(position, velocity, epoch), epoch);
	}

	/// Components along the local east and north directions. Supply the point to fix the axes in space.
	struct HorizontalVelocity
	{
		meters_per_second<> east{};
		meters_per_second<> north{};

		/// Rotate into ECEF with zero local Up. This is a free vector, with no origin translation.
		template<motion_detail::local_axes P>
		[[nodiscard]] VelocityVector<typename P::reference_frame> at(const P& position) const
		{
			using Local = ENUFrame<Datum<typename P::datum_type>>;
			return VelocityVector<Local>(east, north, meters_per_second<>(0), position, position.date());
		}
	};

	/// Resolve east and north once at the starting station, with zero local Up.
	template<motion_detail::local_axes P, std::same_as<HorizontalVelocity> V, std::same_as<years<>> Epoch>
	[[nodiscard]] auto displacement(const P& position, const V& velocity, Epoch epoch)
	{
		if (position.x().raw() == 0 && position.y().raw() == 0 && position.z().raw() == 0)
			throw std::invalid_argument("No local axes at the Earth's centre");
		return displacement(position, velocity.at(position), epoch);
	}

	/// The free overload, like position.propagated(), leaves its input unchanged.
	template<motion_detail::local_axes P, std::same_as<HorizontalVelocity> V, std::same_as<years<>> Epoch>
	[[nodiscard]] P propagate(const P& position, const V& velocity, Epoch epoch)
	{
		return motion_detail::advanceStation(position, displacement(position, velocity, epoch), epoch);
	}

	struct HorizontalFit
	{
		HorizontalVelocity velocity;
		meters<>           scatter;    ///< Median horizontal distance from the fitted line.
	};

	namespace motion_detail
	{
		[[nodiscard]] inline bool finitePosition(const ecef_position auto& p)
		{
			return std::isfinite(p.x().raw()) && std::isfinite(p.y().raw()) && std::isfinite(p.z().raw()) && std::isfinite(p.date().raw());
		}

		// Nonempty input. Each component can be partitioned independently once all pairs are formed.
		template<class Quantity>
		[[nodiscard]] Quantity motionMedian(std::vector<Quantity>& values)
		{
			auto mid  = values.begin() + values.size() / 2;
			auto less = [](const auto& a, const auto& b)
			{
				return a.raw() < b.raw();
			};
			std::nth_element(values.begin(), mid, values.end(), less);
			if (values.size() % 2)
				return *mid;
			return Quantity(std::midpoint(std::max_element(values.begin(), mid, less)->raw(), mid->raw()));
		}
	}    // namespace motion_detail

	/// Componentwise Theil-Sen fit to an ordered range of dated ECEF positions. All differences use the
	/// east and north axes at the last point. Supply a constant ECEF baseline to fit only the residual.
	/// Only pairs at least minimumSpan apart contribute slopes. All observations contribute to scatter.
	/// Returns no fit for invalid input or no qualifying pair. Storage is quadratic in the sample count,
	/// so use representative epochs for long, densely sampled records.
	template<std::ranges::forward_range History, class Frame = typename std::ranges::range_value_t<History>::reference_frame, class Unit = meters_per_second<>>
	    requires motion_detail::local_axes<std::ranges::range_value_t<History>> &&
	             std::same_as<Frame, typename std::ranges::range_value_t<History>::reference_frame> && units::same_dimension<Unit, meters_per_second<>>
	[[nodiscard]] std::optional<HorizontalFit> fitHorizontalVelocity(History&& history, julian_years<> minimumSpan, const Vector<Frame, Unit>& baseline = {})
	{
		using P     = std::ranges::range_value_t<History>;
		using Local = ENUFrame<typename P::datum_type>;
		if (!std::isfinite(minimumSpan.raw()) || minimumSpan.raw() <= 0)
			return std::nullopt;

		auto       last = std::ranges::begin(history);
		const auto end  = std::ranges::end(history);
		if (last == end || !motion_detail::finitePosition(*last))
			return std::nullopt;
		for (auto it = std::ranges::next(last); it != end; ++it)
		{
			if (!motion_detail::finitePosition(*it) || (*it).date().raw() <= (*last).date().raw())
				return std::nullopt;
			last = it;
		}

		const auto& anchor = *last;
		if (last == std::ranges::begin(history))
			return std::nullopt;
		const auto axes = motion_detail::localAxes(anchor);

		// Subtract locally before rotating, retaining small displacements at Earth-radius coordinates.
		struct Observation
		{
			years<>  epoch;
			meters<> east, north;
		};
		std::vector<Observation> observations;
		const auto [vx, vy, vz] = baseline.vector();
		for (const auto& p : history)
		{
			const auto           dt = motion_detail::epochInterval(p.date(), anchor.date());
			const CartesianTuple offset((p.x() - anchor.x()) - vx * dt, (p.y() - anchor.y()) - vy * dt, (p.z() - anchor.z()) - vz * dt);
			const auto           enu = Local::rotateFromECEF(offset, axes);
			if (!std::isfinite(enu.x().raw()) || !std::isfinite(enu.y().raw()))
				return std::nullopt;
			observations.push_back({p.date(), enu.x(), enu.y()});
		}

		std::vector<meters_per_second<>> east, north;
		for (const auto& hi : observations)
		{
			for (const auto& lo : observations)
			{
				// Compare on the epoch scale. Subtracting 2020.0 from 2020.1 rounds below 0.1.
				if (lo.epoch.raw() >= hi.epoch.raw() || lo.epoch.raw() + minimumSpan.raw() > hi.epoch.raw())
					break;
				const auto span = motion_detail::epochInterval(hi.epoch, lo.epoch);
				east.emplace_back((hi.east - lo.east) / span);
				north.emplace_back((hi.north - lo.north) / span);
				if (!std::isfinite(east.back().raw()) || !std::isfinite(north.back().raw()))
					return std::nullopt;
			}
		}
		if (east.empty())
			return std::nullopt;
		const HorizontalVelocity trend{motion_detail::motionMedian(east), motion_detail::motionMedian(north)};
		std::vector<meters<>>    x, y;
		for (auto& p : observations)
		{
			const auto dt = motion_detail::epochInterval(p.epoch, anchor.date());
			p.east -= trend.east * dt;
			p.north -= trend.north * dt;
			if (!std::isfinite(p.east.raw()) || !std::isfinite(p.north.raw()))
				return std::nullopt;
			x.push_back(p.east);
			y.push_back(p.north);
		}
		const auto e0 = motion_detail::motionMedian(x), n0 = motion_detail::motionMedian(y);
		x.clear();
		for (const auto& p : observations)
		{
			x.emplace_back(std::hypot((p.east - e0).raw(), (p.north - n0).raw()));
			if (!std::isfinite(x.back().raw()))
				return std::nullopt;
		}
		return HorizontalFit{trend, motion_detail::motionMedian(x)};
	}

	/// A horizontal field sample. Each pair of components is expressed in its own local axes.
	template<motion_detail::ecef_position P>
	struct HorizontalSample
	{
		P                  position;
		HorizontalVelocity velocity;
		double             weight = 1.0;
	};

	struct HorizontalInterpolation
	{
		meters<>                scale;                             ///< Distance at which the spatial weight is one quarter.
		meters<>                radius;                            ///< Inclusive outer chord distance.
		meters_per_second<>     threshold;                         ///< Huber threshold on the horizontal velocity residual.
		std::optional<meters<>> minimumDistance = std::nullopt;    ///< When set, exclude distances up to and including this value.
		double                  priorWeight     = 0.0;             ///< Additional weight at zero velocity.
		std::size_t             iterations      = 5;
	};

	struct HorizontalEstimate
	{
		HorizontalVelocity velocity;
		std::size_t        count;    ///< Positive-weight samples in range, excluding the prior.
	};

	/// Interpolate local east and north components within a regional neighborhood. Epochs do not enter
	/// the ECEF chord distance. Supply samples representing the same field. The starting estimate is zero.
	/// Each iteration weights by sample weight / (1 + (distance / scale)^2)^2 times the Huber weight.
	/// Returns no estimate for invalid inputs or an empty neighborhood, even with a prior.
	template<motion_detail::ecef_position P, std::ranges::input_range Samples>
	    requires std::same_as<std::ranges::range_value_t<Samples>, HorizontalSample<P>>
	[[nodiscard]] std::optional<HorizontalEstimate> interpolateHorizontalVelocity(const P& query, Samples&& samples, const HorizontalInterpolation& options)
	{
		const auto [scale, radius, threshold, minimum, prior, iterations] = options;
		if (!motion_detail::finitePosition(query) || !std::isfinite(scale.raw()) || scale.raw() <= 0 || !std::isfinite(radius.raw()) || radius.raw() <= 0 ||
		    !std::isfinite(threshold.raw()) || threshold.raw() <= 0 ||
		    (minimum && (!std::isfinite(minimum->raw()) || minimum->raw() < 0 || minimum->raw() >= radius.raw())) || !std::isfinite(prior) || prior < 0 ||
		    !iterations)
			return std::nullopt;

		struct Neighbor
		{
			HorizontalVelocity velocity;
			double             weight;
		};
		std::vector<Neighbor> neighbors;
		for (const auto& sample : samples)
		{
			const auto& [p, v, weight] = sample;
			if (weight == 0)
				continue;
			if (!motion_detail::finitePosition(p) || !std::isfinite(v.east.raw()) || !std::isfinite(v.north.raw()) || !std::isfinite(weight) || weight < 0)
				return std::nullopt;
			const CartesianTuple delta(p.x() - query.x(), p.y() - query.y(), p.z() - query.z());
			const auto           distance = delta.magnitude();
			if (distance.raw() > radius.raw() || (minimum && distance.raw() <= minimum->raw()))
				continue;
			const double ratio  = distance.raw() / scale.raw();
			const double factor = 1 + ratio * ratio;
			neighbors.push_back({v, weight / (factor * factor)});
		}
		if (neighbors.empty())
			return std::nullopt;

		HorizontalVelocity estimate{};
		for (std::size_t pass = 0; pass < iterations; ++pass)
		{
			HorizontalVelocity sum{};
			double             mass = 0;
			for (const auto& [v, weight] : neighbors)
			{
				const double error = std::hypot((v.east - estimate.east).raw(), (v.north - estimate.north).raw());
				const double w     = weight / std::max(1.0, error / threshold.raw());
				sum.east += v.east * w;
				sum.north += v.north * w;
				mass += w;
			}
			if (mass <= 0 || !std::isfinite(mass + prior) || !std::isfinite(sum.east.raw()) || !std::isfinite(sum.north.raw()))
				return std::nullopt;
			estimate = {sum.east / (mass + prior), sum.north / (mass + prior)};
		}
		return HorizontalEstimate{estimate, neighbors.size()};
	}
}    // namespace coordinates

#endif    // stationMotion_h
