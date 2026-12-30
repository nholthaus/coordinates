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
#ifndef coordinates_egm96gravity_h
#define coordinates_egm96gravity_h

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "fields.h"
#include "positionECEF.h"

inline namespace coordinates
{
	class EGM96Gravity;

	/// Apparent gravity in local north, east and down axes, including Earth's centrifugal acceleration.
	template<class Datum, template<class> class Angles, template<class> class Heights>
	    requires std::same_as<typename Datum::reference_ellipsoid, ellipsoids::WGS84>
	[[nodiscard]] AccelerationVector<NEDFrame<Datum>>
	gravityVector(const PositionGeodetic<Datum, Angles, Heights>& site, const EGM96Gravity& model);

	/// Load the fully normalized, tide-free ICGEM EGM96.gfc once. Independent of the geoid height table.
	class EGM96Gravity
	{
		static constexpr int degree = 360;
		static constexpr double gm = 398600441500000.0;
		static constexpr double radius = 6378136.3;

		// Store by order, then degree. The recursion weights are common to all sites.
		struct Term
		{
			double cosine{}, sine{}, a{}, b{};
		};
		static constexpr std::size_t index(int n, int m)
		{
			return static_cast<std::size_t>(m * (2 * degree + 1 - m) / 2 + n);
		}

	public:
		explicit EGM96Gravity(const std::filesystem::path& file)
		{
			std::ifstream input(file);
			input.imbue(std::locale::classic());
			if (!input)
				throw std::runtime_error("Cannot open EGM96 coefficient file");

			std::string line, key, value;
			bool name = false, tide = false, mass = false, scale = false, complete = false;
			while (std::getline(input, line))
			{
				std::istringstream row(line);
				row.imbue(std::locale::classic());
				if (!(row >> key))
					continue;
				if (key == "end_of_head")
					break;
				double number;
				if (key == "modelname")
					name = row >> value && value == "EGM96";
				if (key == "tide_system")
					tide = row >> value && value == "tide_free";
				if (key == "norm" && (!(row >> value) || value != "fully_normalized"))
					throw std::runtime_error("Expected fully normalized EGM96 coefficients");
				if (key == "earth_gravity_constant")
					mass = row >> number && number == gm;
				if (key == "radius")
					scale = row >> number && number == radius;
				if (key == "max_degree")
					complete = row >> number && number == degree;
			}
			if (!(name && tide && mass && scale && complete && key == "end_of_head"))
				throw std::runtime_error("Expected the tide-free ICGEM EGM96 model through degree 360");

			m_terms.resize(index(degree, degree) + 1);
			for (int n = 0; n <= degree; ++n)
			{
				for (int m = 0; m <= n; ++m)
				{
					auto& t = m_terms[index(n, m)];
					if (n != 1)    // The geocentric model omits degree one.
					{
						int l, order;
						if (!(input >> key >> l >> order >> t.cosine >> t.sine) || key != "gfc" || l != n || order != m ||
						    !std::isfinite(t.cosine) || !std::isfinite(t.sine) || (n == 0 && t.cosine != 1) ||
						    (m == 0 && t.sine != 0))
							throw std::runtime_error("Missing or invalid EGM96 harmonic coefficient");
						std::getline(input, line);  // Formal uncertainties
					}
					if (n == m)
						t.a = m == 0 ? 1.0 : (m == 1 ? std::sqrt(3.0) : std::sqrt(1 + 0.5 / m));
					else
					{
						const double ratio = (2.0 * n + 1) / (n * n - m * m);
						t.a = std::sqrt(ratio * (2 * n - 1));
						t.b = std::sqrt(ratio * ((n - 1) * (n - 1) - m * m) / (2 * n - 3));
					}
				}
			}
			if (input >> key)
				throw std::runtime_error("Trailing EGM96 coefficient data");
		}

	private:
		std::vector<Term> m_terms;

		template<class Datum, template<class> class Angles, template<class> class Heights>
		    requires std::same_as<typename Datum::reference_ellipsoid, ellipsoids::WGS84>
		friend AccelerationVector<NEDFrame<Datum>>
		gravityVector(const PositionGeodetic<Datum, Angles, Heights>&, const EGM96Gravity&);

		struct Gradient
		{
			double north{}, east{}, up{};
		};

		// Differentiate the fully normalized potential in spherical coordinates. Carry P/cos(phi)
		// separately for nonzero orders, so the east component remains defined at both poles.
		[[nodiscard]] Gradient attraction(double r, double s, double c, double longitude) const
		{
			if (m_terms.empty())
				throw std::logic_error("Empty gravity model");
			std::array<double, degree + 1> powers{1.0};
			for (std::size_t i = 1; i < powers.size(); ++i)
				powers[i] = powers[i - 1] * (radius / r);

			struct Legendre
			{
				double p, derivative, overCos;
			};
			Legendre diagonal{1, 0, 0};
			Gradient g;
			for (int m = 0; m <= degree; ++m)
			{
				const double cl = std::cos(m * longitude), sl = std::sin(m * longitude);
				if (m > 0)
				{
					const double k = m_terms[index(m, m)].a;
					diagonal = {k * c * diagonal.p, k * (c * diagonal.derivative - s * diagonal.p), k * diagonal.p};
				}
				Legendre prev{}, current = diagonal;
				for (int n = m; n <= degree; ++n)
				{
					const auto& t = m_terms[index(n, m)];
					if (n > m)
					{
						const Legendre next{
						        t.a * s * current.p - t.b * prev.p,
						        t.a * (c * current.p + s * current.derivative) - t.b * prev.derivative,
						        t.a * s * current.overCos - t.b * prev.overCos};
						prev = current;
						current = next;
					}
					const double weight = powers[static_cast<std::size_t>(n)];
					const double harmonic = weight * (t.cosine * cl + t.sine * sl);
					g.north += harmonic * current.derivative;
					g.east += weight * m * (t.sine * cl - t.cosine * sl) * current.overCos;
					g.up -= (n + 1) * harmonic * current.p;
				}
			}
			const double scale = gm / r / r;
			return {scale * g.north, scale * g.east, scale * g.up};
		}
	};

	template<class Datum, template<class> class Angles, template<class> class Heights>
	    requires std::same_as<typename Datum::reference_ellipsoid, ellipsoids::WGS84>
	AccelerationVector<NEDFrame<Datum>>
	gravityVector(const PositionGeodetic<Datum, Angles, Heights>& site, const EGM96Gravity& model)
	{
		const PositionGeodetic<Datum> origin(dispatchers::sphericalComponents(site.point()), site.date());
		if (!(std::abs(origin.latitude().raw()) <= 90 && origin.longitude().raw() >= -180 && origin.longitude().raw() <= 360))
			throw std::out_of_range("Invalid EGM96 latitude or longitude");
		const PositionECEF<Datum> p = origin;
		const double xy = std::hypot(p.x().raw(), p.y().raw());
		const double r = std::hypot(xy, p.z().raw());
		if (!(r >= 0.99 * EGM96Gravity::radius && std::isfinite(r)))
			throw std::out_of_range("EGM96 requires a finite position near or above Earth's surface");

		const double lat = origin.latitude().template to<units::angle::radians<>>().raw();
		const double lon = origin.longitude().template to<units::angle::radians<>>().raw();
		const auto g = model.attraction(r, p.z().raw() / r, xy / r, lon);

		// Rotate from geocentric to geodetic north and up, then add the outward spin term.
		const double tilt = lat - std::atan2(p.z().raw(), xy);
		const double spin = earth::ROTATION_RATE.raw() * earth::ROTATION_RATE.raw() * xy;
		using Mps2 = units::acceleration::meters_per_second_squared<>;
		const Mps2 north(g.north * std::cos(tilt) - g.up * std::sin(tilt) - spin * std::sin(lat));
		const Mps2 down(-g.north * std::sin(tilt) - g.up * std::cos(tilt) - spin * std::cos(lat));
		return {north, Mps2(g.east), down, origin, site.date()};
	}
}    // namespace coordinates

#endif    // coordinates_egm96gravity_h
