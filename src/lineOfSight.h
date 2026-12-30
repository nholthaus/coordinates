#pragma once

//--------------------------------------------------------------------------------------------------
//
//  LineOfSight: Ellipsoid + Terrain line-of-sight utilities (DTED/topography-backed)
//
//  Design goals:
//  - No hard-coded point types in the public API (use templates + requires).
//  - Do not accept AGL as input; derive it when/if needed.
//  - Terrain LOS and viewsheds are ray/intersection based (no range-bin resolution).
//  - Viewshed overlays can be written as binary PPM (P6) using algorithm::topography
//    hillshade as the grayscale base, with a green/red tint for visible/blocked.
//
//--------------------------------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "algorithm.h"
#include "coordinates_fwd.h"
#include "dted.h"
#include "positionAER.h"
#include "positionECEF.h"
#include "positionGeodetic.h"
#include "ray.h"
#include "topography.h"

inline namespace coordinates
{
	namespace terrainDetail
	{
		// The marcher consumes ECEF components directly. A local or inertial direction needs
		// its own transformation first, even when its origin can convert to the target datum.
		template<class Frame, class Datum>
		concept WorldRay = std::same_as<Frame, ECEFFrame<typename Frame::datum_type>> &&
		                   std::same_as<ecef_horizontal_datum_t<typename Frame::datum_type>, ecef_horizontal_datum_t<Datum>>;

		/**
		 * @brief Resolve an ECEF direction into the observer's local azimuth and elevation.
		 *
		 * Rotates the direction into the observer's ENU frame and takes azimuth = atan2(east, north)
		 * (0=North, 90=East) and elevation = atan2(up, hypot(east, north)) (0=level, +90=up).
		 *
		 * @param[in] directionECEF the direction in ECEF meters (magnitude irrelevant).
		 * @return the (azimuth, elevation) look-angle at the observer.
		 */
		template<class T, class Datum>
		[[nodiscard]] std::pair<degrees<T>, degrees<T>> lookAngles(const PositionGeodetic<Datum>& observer,
		                                                        const CartesianTuple& directionECEF)
		{
			const T dx = std::get<0>(directionECEF).value();
			const T dy = std::get<1>(directionECEF).value();
			const T dz = std::get<2>(directionECEF).value();

			const radians<T> lat = observer.latitude().template to<radians<T>>();
			const radians<T> lon = observer.longitude().template to<radians<T>>();

			const T sLat = sin(lat).value(), cLat = cos(lat).value();
			const T sLon = sin(lon).value(), cLon = cos(lon).value();

			const T east  = (-sLon) * dx + (cLon) *dy;
			const T north = (-sLat * cLon) * dx + (-sLat * sLon) * dy + (cLat) *dz;
			const T up    = (cLat * cLon) * dx + (cLat * sLon) * dy + (sLat) *dz;

			const degrees<T> azimuth   = radians<T>(std::atan2(east, north));
			const degrees<T> elevation = radians<T>(std::atan2(up, std::hypot(east, north)));
			return {azimuth, elevation};
		}
	}

	/// Effective radius divided by the datum's semimajor axis, for a single point-to-point profile.
	using EarthRadiusFactor = units::kind<"earth_radius_factor", units::dimensionless<>>;

	/// A sampled ray in local geodetic angles. An empty range means no hit through the search limit.
	struct TerrainMaskSample
	{
		angles::Azimuth azimuth;
		angles::Elevation elevation;
		TerrainResult<std::optional<ranges::Euclidean>> range;
	};

	/// First decisive test along a sightline. A missing terrain sample is a TerrainError.
	enum class Visibility { Clear, OutsideFieldOfView, BlockedByEllipsoid, BlockedByTerrain };

	/// A terrain obstruction is the first sampled crossing after refinement. Its slant range is
	/// the ECEF chord, available when both endpoint heights can be expressed on the ellipsoid.
	template<class Datum>
	struct Sightline
	{
		Visibility status;
		std::optional<PositionGeodetic<Datum>> obstruction{};
		std::optional<ranges::Euclidean>       slantRange{};
	};

	/**
	 * @brief Options controlling terrain LOS and viewshed generation.
	 */
	struct LineOfSightOptions
	{
		meters<double> maxRange = meters{200000.0};

		/// Initial step used to bracket a terrain intersection along the ray.
		meters<double> initialBracketStep = meters{100.0};

		/// Growth factor for bracketing steps (must be > 1).
		double bracketGrowth = 1.35;

		/// Number of binary-refinement iterations once a bracket is found.
		std::size_t refineIterations = 24;

		/// Maximum participants including the caller. Zero uses hardware concurrency.
		std::size_t threadCount = 0;

		/// Apply ellipsoid blocking as an early-out before any terrain work.
		bool useEarthCurvature = true;

		/// When true, do the cheap ellipsoid test first.
		bool preferFastEarlyOut = true;

		/// Tint strength for overlay images (0..1). Typical: 0.35
		double overlayTint = 0.35;
	};

	/**
	 * @brief Stateful LOS engine supporting ellipsoid and terrain (DTED/topography) LOS and viewsheds.
	 *
	 * @tparam Datum Datum type for geodesy (e.g., datums::WGS84_G1674)
	 * @tparam TopographyModel Topography provider (defaults to topography::DTED)
	 * @tparam T Numeric type (defaults to double)
	 */
	template<class Datum, class TopographyModel = topography::DTED, typename T = double>
	class LineOfSight
	{
		static constexpr bool selected = requires(const TopographyModel& model, angles::Latitude lat, angles::Longitude lon)
		{
			requires is_terrain_sample<decltype(model.elevation(lat, lon))>;
		};

		using Vertical = typename Datum::vertical_datum;
		using GroundReference = typename decltype([] {
			if constexpr (selected)
				return std::type_identity<typename TopographyModel::elevation_type::vertical_reference>{};
			else if constexpr (requires { typename TopographyModel::reference_geoid; })
			{
				using Geoid = typename TopographyModel::reference_geoid;
				return std::type_identity<std::conditional_t<std::same_as<Geoid, geoids::NULL_GEOID>, Vertical, Geoid>>{};
			}
			else
				return std::type_identity<Vertical>{};    // Legacy models provide heights in the observer's reference.
		}())::type;

	public:
		//----------------------------------
		//  TYPES
		//----------------------------------

		/**
		 * @brief Result of a terrain ray intersection.
		 */
		struct TerrainHit
		{
			PositionGeodetic<Datum> hit;          ///< Hit point in the observer's geodetic datum
			meters<T>               range;        ///< Surface distance to the hit point (not slant range)
			meters<T>               rayHeight;    ///< Ray height (MSL) at intersection
			meters<T>               ground;       ///< Terrain height (MSL) at intersection
		};

		//----------------------------------
		//  CTORS
		//----------------------------------

		/**
		 * @brief Construct a LOS engine with an observer position.
		 *
		 * @tparam Point Point type satisfying point traits and convertible to PositionGeodetic<Datum>
		 * @param[in] observer Observer position in its declared datum
		 * @param[in] options  Sampling and map options
		 */
		template<class Point>
		    requires(traits::is_point<Point> && traits::is_convertible_point<Point, PositionGeodetic<Datum>>)
		explicit LineOfSight(const Point& observer, const LineOfSightOptions& options = {})
		    requires (!selected)
		    : m_observerGeodetic(terrainDetail::valueOrThrow(position_(observer)))
		    , m_opt(options)
		{
		}

		/// Use a selected dataset. Convert ellipsoidal heights to the dataset's geoid for the march.
		template<class Point>
		    requires(selected && traits::is_point<Point> && traits::is_convertible_point<Point, PositionGeodetic<Datum>> &&
		             std::same_as<typename TopographyModel::elevation_type::height_type, heights::Orthometric> &&
		             std::same_as<typename TopographyModel::elevation_type::horizontal_datum, ecef_horizontal_datum_t<Datum>> &&
		             (is_ellipsoid<typename Datum::vertical_datum> ||
		              std::same_as<typename TopographyModel::elevation_type::vertical_reference, typename Datum::vertical_datum>))
		LineOfSight(const Point& observer, TopographyModel terrain, const LineOfSightOptions& options = {})
		    : m_observerGeodetic(terrainDetail::valueOrThrow(position_(observer)))
		    , m_opt(options)
		    , m_terrain(std::move(terrain))
		{
		}

		//----------------------------------
		//  CONFIG
		//----------------------------------

		/**
		 * @brief Set the observer position.
		 *
		 * @tparam Point Point type satisfying point traits and convertible to PositionGeodetic<Datum>
		 * @param[in] observer Observer position in its declared datum
		 */
		template<class Point>
		    requires(traits::is_point<Point> && traits::is_convertible_point<Point, PositionGeodetic<Datum>>)
		void setObserver(const Point& observer)
		{ m_observerGeodetic = terrainDetail::valueOrThrow(position_(observer)); }

		/**
		 * @brief Set options controlling LOS and map generation.
		 * @param[in] options New options
		 */
		void setOptions(const LineOfSightOptions& options) { m_opt = options; }

		/**
		 * @brief Get current options.
		 * @return Options (copy)
		 */
		[[nodiscard]] LineOfSightOptions options() const { return m_opt; }

		/**
		 * @brief Observer position (geodetic).
		 */
		[[nodiscard]] const PositionGeodetic<Datum>& observer() const noexcept { return m_observerGeodetic; }

		/**
		 * @brief Observer height above ground level (derived) at the observer location.
		 * @details Subtract ground in the source's reference. Matching heights need no geoid table.
		 */
		[[nodiscard]] meters<T> observerAGL() const
		{
			const auto ground = terrainDetail::valueOrThrow(observerGround_());
			return terrainDetail::valueOrThrow(terrainHeight_(m_observerGeodetic)) - ground;
		}

		//----------------------------------
		//  FLAVOR 1: ELLIPSOID LOS
		//----------------------------------

		/**
		 * @brief Ellipsoid-only line-of-sight between two points (ignores terrain).
		 *
		 * @tparam Point Point type satisfying point traits
		 * @param[in] target point from the observer to check line of sight to.
		 * @return True if unobstructed by the ellipsoid; false if blocked.
		 */
		template<class Point>
		    requires(traits::is_point<Point> && traits::is_convertible_point<PositionGeodetic<Datum>, Point>)
		[[nodiscard]] bool lineOfSightEllipsoid(const Point& target) const
		{
			if constexpr (!terrainDetail::hasCorrection<Vertical>)
				throw TerrainException(TerrainError::ConversionUnavailable);
			else
				return coordinates::isLineOfSight(PositionECEF<Datum>(m_observerGeodetic), PositionECEF<Datum>(target));
		}

		//----------------------------------
		//  FLAVOR 2: TERRAIN LOS (RAY/INTERSECTION)
		//----------------------------------

		/**
		 * @brief Terrain-aware line-of-sight from observer to target.
		 *
		 * Samples the ray up to the target or the configured range, whichever comes first.
		 * A narrow obstruction between samples can be missed.
		 *
		 * The target's altitude uses its declared datum.
		 *
		 * @tparam Point Target point type convertible to PositionGeodetic<Datum>
		 * @param[in] target Target position
		 * @return True if visible considering terrain; false if blocked.
		 */
		template<class Point>
		    requires(traits::is_point<Point> && traits::is_convertible_point<Point, PositionGeodetic<Datum>>)
		[[nodiscard]] bool lineOfSightTerrain(const Point& target) const
		{ return terrainDetail::valueOrThrow(tryLineOfSightTerrain(target)); }

		/// A successful result contains the visibility decision. Missing samples leave it unresolved.
		template<class Point>
		    requires(traits::is_point<Point> && traits::is_convertible_point<Point, PositionGeodetic<Datum>>)
		[[nodiscard]] TerrainResult<bool> tryLineOfSightTerrain(const Point& target) const
		{
			const auto result = trace_(target, nullptr);
			if (!result)
				return std::unexpected(result.error());
			return *result == Visibility::Clear;
		}

		/// Explain a sightline without repeating the terrain search.
		template<class Point>
		    requires(traits::is_point<Point> && traits::is_convertible_point<Point, PositionGeodetic<Datum>>)
		[[nodiscard]] TerrainResult<Sightline<Datum>> visibility(const Point& target) const
		{ return visibility(target, EarthRadiusFactor{1}); }

		/// Approximate constant refraction on this profile only. Unity selects the geometric query.
		/// The reported range is still the physical ECEF chord to the obstruction.
		template<class Point>
		    requires(traits::is_point<Point> && traits::is_convertible_point<Point, PositionGeodetic<Datum>>)
		[[nodiscard]] TerrainResult<Sightline<Datum>> visibility(const Point& target, std::same_as<EarthRadiusFactor> auto factor) const
		{
			if (!(factor.raw() > 0 && std::isfinite(factor.raw())))
				throw std::invalid_argument("Effective Earth radius factor must be finite and positive");
			if (factor.raw() != 1 && !m_opt.useEarthCurvature)
				throw std::invalid_argument("Refraction requires Earth curvature");

			Sightline<Datum> result{};
			const auto status = trace_(target, &result, factor);
			if (!status)
				return std::unexpected(status.error());
			result.status = *status;
			return result;
		}

	private:
		template<class Point>
		[[nodiscard]] TerrainResult<Visibility> trace_(const Point& target, Sightline<Datum>* details,
		                                               EarthRadiusFactor factor = EarthRadiusFactor{1}) const
		{
			const auto converted = position_(target);
			if (!converted)
				return std::unexpected(converted.error());
			const auto& tgt = *converted;

			// The physical ECEF chord is only a valid limb test for an unrefracted sightline.
			const bool refracted = factor.raw() != 1;
			if (!refracted && m_opt.useEarthCurvature && m_opt.preferFastEarlyOut)
			{
				if constexpr (!terrainDetail::hasCorrection<Vertical>)
					return std::unexpected(TerrainError::ConversionUnavailable);
				else if (!lineOfSightEllipsoid(tgt))
					return Visibility::BlockedByEllipsoid;
			}

			const auto path = coordinates::geodesicInverse(m_observerGeodetic, tgt);
			const auto r    = path.distance().template to<meters<T>>();
			// A vertical sightline has no intervening surface track to sample.
			if (r <= meters<T>{0})
				return Visibility::Clear;

			// Aim through the target using the very same height model as the terrain samples.
			// A chord elevation from ECEF would include curvature even in flat mode.
			using Ellipsoid = typename Datum::reference_ellipsoid;
			const auto observer = refracted ? terrainHeight_<Ellipsoid>(m_observerGeodetic) : terrainHeight_(m_observerGeodetic);
			const auto destination = refracted ? terrainHeight_<Ellipsoid>(tgt) : terrainHeight_(tgt);
			if (!observer || !destination)
				return std::unexpected(observer ? destination.error() : observer.error());
			const auto rise = curvatureRise_(r, factor);
			bool blockedByLimb = false;
			if (refracted)
			{
				// The parabolic profile crosses the limb when the endpoint horizons do not meet:
				// D > sqrt(2 k a h0) + sqrt(2 k a h1). Test this independently of sample spacing.
				const auto h0 = observer->raw(), h1 = destination->raw();
				if (!std::isfinite(h0) || !std::isfinite(h1))
					return std::unexpected(TerrainError::InvalidLocation);
				blockedByLimb = h0 < 0 || h1 < 0 || rise.raw() > h0 + h1 + 2 * std::sqrt(h0 * h1);
				if (blockedByLimb && m_opt.preferFastEarlyOut)
					return Visibility::BlockedByEllipsoid;
			}

			const auto azi   = path.initialBearing().template to<degrees<T>>();
			const auto dh    = *destination - *observer;
			const T    slope = (dh - rise).value() / r.value();
			const auto result = terrainAlongPath_(azi, slope, r, *observer, &tgt, factor);
			if (!result)
				return std::unexpected(result.error());
			const auto& hit = *result;
			// Allow 25 cm for refinement of a target sitting on the ground.
			if (hit && hit->range.value() < r.value() - static_cast<T>(0.25))
			{
				if (details)
				{
					details->obstruction = hit->hit;
					if constexpr (terrainDetail::hasCorrection<Vertical>)
						details->slantRange = m_observerGeodetic.slantRangeTo(hit->hit);
				}
				return Visibility::BlockedByTerrain;
			}
			if (blockedByLimb)
				return Visibility::BlockedByEllipsoid;
			if (r > m_opt.maxRange)
				return std::unexpected(TerrainError::RangeLimit);
			return Visibility::Clear;
		}

	public:
		//----------------------------------
		//  FLAVOR 3: TERRAIN INTERSECTION (RAY CAST)
		//----------------------------------

		/**
		 * @brief Intersect an infinite ray with the terrain, returning the first hit.
		 *
		 * The ray is specified by local azimuth/elevation at the observer.
		 * Azimuth convention: atan2(E, N) with 0=North, 90=East.
		 * Elevation is above the local horizon (0=level, +90=straight up).
		 *
		 * The returned range is the along-surface distance used in geodesicDirect.
		 *
		 * @param[in] azimuth   Azimuth (0=North, 90=East)
		 * @param[in] elevation Elevation above local horizon
		 * @return Hit record if found; std::nullopt otherwise.
		 */
		[[nodiscard]] std::optional<TerrainHit> terrainIntersection(const degrees<T> azimuth, const degrees<T> elevation) const
		{ return terrainIntersection(azimuth, elevation, m_opt.maxRange); }

		/**
		 * @brief Intersect an infinite ray with the terrain up to a caller-specified maximum range.
		 *
		 * Sampling stops at the first applicable limit, including an ellipsoid intersection.
		 *
		 * @param[in] azimuth   Azimuth (0=North, 90=East)
		 * @param[in] elevation Elevation above local horizon
		 * @param[in] maxRange  Inclusive surface distance limit, also bounded by the configured maximum
		 * @return Hit record if found; std::nullopt otherwise.
		 */
		[[nodiscard]] std::optional<TerrainHit> terrainIntersection(const degrees<T> azimuth, const degrees<T> elevation, const meters<T> maxRange) const
		{ return terrainDetail::valueOrThrow(tryTerrainIntersection(azimuth, elevation, maxRange)); }

		/// Distinguish a hit, a completed search with no hit, and an incomplete search.
		[[nodiscard]] TerrainResult<std::optional<TerrainHit>> tryTerrainIntersection(degrees<T> azimuth, degrees<T> elevation) const
		{ return tryTerrainIntersection(azimuth, elevation, m_opt.maxRange); }

		[[nodiscard]] TerrainResult<std::optional<TerrainHit>> tryTerrainIntersection(degrees<T> azimuth, degrees<T> elevation, meters<T> maxRange) const
		{
			std::optional<meters<T>> cap;
			if (m_opt.useEarthCurvature)
			{
				if constexpr (!terrainDetail::hasCorrection<Vertical>)
					return std::unexpected(TerrainError::ConversionUnavailable);
				else
					cap = ellipsoidCapRange_(azimuth, elevation);
			}
			const auto observer = terrainHeight_(m_observerGeodetic);
			if (!observer)
				return std::unexpected(observer.error());
			return terrainAlongPath_(azimuth, tan(elevation), cap ? min(maxRange, *cap) : maxRange, *observer);
		}

		/**
		 * @brief Intersect a geometric ray with the terrain, returning the first hit.
		 *
		 * A ray carries BOTH its origin and its direction, so it is a complete query: the march starts at the
		 * ray's OWN origin (not this engine's observer) and proceeds along its direction. The origin's geodetic
		 * position becomes the marcher's observer for this call, so the result is always consistent with the ray
		 * regardless of how this engine was constructed. Build the ray from a sensor `Pose` (`Ray::fromPose`) or
		 * an az/el look-angle at a site (`Ray::fromAzimuthElevation`).
		 *
		 * @tparam RayFrame the ECEF frame of this engine's horizontal datum.
		 * @param[in] ray the geometric ray to march, origin and direction both honored.
		 * @return Hit record if found; std::nullopt otherwise.
		 */
		template<terrainDetail::WorldRay<Datum> RayFrame>
		[[nodiscard]] std::optional<TerrainHit> terrainIntersection(const Ray<RayFrame>& ray) const
		{ return terrainDetail::valueOrThrow(tryTerrainIntersection(ray)); }

		template<terrainDetail::WorldRay<Datum> RayFrame>
		[[nodiscard]] TerrainResult<std::optional<TerrainHit>> tryTerrainIntersection(const Ray<RayFrame>& ray) const
		{
			auto atOrigin = *this;
			const auto origin = position_(PositionECEF<Datum>(ray.origin()));
			if (!origin)
				return std::unexpected(origin.error());
			atOrigin.m_observerGeodetic = *origin;
			const auto [azimuth, elevation] = terrainDetail::lookAngles<T>(atOrigin.observer(), ray.direction().vector());
			return atOrigin.tryTerrainIntersection(azimuth, elevation);
		}    //----------------------------------
		//  VIEWSHED OVERLAY IMAGE
		//----------------------------------

		/**
		 * @brief Save a tile-sized viewshed overlay image.
		 *
		 * Produces a binary PPM (P6) where the base grayscale is algorithm::topography::hillshade(tile, resolution)
		 * and each pixel is tinted:
		 *  - greenish if that ground pixel is visible from the observer
		 *  - reddish if blocked
		 *  - grayscale if the elevation or visibility decision is unavailable
		 *
		 * This uses a single terrain-intersection test per pixel (no range-bin stepping).
		 *
		 * @param[in] tile       Tile to render
		 * @param[in] resolution Pixel angular resolution (use tile->metadata().latitudeResolution() for native)
		 * @param[in] filename   Output filename (.ppm recommended)
		 */
		void saveViewshedOverlayPPM(const AbstractTile* tile, degrees<> resolution, const std::string& filename) const
		{
			if (tile == nullptr)
				throw std::invalid_argument("LineOfSight::saveViewshedOverlayPPM: tile is null");
			if (resolution == 0_deg)
				resolution = tile->metadata().latitudeResolution();
			if (!(m_opt.overlayTint >= 0.0 && m_opt.overlayTint <= 1.0))
				throw std::invalid_argument("LineOfSight::saveViewshedOverlayPPM: overlayTint must be in [0,1]");

			const auto shade = coordinates::topography::hillshade(tile, resolution);
			if (shade.empty() || shade.front().empty())
				throw std::runtime_error("LineOfSight::saveViewshedOverlayPPM: hillshade returned empty image");

			const std::size_t height = shade.size();
			const std::size_t width  = shade.front().size();

			// Precompute per-row latitude; lon changes per column.
			const auto latNE = tile->metadata().northeastLatitude();
			const auto lonSW = tile->metadata().southwestLongitude();

			std::vector<std::uint8_t> rgb;
			rgb.resize(width * height * 3);

			auto rowTask = [this, resolution, width, latNE, lonSW, &shade, &rgb](std::size_t row)
			{
				const degrees<> lat = latNE - resolution * static_cast<int>(row);
				for (std::size_t col = 0; col < width; ++col)
				{
					const degrees<> lon = lonSW + resolution * static_cast<int>(col);
					auto gnd = groundAt_(lat, lon);
					if (gnd)
						gnd = terrainDetail::convertHeight<GroundReference, Vertical>(lat, lon, *gnd);
					const auto visible = gnd ? tryLineOfSightTerrain(PositionGeodetic<Datum>(lat, lon, *gnd))
					                         : TerrainResult<bool>(std::unexpected(gnd.error()));

					const std::uint8_t gray = shade[row][col];

					// Apply tint without destroying terrain contrast.
					const double t = m_opt.overlayTint;
					std::uint8_t r = gray;
					std::uint8_t g = gray;
					std::uint8_t b = gray;

					// Leave incomplete paths in the original grayscale.
					if (visible && *visible)
					{
						// greenish: lift green, slightly suppress red
						g = static_cast<std::uint8_t>(std::clamp(gray + t * (255.0 - gray), 0.0, 255.0));
						r = static_cast<std::uint8_t>(std::clamp(gray * (1.0 - 0.5 * t), 0.0, 255.0));
					}
					else if (visible)
					{
						// reddish: lift red, slightly suppress green
						r = static_cast<std::uint8_t>(std::clamp(gray + t * (255.0 - gray), 0.0, 255.0));
						g = static_cast<std::uint8_t>(std::clamp(gray * (1.0 - 0.5 * t), 0.0, 255.0));
					}

					const std::size_t idx = (row * width + col) * 3;
					rgb[idx + 0]          = r;
					rgb[idx + 1]          = g;
					rgb[idx + 2]          = b;
				}
			};

			// Visibility work varies by row. Distribute chunks dynamically.
			algorithmDetail::parallelRows(height, rowTask, 1, m_opt.threadCount);

			// Mark the observer location for visual sanity: solid blue crosshair.
			{
				const auto obsLat = m_observerGeodetic.latitude().template to<degrees<>>();
				const auto obsLon = m_observerGeodetic.longitude().template to<degrees<>>();

				// Compute nearest pixel index in the rendered grid.
				const auto dRow = static_cast<long long>(std::llround(((latNE - obsLat) / resolution).template to<double>()));
				const auto dCol = static_cast<long long>(std::llround(((obsLon - lonSW) / resolution).template to<double>()));

				const auto clampLL = [](long long v, long long lo, long long hi) -> long long
				{
					return (v < lo) ? lo : (v > hi) ? hi : v;
				};

				const long long row0 = clampLL(dRow, 0, static_cast<long long>(height) - 1);
				const long long col0 = clampLL(dCol, 0, static_cast<long long>(width) - 1);

				// 5-pixel cross centered at (row0,col0)
				for (long long dr = 0; dr <= 0; ++dr)
				{
					const long long rr = row0 + dr;
					if (rr < 0 || rr >= static_cast<long long>(height))
						continue;

					const std::size_t idx = (static_cast<std::size_t>(rr) * width + static_cast<std::size_t>(col0)) * 3;
					rgb[idx + 0]          = 0;
					rgb[idx + 1]          = 0;
					rgb[idx + 2]          = 255;
				}
				for (long long dc = 0; dc <= 0; ++dc)
				{
					const long long cc = col0 + dc;
					if (cc < 0 || cc >= static_cast<long long>(width))
						continue;

					const std::size_t idx = (static_cast<std::size_t>(row0) * width + static_cast<std::size_t>(cc)) * 3;
					rgb[idx + 0]          = 0;
					rgb[idx + 1]          = 0;
					rgb[idx + 2]          = 255;
				}
			}

			writePPM_(filename, width, height, rgb);
		}

	private:
		PositionGeodetic<Datum> m_observerGeodetic;
		LineOfSightOptions      m_opt;

		// Static topographies need no instance. A selected dataset follows the observer and all rays.
		struct StaticModel {};
#if __has_cpp_attribute(msvc::no_unique_address)
		[[msvc::no_unique_address]]
#else
		[[no_unique_address]]
#endif
		std::conditional_t<selected, TopographyModel, StaticModel> m_terrain;

		[[nodiscard]] TerrainResult<meters<T>> observerGround_() const
		{
			return groundAt_(m_observerGeodetic.latitude().template to<degrees<T>>(),
			                 m_observerGeodetic.longitude().template to<degrees<T>>());
		}

		[[nodiscard]] TerrainResult<meters<T>> groundAt_(degrees<T> lat, degrees<T> lon) const
		{
			if constexpr (selected)
			{
				const auto sample = m_terrain.elevation(lat, lon);
				if (!sample)
					return std::unexpected(sample.error());
				return groundMeters(sample->height);
			}
			else
			{
				try
				{
					const auto height = groundMeters(TopographyModel::orthometricHeight(lat, lon));
					if (!std::isfinite(height.value()))
						return std::unexpected(TerrainError::ReadFailure);
					return height;
				}
				catch (const TerrainException& error)
				{
					return std::unexpected(error.error());
				}
			}
		}

		/**
		 * @brief Normalize a topography model's ground height to plain meters.
		 *
		 * A conforming `TopographyModel::orthometricHeight` may return either a height KIND (e.g.
		 * `heights::Orthometric`, which the production DTED model returns) or a plain length quantity (as a
		 * lightweight test/synthetic model may). A kind unwraps via `to<meters>`; a plain quantity is already a
		 * length. This yields `meters<T>` from either so the marcher stays model-agnostic.
		 *
		 * @param[in] groundHeight the ground height as returned by the topography model.
		 * @return the ground height as plain meters.
		 */
		template<class Height>
		[[nodiscard]] static meters<T> groundMeters(const Height& groundHeight)
		{
			if constexpr (units::traits::is_kind_v<Height>)
				return groundHeight.template to<units::length::meters<>>();
			else
				return units::length::meters<T>(groundHeight);
		}

		//----------------------------------
		//  INTERNAL HELPERS
		//----------------------------------

		/// A matching geodetic reference needs no correction table. Other frames use the point graph.
		template<class Point>
		[[nodiscard]] static TerrainResult<PositionGeodetic<Datum>> position_(const Point& point)
		{
			using SourceFrame = typename traits::point_traits<Point>::reference_frame;
			using SourceDatum = typename traits::frame_traits<SourceFrame>::datum_type;
			if constexpr (std::same_as<SourceFrame, coordinateFrames::Geodetic3DFrame<Datum>>)
				return PositionGeodetic<Datum>(point);
			else if constexpr (!terrainDetail::hasCorrection<Vertical>)
				return std::unexpected(TerrainError::ConversionUnavailable);
			else if constexpr (traits::is_datum<SourceDatum>)
			{
				if constexpr (!terrainDetail::hasCorrection<typename SourceDatum::vertical_datum>)
					return std::unexpected(TerrainError::ConversionUnavailable);
				else
					return PositionGeodetic<Datum>(point);
			}
			else
				return PositionGeodetic<Datum>(point);
		}

		template<class Reference = GroundReference>
		[[nodiscard]] static TerrainResult<meters<T>> terrainHeight_(const PositionGeodetic<Datum>& point)
		{
			return terrainDetail::convertHeight<Vertical, Reference>(
			    point.latitude().template to<degrees<>>(), point.longitude().template to<degrees<>>(),
			    point.altitude().template to<meters<>>());
		}

		// Relative to the curved surface a level ray rises by s^2 / (2R).
		[[nodiscard]] meters<T> curvatureRise_(meters<T> range, EarthRadiusFactor factor) const
		{
			const meters<T> radius = traits::datum_traits<Datum>::reference_ellipsoid::a() * factor.raw();
			return m_opt.useEarthCurvature ? (range * range) / (2.0 * radius) : meters<T>{};
		}

		[[nodiscard]] std::tuple<meters<T>, meters<T>, meters<T>> directionENUTo_(const PositionGeodetic<Datum>& tgt) const
		{
			// Convert both to ECEF, then rotate delta into the observer's ENU frame.
			const PositionECEF<Datum> eObs(m_observerGeodetic);
			const PositionECEF<Datum> eTgt(tgt);

			const auto xo = std::get<0>(eObs.point());
			const auto yo = std::get<1>(eObs.point());
			const auto zo = std::get<2>(eObs.point());

			const auto xt = std::get<0>(eTgt.point());
			const auto yt = std::get<1>(eTgt.point());
			const auto zt = std::get<2>(eTgt.point());

			const auto dx = xt - xo;
			const auto dy = yt - yo;
			const auto dz = zt - zo;

			const radians<T> lat = m_observerGeodetic.latitude().template to<radians<T>>();
			const radians<T> lon = m_observerGeodetic.longitude().template to<radians<T>>();

			const auto sLat = sin(lat);
			const auto cLat = cos(lat);
			const auto sLon = sin(lon);
			const auto cLon = cos(lon);

			// Standard ECEF->ENU rotation (right-handed ENU).
			const auto east  = (-sLon) * dx + (cLon) *dy;
			const auto north = (-sLat * cLon) * dx + (-sLat * sLon) * dy + (cLat) *dz;
			const auto up    = (cLat * cLon) * dx + (cLat * sLon) * dy + (sLat) *dz;

			return {east, north, up};
		}


		/**
		 * @brief Compute the maximum along-surface range for an az/el ray before it hits the reference ellipsoid.
		 *
		 * We compute an ECEF ray from the observer in the specified local ENU direction, intersect it with the
		 * datum reference ellipsoid, convert the hit point back to geodetic, then compute surface distance to it.
		 *
		 * @param[in] azimuth   Azimuth (0=North, 90=East)
		 * @param[in] elevation Elevation above local horizon
		 * @return Surface range to ellipsoid hit, or std::nullopt if no hit occurs.
		 */
		[[nodiscard]] std::optional<meters<T>> ellipsoidCapRange_(const degrees<T> azimuth, const degrees<T> elevation) const
		{
			// Choose any arbitrary range (scale doesn't matter for ray direction)
			const meters<T> kRange{1};

			// Build an AER "point" at (az, el, range) from the observer origin.
			// (No manual radians conversion needed if your azimuth/elevation are already angle units.)
			const PositionAER<Datum> aer(azimuth, elevation, kRange, m_observerGeodetic);

			// Convert that AER offset into an ENU offset (still relative to the same origin)
			const PositionENU<Datum> enu(aer);

			// Convert observer and ENU-tip into ECEF
			const PositionECEF<Datum> eObs(m_observerGeodetic);
			PositionECEF<Datum>       eTip(enu);

			// Direction in ECEF is just (tip - origin)
			eTip -= eObs;

			// If intersectRay wants a tuple<meters, meters, meters>
			const auto dir   = eTip.point(); // (dx, dy, dz) in meters
			const auto isect = eObs.intersectRay(dir);

			if (!isect.hitEllipsoid())
				return std::nullopt;

			// Hit -> geodetic -> geodesic inverse as before
			const PositionECEF<Datum>     eHit(isect.ellipsoidECEF());
			const PositionGeodetic<Datum> gHit(eHit);
			const auto                    inv = coordinates::geodesicInverse(m_observerGeodetic, gHit);
			return inv.distance().template to<units::length::meters<T>>();
		}

		// March in surface distance until a sample is on or below the terrain. Then bisect
		// the same height function, keeping the last blocked sample as the upper bound.
		[[nodiscard]] TerrainResult<std::optional<TerrainHit>> terrainAlongPath_(
		    const degrees<T> azimuth, const T slope, meters<T> limit, meters<T> observer,
		    const PositionGeodetic<Datum>* target = nullptr, EarthRadiusFactor factor = EarthRadiusFactor{1}) const
		{
			if (limit > m_opt.maxRange)
				target = nullptr;
			limit = min(limit, m_opt.maxRange);
			if (!(limit > 0.0_m))
				return std::nullopt;

			// A short first step can cross into coverage even when the origin itself is missing.
			if (const auto ground = observerGround_(); !ground)
				return std::unexpected(ground.error());

			const auto growth   = std::max(1.0, m_opt.bracketGrowth);
			auto       step     = max(1.0_m, m_opt.initialBracketStep);

			meters<T>                 lower{};
			auto                      range = min(limit, step);
			std::optional<TerrainHit> hit;
			auto                      remaining = m_opt.refineIterations;
			for (;;)
			{
				// Use the exact endpoint on tile edges instead of round-tripping through a geodesic.
				auto point = target && range == limit ? *target : coordinates::geodesicDirect(m_observerGeodetic, azimuth, range).destination();
				const auto lat = point.latitude().template to<degrees<T>>();
				const auto lon = point.longitude().template to<degrees<T>>();
				const auto sample = groundAt_(lat, lon);
				if (!sample)
					return std::unexpected(sample.error());
				const auto ground = *sample;

				auto height = observer + range * slope + curvatureRise_(range, factor);
				if (factor.raw() != 1)
				{
					// Evaluate the geoid at each sample to express the ellipsoidal profile in the terrain reference.
					const auto local = terrainDetail::convertHeight<typename Datum::reference_ellipsoid, GroundReference>(lat, lon, height);
					if (!local)
						return std::unexpected(local.error());
					height = *local;
				}
				if (height <= ground)
				{
					hit = TerrainHit{point, range, height, ground};
				}
				else
					lower = range;

				if (hit)
				{
					if (remaining == 0)
						break;
					--remaining;
					range = lower + (hit->range - lower) * 0.5;
					if (range == lower || range == hit->range)
						break;
				}
				else
				{
					// Test the endpoint once, including when it precedes the first full step.
					if (range == limit)
						return std::nullopt;
					range = min(limit, range + step);
					if (!(range > lower))
						return std::nullopt;
					step = min(step * growth, 5000.0_m);
				}
			}
			// The marcher works in the source height reference. Convert only the final point back.
			const auto altitude = terrainDetail::convertHeight<GroundReference, Vertical>(
			    hit->hit.latitude().template to<degrees<>>(), hit->hit.longitude().template to<degrees<>>(), hit->rayHeight);
			if (!altitude)
				return std::unexpected(altitude.error());
			hit->hit.setAltitude(*altitude);
			return hit;
		}

		static void writePPM_(const std::string& filename, std::size_t width, std::size_t height, const std::vector<std::uint8_t>& rgb)
		{
			if (rgb.size() != width * height * 3)
				throw std::invalid_argument("LineOfSight::writePPM_: rgb size mismatch");

			std::ofstream out(filename, std::ios::binary);
			if (!out)
				throw std::runtime_error("LineOfSight::writePPM_: failed to open output file");

			out << "P6\n" << width << " " << height << "\n255\n";
			out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));

			if (!out)
				throw std::runtime_error("LineOfSight::writePPM_: failed while writing file");
		}
	};

	template<class Datum, is_terrain_source Source>
	LineOfSight(const PositionGeodetic<Datum>&, Terrain<Source>, const LineOfSightOptions& = {}) -> LineOfSight<Datum, Terrain<Source>>;

	//	----------------------------------------------------------------------------
	//	FUNCTION: terrainIntersection [free]
	//  ----------------------------------------------------------------------------
	///	@brief		The first terrain intersection of a ray -- the whole query in one argument.
	///	@details	A ray already carries its origin and direction, so a terrain hit needs nothing else: this
	///				marches the ray against the topography model from the ray's own origin. The topography model
	///				(and thus the reference geoid) is a template parameter defaulting to `DTED`; the tile is
	///				resolved by that model. Prefer this to constructing a `LineOfSight` by hand when all you have
	///				is a ray -- it minimizes the call to its single essential argument.
	///	@tparam		Datum	the returned hit datum. Defaults to `datums::WGS84_G1674` (ellipsoidal).
	///	@param[in]	ray	an ECEF ray on the horizontal datum of `Datum`.
	///	@return		the first terrain hit, or `std::nullopt` if the ray clears the terrain.
	//  ----------------------------------------------------------------------------
	template<class Datum = datums::WGS84_G1674, class TopographyModel = topography::DTED, terrainDetail::WorldRay<Datum> RayFrame>
	[[nodiscard]] auto terrainIntersection(const Ray<RayFrame>& ray)
	{
		const LineOfSight<Datum, TopographyModel> los{PositionECEF<Datum>(ray.origin())};
		return los.terrainIntersection(ray);
	}
}    // namespace coordinates
