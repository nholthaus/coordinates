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
// A pinhole perspective camera that projects world-frame Cartesian points to image pixels. Setup is one call:
// construct with the image size, then `lookAt(eye, target)`; `project(worldPoint)` returns the pixel. The
// camera derives its own right/up/forward basis and its focal length from the field of view, so the caller
// never assembles a projection by hand. A point at or behind the lens projects to the off-image sentinel
// `Pixel{-1, -1}`. Project a pair of points to clip their connecting segment to the image.
//
//--------------------------------------------------------------------------------------------------

#ifndef camera_h
#define camera_h

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <units.h>

#include "pixel.h"
#include "vector3.h"

inline namespace coordinates
{
	inline namespace topography
	{
		using namespace units;
		using namespace units::literals;

		//	----------------------------------------------------------------------------
		//	CLASS		Camera
		//  ----------------------------------------------------------------------------
		///	@brief		A pinhole perspective camera projecting world Cartesian points to image pixels.
		///	@details	Owns the image size, the eye position, the view basis (right/up/forward), the field of view,
		///				and the derived focal length. `lookAt(eye, target)` orients the camera in one call; a
		///				sensible default field of view is set at construction. `project(point)` divides the point's
		///				camera-space lateral offsets by its forward depth, so near geometry looms larger than far.
		//  ----------------------------------------------------------------------------
		class Camera
		{
		public:
			//////////////////////////////////////////////////////////////////////////
			//		CONSTRUCTORS
			//////////////////////////////////////////////////////////////////////////

			/// A camera for a `width` x `height` image with an optional vertical field of view
			/// (default 48 deg). The initial view faces +x with +y right and -z up, as in `lookAt`.
			explicit Camera(int width, int height, degrees<> fieldOfView = 48.0_deg)
			    : m_width(width)
			    , m_height(height)
			{
				setFieldOfView(fieldOfView);
			}

			//////////////////////////////////////////////////////////////////////////
			//		SETUP
			//////////////////////////////////////////////////////////////////////////

			/// Place the camera at `eye` looking at `target`, deriving the right/up/forward basis. `worldUp`
			/// disambiguates roll (default -z, i.e. world up in the aerospace down-is-+z convention).
			/// If up gives no roll, use -z away from vertical and signed x near vertical.
			/// Looking straight down or up then keeps +y to the right. A zero sightline is invalid.
			Camera& lookAt(const CartesianTuple& eye, const CartesianTuple& target,
			               const Vector3<dimensionless<>>& worldUp = Vector3<dimensionless<>>(0.0, 0.0, -1.0))
			{
				const auto forward = (target - eye).normalized();
				if (forward.isNull() || !std::isfinite(forward.magnitudeSquared().raw()))
					throw std::invalid_argument("Camera needs a finite, nonzero sightline");

				auto right = forward.cross(worldUp.normalized());
				if (right.magnitude().raw() <= 8 * std::numeric_limits<double>::epsilon())
				{
					// A parallel up vector has no component in the image plane.
					const double z = forward.z().raw();
					using Axis     = Vector3<dimensionless<>>;
					right = forward.cross(std::abs(z) > 0.9 ? Axis(std::copysign(1., z), 0., 0.) : Axis(0., 0., -1.));
				}
				m_eye     = eye;
				m_forward = forward;
				m_right   = right.normalized();
				m_up      = m_right.cross(m_forward);
				return *this;
			}

			/// Set the field of view; the focal length (pixels) is derived as the image half-height over the
			/// tangent of the half-angle.
			Camera& setFieldOfView(degrees<> fieldOfView)
			{
				m_focal = (m_height / 2.0) * 1.0_px / tan(fieldOfView / 2.0);
				return *this;
			}

			/// Move the eye without changing where the camera points is not offered: re-aim with `lookAt`, which
			/// keeps the eye and basis consistent.
			[[nodiscard]] const CartesianTuple& eye() const { return m_eye; }
			[[nodiscard]] int                   width() const { return m_width; }
			[[nodiscard]] int                   height() const { return m_height; }

			//////////////////////////////////////////////////////////////////////////
			//		PROJECTION
			//////////////////////////////////////////////////////////////////////////

			/// Project a world point, preserving off-image addresses. A point at or behind
			/// the eye or outside the integer range returns Pixel{-1, -1}.
			[[nodiscard]] Pixel project(const CartesianTuple& world) const
			{
				const auto p = projective(world);
				if (!(p.depth > 0))
					return {-1, -1};
				return pixel(p);
			}

			/// Clip a segment before dividing by depth. Only positive depths are visible.
			/// An edge through the eye projects to the single visible direction.
			[[nodiscard]] std::optional<std::pair<Pixel, Pixel>> project(const CartesianTuple& first, const CartesianTuple& last) const
			{
				auto a = projective(first), b = projective(last);
				if (m_width <= 0 || m_height <= 0 || !(a.depth > 0 || b.depth > 0))
					return {};

				// Signed distances to each side of the viewing pyramid are linear
				// along the segment. Keep the endpoint inside each half-space.
				auto clip = [&](double u, double v)
				{
					if (!std::isfinite(u) || !std::isfinite(v) || (u < 0 && v < 0))
						return false;
					if (u < 0 || v < 0)
					{
						// At the lens plane the depth numerator cancels exactly.
						const auto atPlane = [=](double x, double y)
						{
							return (u * y - v * x) / (u - v);
						};
						const Projection crossing{atPlane(a.row, b.row), atPlane(a.column, b.column), atPlane(a.depth, b.depth)};
						(u < 0 ? a : b) = crossing;
					}
					return true;
				};
				// The first and last pixels each extend half a pixel beyond their centres.
				if (!clip(a.depth, b.depth) || !clip(a.row + 0.5 * a.depth, b.row + 0.5 * b.depth) ||
				    !clip((m_height - 0.5) * a.depth - a.row, (m_height - 0.5) * b.depth - b.row) ||
				    !clip(a.column + 0.5 * a.depth, b.column + 0.5 * b.depth) ||
				    !clip((m_width - 0.5) * a.depth - a.column, (m_width - 0.5) * b.depth - b.column) || !(a.depth > 0 || b.depth > 0))
					return {};
				const auto address = [&](const Projection& p)
				{
					const auto sample = pixel(p);
					return Pixel{std::clamp(sample.row, 0, m_height - 1), std::clamp(sample.column, 0, m_width - 1)};
				};
				return std::pair{address(a.depth > 0 ? a : b), address(b.depth > 0 ? b : a)};
			}

			/// A nonnegative pixel address. Check width and height separately for image membership.
			[[nodiscard]] static bool sees(Pixel p)
			{
				return p.row >= 0 && p.column >= 0;
			}

		private:
			struct Projection
			{
				double row, column, depth;
			};

			// Homogeneous pixel coordinates. The common denominator is forward depth.
			[[nodiscard]] Projection projective(const CartesianTuple& world) const
			{
				const auto   relative = world - m_eye;
				const double depth    = relative.dot(m_forward).raw();
				return {m_height / 2.0 * depth - relative.dot(m_up).raw() * m_focal.raw(),
				        m_width / 2.0 * depth + relative.dot(m_right).raw() * m_focal.raw(),
				        depth};
			}

			[[nodiscard]] static Pixel pixel(Projection p)
			{
				const double   row = std::round(p.row / p.depth), column = std::round(p.column / p.depth);
				constexpr auto fits = [](double x)
				{
					return x >= std::numeric_limits<int>::lowest() && x <= (std::numeric_limits<int>::max)();
				};
				if (!(fits(row) && fits(column)))
					return {-1, -1};
				return {static_cast<int>(row), static_cast<int>(column)};
			}

			int                      m_width{0};
			int                      m_height{0};
			CartesianTuple           m_eye{0.0_m, 0.0_m, 0.0_m};
			Vector3<dimensionless<>> m_forward{1.0, 0.0, 0.0};
			Vector3<dimensionless<>> m_right{0.0, 1.0, 0.0};
			Vector3<dimensionless<>> m_up{0.0, 0.0, -1.0};
			raster::pixels<>         m_focal{1.0};
		};
	}    // namespace topography
}    // namespace coordinates

#endif    // camera_h
