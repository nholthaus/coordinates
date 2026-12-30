// SPDX-License-Identifier: MIT
#pragma once

#include <cmath>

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
	}    // namespace geodesicDetail
}    // namespace coordinates
