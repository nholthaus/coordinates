// SPDX-License-Identifier: MIT
#pragma once

#include <cmath>
#include <numbers>

inline namespace coordinates
{
	namespace geodesicDetail
	{
		struct InverseSolution
		{
			double distance, initial, final;
			bool   converged;
		};

		// Common numerical kernel for typed geodesics and runtime globe axes.
		// Latitudes and wrapped longitude difference in radians, lengths in metres.
		[[nodiscard]] inline InverseSolution vincentyInverse(double phi1, double phi2, double L, double a_m, double b_m, double f)
		{
			// Reduced latitudes
			const double U1 = std::atan((1.0 - f) * std::tan(phi1));
			const double U2 = std::atan((1.0 - f) * std::tan(phi2));

			const double sinU1 = std::sin(U1);
			const double cosU1 = std::cos(U1);
			const double sinU2 = std::sin(U2);
			const double cosU2 = std::cos(U2);

			// Iteration
			double lambda      = L;
			double lambda_prev = 0.0;

			double sinSigma   = 0.0;
			double cosSigma   = 0.0;
			double sigma      = 0.0;
			double sinAlpha   = 0.0;
			double cos2Alpha  = 0.0;
			double cos2SigmaM = 0.0;

			constexpr int    kMaxIters  = 200;
			constexpr double kLambdaEps = 1e-14;

			bool converged = false;

			for (int iter = 0; iter < kMaxIters; ++iter)
			{
				const double sinLambda = std::sin(lambda);
				const double cosLambda = std::cos(lambda);

				const double t1 = cosU2 * sinLambda;
				const double t2 = cosU1 * sinU2 - sinU1 * cosU2 * cosLambda;

				sinSigma = std::sqrt(t1 * t1 + t2 * t2);
				if (sinSigma == 0.0)
				{
					// coincident points
					return {0.0, 0.0, 0.0, true};
				}

				cosSigma = sinU1 * sinU2 + cosU1 * cosU2 * cosLambda;
				sigma    = std::atan2(sinSigma, cosSigma);

				sinAlpha  = (cosU1 * cosU2 * sinLambda) / sinSigma;
				cos2Alpha = 1.0 - sinAlpha * sinAlpha;

				if (cos2Alpha != 0.0)
				{
					cos2SigmaM = cosSigma - (2.0 * sinU1 * sinU2) / cos2Alpha;
				}
				else
				{
					cos2SigmaM = 0.0;    // equatorial line
				}

				const double C = (f / 16.0) * cos2Alpha * (4.0 + f * (4.0 - 3.0 * cos2Alpha));

				lambda_prev = lambda;
				lambda      = L + (1.0 - C) * f * sinAlpha * (sigma + C * sinSigma * (cos2SigmaM + C * cosSigma * (-1.0 + 2.0 * cos2SigmaM * cos2SigmaM)));

				if (std::abs(lambda - lambda_prev) < kLambdaEps)
				{
					converged = true;
					break;
				}
			}

			if (!converged)
				return {};

			// Vincenty correction terms (dimensionless series)
			const double u2 = cos2Alpha * ((a_m * a_m - b_m * b_m) / (b_m * b_m));
			const double A  = 1.0 + (u2 / 16384.0) * (4096.0 + u2 * (-768.0 + u2 * (320.0 - 175.0 * u2)));
			const double B  = (u2 / 1024.0) * (256.0 + u2 * (-128.0 + u2 * (74.0 - 47.0 * u2)));

			const double deltaSigma =
			        B * sinSigma *
			        (cos2SigmaM + (B / 4.0) * (cosSigma * (-1.0 + 2.0 * cos2SigmaM * cos2SigmaM) -
			                                   (B / 6.0) * cos2SigmaM * (-3.0 + 4.0 * sinSigma * sinSigma) * (-3.0 + 4.0 * cos2SigmaM * cos2SigmaM)));

			const double s = b_m * A * (sigma - deltaSigma);

			// Forward bearings (radians).
			const double sinLambda = std::sin(lambda);
			const double cosLambda = std::cos(lambda);

			const double azi1 = std::atan2(cosU2 * sinLambda, cosU1 * sinU2 - sinU1 * cosU2 * cosLambda);
			const double azi2 = std::atan2(cosU1 * sinLambda, -sinU1 * cosU2 + cosU1 * sinU2 * cosLambda);

			return {s, azi1, azi2, true};
		}

		// Karney, Algorithms for geodesics (2013), §§2 and 4, doi:10.1007/s00190-012-0578-z.
		// Integrate the smooth distance and longitude corrections I1 and I3 (eqs. 7–9)
		// together on the auxiliary sphere. 16-point Gauss-Legendre quadrature keeps
		// this infrequent path self-contained, including for standalone globe users.
		struct Integrals
		{
			double distance, longitude;
		};

		[[nodiscard]] inline Integrals integrateArc(double start, double arc, double k2, double f)
		{
			struct Node { double x, weight; };
			static constexpr Node nodes[] = {
			    {0.09501250983763744, 0.18945061045506850}, {0.28160355077925891, 0.18260341504492359},
			    {0.45801677765722739, 0.16915651939500254}, {0.61787624440264375, 0.14959598881657673},
			    {0.75540440835500303, 0.12462897125553387}, {0.86563120238783174, 0.09515851168249278},
			    {0.94457502307323258, 0.06225352393864789}, {0.98940093499164993, 0.02715245941175409}};
			const double half = arc * 0.5;
			const double mid  = start + half;
			double i1 = 0, i3 = 0;
			for (const auto& node : nodes)
			{
				const double left  = std::sin(mid - half * node.x);
				const double right = std::sin(mid + half * node.x);
				const double d1 = std::sqrt(1 + k2 * left * left);
				const double d2 = std::sqrt(1 + k2 * right * right);
				i1 += node.weight * (d1 + d2);
				i3 += node.weight * (1 / (1 + (1 - f) * d1) + 1 / (1 + (1 - f) * d2));
			}
			return {half * i1, half * (2 - f) * i3};
		}

		// Solve for the departure azimuth on the shortest branch. Reflect and
		// exchange endpoints so beta1 <= -abs(beta2) and longitude increases.
		// On this branch the arrival azimuth has a nonnegative north component.
		[[nodiscard]] inline InverseSolution antipodalInverse(double phi1, double phi2, double L, double b, double f)
		{
			constexpr double pi = std::numbers::pi;
			const bool swap = std::abs(phi1) < std::abs(phi2);
			const double first  = swap ? phi2 : phi1;
			const double second = swap ? phi1 : phi2;
			const double flip   = first < 0 ? 1 : -1;
			const double beta1  = std::atan((1 - f) * std::tan(flip * first));
			const double beta2  = std::atan((1 - f) * std::tan(flip * second));
			const double s1 = std::sin(beta1), c1 = std::cos(beta1);
			const double s2 = std::sin(beta2), c2 = std::cos(beta2);
			const double ep2 = f * (2 - f) / ((1 - f) * (1 - f));

			// cos²(beta2) - cos²(beta1). Use the smaller components near a pole or the equator.
			const double delta = std::abs(c1 < -s1 ? (c2 - c1) * (c2 + c1) : (s1 - s2) * (s1 + s2));
			const double gap = pi - std::abs(L);

			// Bisect the azimuth *offset from east*. Near the equator a tiny
			// offset may vanish if added to pi/2 before evaluating its sine.
			// Past the equatorial cut point take the branch through the nearer pole.
			double lo = s1 == 0 ? 0 : -pi / 2, hi = pi / 2;
			for (int step = 0; step < 128; ++step)
			{
				const double offset = gap == 0 ? pi / 2 : (lo + hi) * 0.5;
				const double sinAlpha0 = gap == 0 ? 0 : c1 * std::cos(offset);
				const double x1 = -c1 * std::sin(offset);
				const double x2 = std::sqrt(x1 * x1 + delta);
				const double cos2Alpha0 = x1 * x1 + s1 * s1;

				// (x, sin beta) is proportional to (cos sigma, sin sigma).
				// The cross product can cancel for almost opposite latitudes.
				const double cross = s2 * x1 < 0 ? delta * cos2Alpha0 / (-s1 * x2 - s2 * x1)
				                                 : std::abs(s2 * x1 - s1 * x2);
				const double arc = std::atan2(cross, x1 * x2 + s1 * s2);
				const auto integral = integrateArc(std::atan2(s1, x1), arc, ep2 * cos2Alpha0, f);
				const double omegaGap = std::atan2(sinAlpha0 * cross, -(x1 * x2 + sinAlpha0 * sinAlpha0 * s1 * s2));
				const double residual = gap - omegaGap - f * sinAlpha0 * integral.longitude;

				if (residual == 0 || offset == lo || offset == hi)
				{
					const double east  = std::copysign(sinAlpha0, L);
					const double north = swap ? -flip : flip;
					return {b * integral.distance, std::atan2(east, north * (swap ? x2 : x1)),
					        std::atan2(east, north * (swap ? x1 : x2)), true};
				}
				if (residual > 0)
					hi = offset;
				else
					lo = offset;
			}
			return {};
		}

		[[nodiscard]] inline InverseSolution inverse(double phi1, double phi2, double L, double a, double b, double f)
		{
			// Keep the ordinary route and the exact spherical case inexpensive.
			// Near the cut locus a small Vincenty update can still give a poor bearing.
			// The equatorial cut point is pi*f radians from the antipode. Include
			// a margin around it and limit the quadrature to terrestrial flattenings.
			if (std::abs(L) > std::numbers::pi - 4 * f && std::abs(phi1 + phi2) < 4 * f && f > 0 && f <= 0.02 &&
			    std::abs(phi1) < std::numbers::pi / 2 && std::abs(phi2) < std::numbers::pi / 2)
			{
				if (phi1 == 0 && phi2 == 0 && std::abs(L) <= std::numbers::pi * (1 - f))
				{
					const double east = std::copysign(std::numbers::pi / 2, L);
					return {a * std::abs(L), east, east, true};
				}
				return antipodalInverse(phi1, phi2, L, b, f);
			}
			return vincentyInverse(phi1, phi2, L, a, b, f);
		}
	}    // namespace geodesicDetail
}    // namespace coordinates
