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
/// @file fields.h
/// @brief Near-surface WGS 84 normal gravity and the lower U.S. Standard Atmosphere, 1976.

#ifndef coordinates_fields_h
#define coordinates_fields_h

#include <array>
#include <cmath>
#include <concepts>
#include <limits>
#include <stdexcept>

#include "kinematics.h"
#include "rotationDetail.h"

inline namespace coordinates
{
	/// Somigliana gravity with the second-order free-air correction (WGS 84, equations 4-1 and 4-3).
	/// The height in this series is ellipsoidal, even for a site given in an orthometric datum.
	template<class Datum, template<class> class Angles, template<class> class Heights>
	    requires std::same_as<typename Datum::reference_ellipsoid, ellipsoids::WGS84>
	[[nodiscard]] constexpr units::acceleration::meters_per_second_squared<>
	normalGravity(const PositionGeodetic<Datum, Angles, Heights>& site)
	{
		using Wgs = ellipsoids::WGS84;
		constexpr double f = Wgs::f(), e2 = Wgs::e2();
		constexpr double k = 0.001931852652458, m = 0.003449786506841;
		constexpr units::acceleration::meters_per_second_squared<> equator(9.7803253359);

		const auto latitude = site.latitude();
		if (!(latitude.raw() >= -90 && latitude.raw() <= 90))
			throw std::out_of_range("Normal gravity requires a geodetic latitude between -90 and 90 degrees");

		const double longitude = site.longitude().raw();
		if (!(longitude >= -180 && longitude <= 360))
			throw std::out_of_range("Normal gravity requires longitude in [-180, 180] or [0, 360] degrees");

		const auto height = [&] {
			if constexpr (traits::is_ellipsoid<typename Datum::vertical_datum>)
				return site.altitude();
			else
				return site.toEllipsoidHeight();
		}();
		constexpr double limit = (std::numeric_limits<double>::max)();
		if (!(height.raw() >= -limit && height.raw() <= limit))
			throw std::out_of_range("Normal gravity requires a finite ellipsoidal height");

		const double s = rotation::detail::sinDouble(latitude.template to<units::angle::radians<>>().raw());
		const double u = height.raw() / Wgs::a().raw();
		const auto surface = equator * ((1 + k * s * s) / rotation::detail::sqrtDouble(1 - e2 * s * s));
		return surface * (1 - 2 * u * (1 + f + m - 2 * f * s * s) + 3 * u * u);
	}

	/// Positive down in the local NED frame. Use ordinary vector conversion for other axes.
	template<class Datum, template<class> class Angles, template<class> class Heights>
	    requires std::same_as<typename Datum::reference_ellipsoid, ellipsoids::WGS84>
	[[nodiscard]] constexpr AccelerationVector<NEDFrame<Datum>>
	gravityVector(const PositionGeodetic<Datum, Angles, Heights>& site)
	{
		using Mps2 = units::acceleration::meters_per_second_squared<>;
		const PositionGeodetic<Datum> origin(dispatchers::sphericalComponents(site.point()), site.date());
		return {Mps2(0), Mps2(0), normalGravity(site), origin, site.date()};
	}

	namespace heights
	{
		/// Standard atmosphere altitude above sea level, expressed as distance Z or geopotential height H.
		using Geometric    = units::kind<"geometric_altitude", units::length::meters<>>;
		using Geopotential = units::kind<"geopotential_altitude", units::length::meters<>>;
	}

	struct Atmosphere
	{
		units::temperature::kelvin<>                temperature;
		units::pressure::pascals<>                  pressure;
		units::density::kilograms_per_cubic_meter<> density;
		units::velocity::meters_per_second<>        speedOfSound;
	};

	namespace atmosphere_detail
	{
		inline constexpr double radius = 6356766;           // effective radius in metres
		inline constexpr double gas    = 8314.32 / 28.9644; // dry air, J/(kg K)

		// C++23 lacks constexpr log1p and exp. The series only cover a single layer.
		constexpr double logRatio(double x)
		{
			if consteval
			{
				const double z = x / (2 + x);  // log(1+x) = 2 atanh(z), |z| < 0.15
				double sum = 0;
				for (int n = 23; n >= 1; n -= 2)
					sum = 1.0 / n + z * z * sum;
				return 2 * z * sum;
			}
			else
			{
				return std::log1p(x);
			}
		}

		constexpr double pressureRatio(double exponent)
		{
			if consteval
			{
				const double x = exponent / 4;  // |x| < 0.8
				double sum = 1;
				for (int n = 18; n >= 1; --n)
					sum = 1 + x * sum / n;
				return (sum * sum) * (sum * sum);
			}
			else
			{
				return std::exp(exponent);
			}
		}

		struct Layer
		{
			double base, lapse; // geopotential metres, kelvins per metre
			double temperature = 288.15, pressure = 101325;

			constexpr double pressureAt(double dh) const
			{
				const double x = dh / temperature;
				const double integral = lapse == 0 ? x : logRatio(lapse * x) / lapse;
				return pressure * pressureRatio(-9.80665 / gas * integral);
			}
		};

		// Compute each base just once. Using rounded table pressures introduces jumps at the boundaries.
		inline constexpr auto layers = [] {
			std::array<Layer, 7> result{{
				{0, -0.0065}, {11000, 0}, {20000, 0.001}, {32000, 0.0028},
				{47000, 0}, {51000, -0.0028}, {71000, -0.002}
			}};
			for (std::size_t i = 1; i < result.size(); ++i)
			{
				const auto& previous = result[i - 1];
				const double dh = result[i].base - previous.base;
				result[i].temperature = previous.temperature + previous.lapse * dh;
				result[i].pressure = previous.pressureAt(dh);
			}
			return result;
		}();

		// U.S. Standard Atmosphere 1976, table 8. M/M0 at 500 m geometric intervals.
		constexpr double molecularWeightRatio(double z)
		{
			constexpr std::array ratios{1.0, 0.999996, 0.999989, 0.999971, 0.999941, 0.999909, 0.999870,
			                            0.999829, 0.999786, 0.999741, 0.999694, 0.999641, 0.999579};
			const double index = (z - 80000) / 500;
			const auto i = static_cast<std::size_t>(index);
			if (i >= ratios.size() - 1)
				return ratios.back();
			return ratios[i] + (index - static_cast<double>(i)) * (ratios[i + 1] - ratios[i]);
		}
	}

	/// Convert geometric distance Z to geopotential height H for the standard atmosphere.
	[[nodiscard]] constexpr heights::Geopotential geopotentialAltitude(std::same_as<heights::Geometric> auto altitude)
	{
		constexpr double r = atmosphere_detail::radius;
		const double z = altitude.raw();
		if (!(z > -r && z < std::numeric_limits<double>::infinity()))
			throw std::out_of_range("Geometric altitude must be finite and above the centre of the model Earth");
		return heights::Geopotential(r * (z / (r + z)));
	}

	/// Convert geopotential height H back to geometric distance Z.
	[[nodiscard]] constexpr heights::Geometric geometricAltitude(std::same_as<heights::Geopotential> auto altitude)
	{
		constexpr double r = atmosphere_detail::radius;
		const double h = altitude.raw();
		if (!(h < r && h > -std::numeric_limits<double>::infinity()))
			throw std::out_of_range("Geopotential altitude must be finite and below the model Earth radius");
		return heights::Geometric(r * (h / (r - h)));
	}

	/// Seven layers from sea level to 86 km geometric (about 84.852 km geopotential).
	[[nodiscard]] constexpr Atmosphere standardAtmosphere(std::same_as<heights::Geopotential> auto altitude)
	{
		constexpr auto top = geopotentialAltitude(heights::Geometric(86000));
		const double h = altitude.raw();
		if (!(h >= 0 && h <= top.raw()))
			throw std::out_of_range("Standard atmosphere requires 0 to 86 km geometric altitude");

		std::size_t i = 0;
		const auto& layers = atmosphere_detail::layers;
		while (i + 1 < layers.size() && h >= layers[i + 1].base)
			++i;
		const auto& layer = layers[i];
		const double dh = h - layer.base;
		const double tm = layer.temperature + layer.lapse * dh;
		const double p = layer.pressureAt(dh);
		const double rt = atmosphere_detail::gas * tm;
		constexpr auto transition = geopotentialAltitude(heights::Geometric(80000));
		const double t = h <= transition.raw() ? tm : tm * atmosphere_detail::molecularWeightRatio(geometricAltitude(altitude).raw());
		return {units::temperature::kelvin<>(t), units::pressure::pascals<>(p),
		        units::density::kilograms_per_cubic_meter<>(p / rt),
		        units::velocity::meters_per_second<>(rotation::detail::sqrtDouble(1.4 * rt))};
	}

	[[nodiscard]] constexpr Atmosphere standardAtmosphere(std::same_as<heights::Geometric> auto altitude)
	{
		return standardAtmosphere(geopotentialAltitude(altitude));
	}
}

#endif // coordinates_fields_h
