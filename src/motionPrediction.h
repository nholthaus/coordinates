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

#ifndef motionPrediction_h
#define motionPrediction_h

#include <chrono>
#include <cmath>
#include <concepts>
#include <stdexcept>
#include <utility>

#include "stationMotion.h"

inline namespace coordinates
{
	/// Predicted position in the input frame, total displacement along the starting local axes
	/// of that frame and the original velocity estimate (including any model-specific diagnostics).
	template<class Position, class Estimate>
	struct MotionPrediction
	{
		Position position;
		meters<> east, north, up;
		Estimate estimate;
	};

	namespace motion_detail
	{
		template<class P>
		concept station_position = local_axes<P> || std::same_as<P, Coordinate<Geodetic3DFrame<typename P::datum_type>, typename P::tuple_type>>;

		template<class Date>
		concept observation_date = std::same_as<Date, years<>> || std::same_as<Date, std::chrono::year_month_day>;

		template<class Model>
		using model_site = PositionECEF<typename Model::datum_type>;

		// Deduce the supplied frame and scale before considering any implicit conversion.
		template<class V, class Frame>
		concept station_velocity = std::same_as<V, Vector<Frame, typename V::unit_type>> && units::same_dimension<typename V::unit_type, meters_per_second<>>;

		template<class Model>
		concept station_model = requires(const Model& model, const model_site<Model>& site, years<> target) {
			requires station_velocity<decltype(model(site, target).velocity), typename model_site<Model>::reference_frame>;
		};

		struct Interval
		{
			years<>        from, to;
			julian_years<> elapsed;
		};

		[[nodiscard]] inline Interval interval(years<> from, years<> to)
		{
			if (!std::isfinite(from.raw()) || !std::isfinite(to.raw()) || from.raw() <= 0 || to.raw() <= 0)
				throw std::invalid_argument("Expected positive finite decimal epochs");
			return {from, to, epochInterval(to, from)};
		}

		[[nodiscard]] inline Interval interval(std::chrono::year_month_day from, std::chrono::year_month_day to)
		{
			using namespace std::chrono;
			const auto epoch = [](year_month_day date)
			{
				if (!date.ok() || int(date.year()) <= 0)
					throw std::invalid_argument("Invalid observation date");
				const auto day = (sys_days(date) - sys_days(date.year() / January / 1)).count();
				return units::time::years<>(int(date.year()) + day / (date.year().is_leap() ? 366.0 : 365.0));
			};
			return {epoch(from), epoch(to), julian_years<>((sys_days(to) - sys_days(from)).count() / 365.25)};
		}

		template<station_position P>
		void validateStation(const P& point)
		{
			const auto [x, y, z] = point.point();
			if (!std::isfinite(x.raw()) || !std::isfinite(y.raw()) || !std::isfinite(z.raw()))
				throw std::invalid_argument("Nonfinite station position");
			if constexpr (!ecef_position<P>)
			{
				if (std::abs(degrees<>(x).raw()) > 90.0 || degrees<>(y).raw() < -180.0 || degrees<>(y).raw() > 360.0)
					throw std::invalid_argument("Invalid latitude or longitude");
			}
		}

		template<local_axes Earth>
		void validateSurveySite(const Earth& site)
		{
			if (!finitePosition(site))
				throw std::overflow_error("Nonfinite survey coordinates");
			if (site.x().raw() == 0 && site.y().raw() == 0 && site.z().raw() == 0)
				throw std::invalid_argument("No survey position at the Earth's centre");
		}
	}    // namespace motion_detail

	/// Predict motion at one site. The explicit starting epoch labels the supplied components.
	/// Model::datum_type specifies the model realization. The model receives the corresponding
	/// dated ECEF point and the target epoch, and returns an estimate with an ECEF velocity.
	/// An ECEF position at the Earth's centre has no local axes and is rejected before sampling.
	/// The velocity is sampled once at the start. Errors from the model propagate to the caller.
	/// Decimal-year differences denote Julian years. Civil dates use elapsed 24-hour days and
	/// label frame transforms with the fractional calendar year at each midnight.
	template<motion_detail::station_position P, motion_detail::observation_date Date, motion_detail::station_model Model>
	[[nodiscard]] auto predictMotion(P position, Date from, Date to, const Model& model)
	{
		using Site       = motion_detail::model_site<Model>;
		using Horizontal = ecef_horizontal_datum_t<typename P::datum_type>;
		using Earth      = PositionECEF<Datum<Horizontal>>;

		const auto interval = motion_detail::interval(from, to);
		motion_detail::validateStation(position);
		auto data = position.frameData();
		data.date = interval.from;
		position.setFrameData(data);

		const Earth start(position);
		motion_detail::validateSurveySite(start);
		const Site site(start);
		auto       estimate     = model(site, interval.to);
		const auto [vx, vy, vz] = estimate.velocity.vector();
		if (!std::isfinite(vx.raw()) || !std::isfinite(vy.raw()) || !std::isfinite(vz.raw()))
			throw std::invalid_argument("Nonfinite station velocity");

		using Result = MotionPrediction<P, decltype(estimate)>;
		if (interval.elapsed.raw() == 0)
			return Result{position, {}, {}, {}, std::move(estimate)};

		const Site  advanced = motion_detail::advanceStation(site, estimate.velocity, interval.elapsed, interval.to);
		const Earth finish(advanced);
		if (!motion_detail::finitePosition(finish))
			throw std::overflow_error("Nonfinite predicted position");

		// A frame tie can change over the interval. Convert both endpoints at their own
		// epochs. On common axes keep the small displacement at full precision instead.
		CartesianTuple delta;
		if constexpr (std::same_as<Site, Earth>)
			delta = CartesianTuple(vx * interval.elapsed, vy * interval.elapsed, vz * interval.elapsed);
		else
			delta = CartesianTuple(finish.x() - start.x(), finish.y() - start.y(), finish.z() - start.z());
		const FrameData axes(Geodetic2DFrame<Horizontal>::convertFromBaseFrame(CartesianTuple(start.x(), start.y(), start.z())), interval.from);
		const auto      enu = ENUFrame<Horizontal>::rotateFromECEF(delta, axes);
		return Result{P(finish), enu.x(), enu.y(), enu.z(), std::move(estimate)};
	}
}    // namespace coordinates

#endif    // motionPrediction_h
