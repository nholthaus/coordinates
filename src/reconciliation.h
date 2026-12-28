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

#ifndef reconciliation_h
#define reconciliation_h

#include <cmath>
#include <concepts>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

#include "heights.h"
#include "motionPrediction.h"

inline namespace coordinates
{
	namespace motion_detail
	{
		template<class P>
		concept survey_position = station_position<P> && (ecef_position<P> || std::same_as<heights::kind_for<typename P::datum_type>, heights::Ellipsoidal>);

		template<survey_position P>
		using survey_earth = PositionECEF<Datum<ecef_horizontal_datum_t<typename P::datum_type>>>;

		template<class A, class B>
		concept comparable_stations = traits::is_convertible_frame<typename A::reference_frame, typename B::reference_frame>;

		template<local_axes Earth>
		void validateSurveySite(const Earth& site)
		{
			if (!finitePosition(site))
				throw std::overflow_error("Nonfinite survey coordinates");
			if (site.x().raw() == 0 && site.y().raw() == 0 && site.z().raw() == 0)
				throw std::invalid_argument("No survey position at the Earth's centre");
		}
	}    // namespace motion_detail

	/// A position at a confirmed coordinate epoch. A receiver may report a point at the
	/// project epoch. Do not substitute the time of collection.
	template<motion_detail::survey_position P>
	class SurveyPoint
	{
	public:
		/// Supply a decimal year even for an undated coordinate. Only a datum's default
		/// date can be replaced. A conflicting, non-default date needs review by the caller.
		template<std::same_as<P> Source, std::same_as<years<>> Epoch>
		explicit SurveyPoint(const Source& position, Epoch epoch)
		    : m_position(position.point(), epoch)
		{
			motion_detail::validateStation(position);
			if (!std::isfinite(epoch.raw()) || epoch.raw() <= 0)
				throw std::invalid_argument("Expected a positive finite coordinate epoch");
			if (position.date().raw() != epoch.raw() && position.date().raw() != P::datum_type::epoch().raw())
				throw std::invalid_argument("Coordinate epoch conflicts with the supplied position");
			motion_detail::validateSurveySite(motion_detail::survey_earth<P>(m_position));
		}

		[[nodiscard]] const P& position() const& noexcept
		{
			return m_position;
		}
		[[nodiscard]] P position() &&
		{
			return std::move(m_position);
		}
		[[nodiscard]] years<> epoch() const
		{
			return m_position.date();
		}

	private:
		P m_position;
	};

	template<motion_detail::survey_position P, std::same_as<years<>> Epoch>
	SurveyPoint(const P&, Epoch) -> SurveyPoint<P>;

	/// Expected position in the observed frame, units and epoch. Components are observed
	/// minus expected, expressed on the expected point's local axes. No acceptance threshold
	/// is implied. Motion is populated only when an epoch change required a model.
	template<class Position, class Prediction = std::monostate>
	struct Reconciliation
	{
		Position                  expected;
		meters<>                  east, north, up;
		std::optional<Prediction> motion;

		[[nodiscard]] meters<> horizontal() const
		{
			return meters<>(std::hypot(east.raw(), north.raw()));
		}
		[[nodiscard]] meters<> distance() const
		{
			return meters<>(std::hypot(east.raw(), north.raw(), up.raw()));
		}
	};

	namespace motion_detail
	{
		template<survey_position P, class Prediction = std::monostate>
		[[nodiscard]] auto residual(const survey_earth<P>& expected, const SurveyPoint<P>& observed, std::optional<Prediction> motion = {})
		{
			using Horizontal = typename survey_earth<P>::datum_type;
			const survey_earth<P> actual(observed.position());
			validateSurveySite(expected);

			const CartesianTuple delta(actual.x() - expected.x(), actual.y() - expected.y(), actual.z() - expected.z());
			const FrameData      axes(Geodetic2DFrame<Horizontal>::convertFromBaseFrame(expected.point()), observed.epoch());
			const auto           enu = ENUFrame<Horizontal>::rotateFromECEF(delta, axes);
			if (!std::isfinite(enu.x().raw()) || !std::isfinite(enu.y().raw()) || !std::isfinite(enu.z().raw()))
				throw std::overflow_error("Nonfinite survey residual");
			return Reconciliation<P, Prediction>{P(expected), enu.x(), enu.y(), enu.z(), std::move(motion)};
		}
	}    // namespace motion_detail

	/// Compare positions at a common coordinate epoch. No site velocity is assumed.
	template<motion_detail::survey_position R, motion_detail::survey_position P>
	    requires motion_detail::comparable_stations<R, P>
	[[nodiscard]] auto reconcile(const SurveyPoint<R>& reference, const SurveyPoint<P>& observed)
	{
		if (reference.epoch().raw() != observed.epoch().raw())
			throw std::invalid_argument("Different coordinate epochs require a motion model");
		return motion_detail::residual<P>(motion_detail::survey_earth<P>(reference.position()), observed);
	}

	/// Move the reference once to the observed coordinate epoch, then express it on the
	/// observed axes. Matching epochs bypass the model, even outside its coverage.
	template<motion_detail::survey_position R, motion_detail::survey_position P, motion_detail::station_model Model>
	    requires motion_detail::comparable_stations<R, P> && motion_detail::comparable_stations<R, motion_detail::model_site<Model>>
	[[nodiscard]] auto reconcile(const SurveyPoint<R>& reference, const SurveyPoint<P>& observed, const Model& model)
	{
		using Earth = motion_detail::survey_earth<P>;
		const motion_detail::survey_earth<R> start(reference.position());
		using Prediction = decltype(predictMotion(start, reference.epoch(), observed.epoch(), model));
		if (reference.epoch().raw() == observed.epoch().raw())
			return motion_detail::residual<P, Prediction>(Earth(start), observed);

		auto motion = predictMotion(start, reference.epoch(), observed.epoch(), model);
		motion_detail::validateSurveySite(motion.position);
		const Earth expected(motion.position);
		return motion_detail::residual<P>(expected, observed, std::optional{std::move(motion)});
	}

	/// Replace the assigned coordinates of a single base while holding the measured ECEF
	/// baseline fixed. All three inputs must share axes and epoch. Requires the original
	/// rover position tied to oldBase. Network adjustments and local calibrations need
	/// their actual solution and cannot be inferred from a nearby base change.
	template<motion_detail::survey_position P, motion_detail::survey_position A, motion_detail::survey_position B>
	    requires std::same_as<motion_detail::survey_earth<P>, motion_detail::survey_earth<A>> &&
	             std::same_as<motion_detail::survey_earth<P>, motion_detail::survey_earth<B>>
	[[nodiscard]] SurveyPoint<P> rebase(const SurveyPoint<P>& rover, const SurveyPoint<A>& oldBase, const SurveyPoint<B>& newBase)
	{
		if (rover.epoch().raw() != oldBase.epoch().raw() || rover.epoch().raw() != newBase.epoch().raw())
			throw std::invalid_argument("A base revision requires a common coordinate epoch");
		using Earth = motion_detail::survey_earth<P>;
		const Earth point(rover.position()), before(oldBase.position()), after(newBase.position());
		const Earth updated(point.x() + (after.x() - before.x()), point.y() + (after.y() - before.y()), point.z() + (after.z() - before.z()), rover.epoch());
		motion_detail::validateSurveySite(updated);
		return SurveyPoint<P>(P(updated), rover.epoch());
	}
}    // namespace coordinates

#endif    // reconciliation_h
