// SPDX-License-Identifier: MIT
#ifndef coordinates_shoreline_h
#define coordinates_shoreline_h

#include "geography.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

inline namespace coordinates
{
	namespace shoreline_detail
	{
		// A record cannot borrow bytes from the following record, even with a malformed point count.
		class Record
		{
			std::span<const char> data;
			std::string           context;

		public:
			Record(std::span<const char> bytes, std::string location)
			    : data(bytes)
			    , context(std::move(location))
			{
			}
			[[nodiscard]] std::size_t remaining() const
			{
				return data.size();
			}
			void require(bool valid, const char* message) const
			{
				if (!valid)
					throw std::runtime_error(context + ": " + message);
			}
			std::span<const char> take(std::size_t n)
			{
				require(n <= remaining(), "truncated record");
				const auto result = data.first(n);
				data              = data.subspan(n);
				return result;
			}
			template<class T, std::endian order = std::endian::little>
			T read()
			{
				T x;
				std::memcpy(&x, take(sizeof(T)).data(), sizeof(T));
				if constexpr (order != std::endian::native)
					x = std::byteswap(x);
				return x;
			}
			std::int32_t big()
			{
				return read<std::int32_t, std::endian::big>();
			}
			double number()
			{
				return std::bit_cast<double>(read<std::uint64_t>());
			}
			std::string text(std::size_t count)
			{
				const auto  raw = take(count);
				std::string s(raw.begin(), raw.end());
				s.erase(std::find(s.begin(), s.end(), char{}), s.end());
				s.erase(s.find_last_not_of(' ') + 1);
				s.erase(0, s.find_first_not_of(' '));
				return s;
			}
			void append(GeographicPath& path, double lon, double lat) const
			{
				require(std::abs(lat) <= 90 && std::abs(lon) <= 180, "coordinate outside geographic bounds");
				path.points.emplace_back(units::angle::degrees<>(lat), units::angle::degrees<>(lon), units::length::meters<>(0.0));
			}
		};

		inline std::vector<char> bytes(const std::filesystem::path& file)
		{
			std::ifstream        stream(file, std::ios::binary | std::ios::ate);
			const std::streamoff n = stream.tellg();
			if (n <= 0 || !std::in_range<std::size_t>(n) || !std::in_range<std::streamsize>(n))
				throw std::runtime_error(file.string() + ": missing, empty or unreadable file");
			std::vector<char> result(static_cast<std::size_t>(n));
			if (!stream.seekg(0).read(result.data(), static_cast<std::streamsize>(n)))
				throw std::runtime_error(file.string() + ": read failed");
			return result;
		}

		inline std::filesystem::path sidecar(std::filesystem::path file, const char* lower, const char* upper)
		{
			file.replace_extension(lower);
			if (!std::filesystem::exists(file))
				file.replace_extension(upper);
			return file;
		}

		// Only accept known geographic WGS 84 definitions. Never infer a CRS from numeric ranges or a nested
		// GEOGCS within a projected CRS. Other definitions require reprojection before import.
		inline void verifyCrs(const std::filesystem::path& file, bool declared)
		{
			const auto prj = sidecar(file, ".prj", ".PRJ");
			if (!std::filesystem::exists(prj))
			{
				if (!declared)
					throw std::runtime_error(file.string() + ": missing .prj, supply WGS84_G1674{} for geographic WGS 84 input");
				return;
			}
			std::string wkt;
			for (char c : bytes(prj))
			{
				if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '_')
					continue;
				wkt += c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
			}
			std::string_view rest(wkt);
			auto             token = [&](std::string_view literal)
			{
				if (!rest.starts_with(literal))
					return false;
				rest.remove_prefix(literal.size());
				return true;
			};
			auto number = [&](double expected, double tolerance = 0.)
			{
				double actual{};
				const auto [end, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), actual);
				if (ec != std::errc{} || !(std::abs(actual - expected) <= tolerance))
					return false;
				rest.remove_prefix(static_cast<std::size_t>(end - rest.data()));
				return true;
			};
			const bool known = token("GEOGCS[") && (token(R"("GCSWGS1984")") || token(R"("WGS84")")) && token(",DATUM[") &&
			                   (token(R"("DWGS1984")") || token(R"("WGS1984")")) && token(R"(,SPHEROID["WGS1984",)") && number(6378137.) && token(",") &&
			                   number(298.257223563) && token(R"(]],PRIMEM["GREENWICH",)") && number(0.) && token(R"(],UNIT["DEGREE",)") &&
			                   number(0.017453292519943295, 1e-16) && token("]]") && rest.empty();
			if (!known)
				throw std::runtime_error(prj.string() + ": unsupported CRS definition, expected geographic WGS 84 in ESRI WKT");
		}
	}    // namespace shoreline_detail

	/// ESRI 2D PolyLine and Polygon records, including multipart geometry. DBF text remains in its source encoding.
	class Shapefile
	{
	public:
		explicit Shapefile(const std::filesystem::path& file)
		{
			load(file, false);
		}
		/// Explicit geographic longitude/latitude in degrees when the .prj is missing.
		Shapefile(const std::filesystem::path& file, WGS84_G1674)
		{
			load(file, true);
		}
		[[nodiscard]] const std::vector<GeographicPath>& paths() const
		{
			return m_paths;
		}
		using Attributes = std::map<std::string, std::string>;
		/// Zero-based feature index, shared by all parts of the record. Empty for a geometry-only dataset.
		[[nodiscard]] const Attributes& attributes(std::size_t feature) const
		{
			return m_attributes.at(feature);
		}

	private:
		std::vector<GeographicPath> m_paths;
		std::vector<Attributes>     m_attributes;

		void load(const std::filesystem::path& file, bool declared)
		{
			using namespace shoreline_detail;
			verifyCrs(file, declared);
			const auto data = bytes(file);
			Record     input(data, file.string());
			input.require(input.big() == 9994, "invalid Shapefile signature");
			input.take(20);
			input.require(2ll * input.big() == static_cast<std::int64_t>(data.size()), "incorrect file length");
			input.require(input.read<std::int32_t>() == 1000, "unexpected Shapefile version");
			const auto type = input.read<std::int32_t>();
			input.require(type == 3 || type == 5, "expected a 2D PolyLine or Polygon");
			input.take(64);
			while (input.remaining())
			{
				const auto id = input.big();
				input.require(id > 0 && static_cast<std::size_t>(id) == m_attributes.size() + 1, "unexpected record number");
				const auto words = input.big();
				input.require(words >= 2 && static_cast<std::size_t>(words) <= input.remaining() / 2, "invalid record length");
				Record     record(input.take(2 * static_cast<std::size_t>(words)), file.string() + " record " + std::to_string(id));
				const auto shape = record.read<std::int32_t>();
				m_attributes.emplace_back();
				if (shape == 0)
				{
					record.require(!record.remaining(), "invalid null shape");
					continue;
				}
				record.require(shape == type, "shape type differs from header");
				record.take(32);
				const auto parts = record.read<std::uint32_t>();
				const auto n     = record.read<std::uint32_t>();
				record.require(parts > 0 && n >= parts && 4ull * parts + 16ull * n == record.remaining(), "invalid part or point count");
				std::vector<std::uint32_t> start;
				for (std::uint32_t i = 0; i < parts; ++i)
				{
					const auto offset = record.read<std::uint32_t>();
					record.require(offset < n && (i == 0 ? offset == 0 : offset > start.back()), "invalid part offset");
					start.push_back(offset);
				}
				start.push_back(n);
				for (std::uint32_t i = 0; i < parts; ++i)
				{
					auto& path       = m_paths.emplace_back();
					path.feature     = m_attributes.size() - 1;
					path.closed      = shape == 5;
					const auto count = start[i + 1] - start[i];
					record.require(count >= (path.closed ? 4u : 2u), "short geometry part");
					path.points.reserve(count);
					double x0 = 0, y0 = 0, x = 0, y = 0, area = 0;
					for (std::uint32_t j = 0; j < count; ++j)
					{
						double lon = record.number();
						// Natural Earth 110m stores a seam vertex at 180.0000004418 degrees.
						if (std::abs(lon) > 180 && std::abs(lon) <= 180.000001)
							lon = std::copysign(180.0, lon);
						const double lat = record.number();
						record.append(path, lon, lat);
						if (j == 0)
						{
							x0 = lon;
							y0 = lat;
						}
						else
							area += (x - x0) * (lat - y0) - (y - y0) * (lon - x0);
						x = lon;
						y = lat;
					}
					if (path.closed)
					{
						record.require(x == x0 && y == y0 && area != 0, "open or degenerate polygon ring");
						path.hole = area > 0;    // ESRI exterior rings run clockwise.
					}
				}
			}
			const auto dbf = sidecar(file, ".dbf", ".DBF");
			if (std::filesystem::exists(dbf))
				readAttributes(dbf);
		}

		void readAttributes(const std::filesystem::path& file)
		{
			using namespace shoreline_detail;
			const auto data = bytes(file);
			Record     input(data, file.string());
			input.take(4);
			input.require(input.read<std::uint32_t>() == m_attributes.size(), "attribute count differs from shape count");
			const auto header = input.read<std::uint16_t>();
			const auto width  = input.read<std::uint16_t>();
			input.require(header >= 33 && (header - 33) % 32 == 0, "invalid DBF header");
			input.take(20);
			std::vector<std::pair<std::string, std::size_t>> fields;
			std::size_t                                      length = 1;
			for (int i = 0; i < (header - 33) / 32; ++i)
			{
				auto       name = input.text(11);
				const auto type = input.read<char>();
				input.require(!name.empty() && std::string_view("CNFDL").find(type) != std::string_view::npos, "unsupported DBF field");
				input.take(4);
				const auto size = input.read<std::uint8_t>();
				input.require(size > 0, "empty DBF field");
				length += size;
				fields.emplace_back(std::move(name), size);
				input.take(15);
			}
			input.require(input.read<char>() == 13 && length == width, "invalid field layout");
			for (auto& row : m_attributes)
			{
				input.require(input.read<char>() == ' ', "deleted or invalid DBF row");
				for (const auto& [key, size] : fields)
					input.require(row.emplace(key, input.text(size)).second, "duplicate DBF field");
			}
		}
	};

	/// Native big-endian GSHHG v2.3.x polygon file. The chosen file determines the resolution.
	/// IDs and container links are source identifiers, not offsets into the returned sequence.
	class GSHHG
	{
	public:
		struct Polygon
		{
			std::int32_t id;
			unsigned     level;
			std::int32_t container;
			std::int32_t ancestor;
		};
		explicit GSHHG(const std::filesystem::path& file)
		{
			using namespace shoreline_detail;
			const auto data = bytes(file);
			Record     input(data, file.string());
			while (input.remaining())
			{
				const auto id    = input.big();
				const auto count = input.big();
				const auto flags = static_cast<std::uint32_t>(input.big());
				const auto level = flags & 255u;
				input.require(id >= 0 && level >= 1 && level <= 6 && ((flags >> 8) & 255u) >= 9, "expected a GSHHG v2.3.x polygon");
				input.take(24);
				const auto container = input.big();
				const auto ancestor  = input.big();
				input.require(count >= 3 && static_cast<std::size_t>(count) <= input.remaining() / 8, "invalid polygon length");
				Record vertices(input.take(8 * static_cast<std::size_t>(count)), file.string() + " polygon " + std::to_string(id));
				auto&  path  = m_paths.emplace_back();
				path.feature = m_polygons.size();
				path.closed  = true;
				path.hole    = level == 2 || level == 4;
				m_polygons.push_back({id, level, container, ancestor});
				path.points.reserve(static_cast<std::size_t>(count));
				for (int i = 0; i < count; ++i)
				{
					const auto x = vertices.big();
					const auto y = vertices.big();
					vertices.require(x >= -180000000 && x <= 360000000, "invalid longitude");
					vertices.append(path, (x > 180000000 ? x - 360000000 : x) * 1e-6, y * 1e-6);
				}
			}
		}
		[[nodiscard]] const std::vector<GeographicPath>& paths() const
		{
			return m_paths;
		}
		[[nodiscard]] const std::vector<Polygon>& polygons() const
		{
			return m_polygons;
		}

	private:
		std::vector<GeographicPath> m_paths;
		std::vector<Polygon>        m_polygons;
	};
}    // namespace coordinates
#endif
