// SPDX-License-Identifier: MIT
#include "geography.h"
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <tinyxml2.h>

inline namespace coordinates
{
	namespace
	{
		using Json    = nlohmann::json;
		using Element = tinyxml2::XMLElement;
		using Paths   = std::vector<GeographicPath>;
		using namespace units::angle;
		using namespace units::length;

		void requireInput(bool condition, const std::string& message)
		{
			if (!condition)
				throw std::runtime_error(message);
		}

		template<class Reader>
		Paths readPaths(const std::filesystem::path& file, Reader read)
		{
			try
			{
				std::ifstream stream(file, std::ios::binary);
				requireInput(stream.is_open(), "cannot open file");
				stream.exceptions(std::ios::badbit);
				Paths paths;
				read(stream, paths);
				requireInput(!paths.empty(), "no matching geometry");
				return paths;
			}
			catch (const std::exception& ex)
			{
				throw std::runtime_error(file.string() + ": " + ex.what());
			}
		}

		void appendPoint(GeographicPath& path, double lon, double lat, std::optional<double> altitude = {})
		{
			if (!(std::abs(lon) <= 180 && std::abs(lat) <= 90 && (!altitude || std::isfinite(*altitude))))
				throw std::runtime_error("invalid geographic position " + std::to_string(path.points.size()));
			const double height = path.altitudeMode == "ellipsoid" ? altitude.value_or(0.0) : 0.0;
			path.points.emplace_back(degrees<>(lat), degrees<>(lon), meters<>(height));
			if (altitude)
				path.altitudes.emplace_back(meters<>(*altitude));
			else
				path.altitudes.emplace_back(std::nullopt);
		}

		void finish(Paths& paths, GeographicPath path, std::string_view type)
		{
			const auto count = path.points.size();
			if (type == "Point")
				requireInput(count == 1, "expected one point");
			else if (type == "LinearRing")
			{
				path.closed = true;
				requireInput(count >= 4, "ring needs four positions");
				const auto& a = path.points.front();
				const auto& b = path.points.back();
				requireInput(a.latitude() == b.latitude() && a.longitude() == b.longitude() && path.altitudes.front() == path.altitudes.back(),
				             "ring is not closed");
			}
			else
				requireInput(count >= 2, "line needs two positions");
			paths.push_back(std::move(path));
		}

		void checkCrs(const Json& object)
		{
			if (object.contains("crs") && !object.at("crs").is_null())
			{
				const auto& crs = object.at("crs");
				requireInput(crs.at("type") == "name" && crs.at("properties").at("name") == "urn:ogc:def:crs:OGC:1.3:CRS84",
				             "expected WGS84 longitude/latitude (CRS84)");
			}
		}

		void readGeometry(Paths& paths, const Json& geometry, const GeographicPath& feature, unsigned depth = 0)
		{
			requireInput(depth < 64, "nested geometry collection too deep");
			checkCrs(geometry);
			const auto type = geometry.at("type").get<std::string>();
			if (type == "GeometryCollection")
			{
				const auto& children = geometry.at("geometries");
				requireInput(children.is_array() && !children.empty(), "empty or invalid geometries");
				for (const auto& child : children)
					readGeometry(paths, child, feature, depth + 1);
				return;
			}
			const auto& coords = geometry.at("coordinates");
			requireInput(coords.is_array() && !coords.empty(), "missing coordinate array");
			auto position = [](GeographicPath& path, const Json& tuple)
			{
				requireInput(tuple.is_array() && (tuple.size() == 2 || tuple.size() == 3), "expected longitude, latitude and optional height");
				std::optional<double> height;
				if (tuple.size() == 3)
					height = tuple.at(2).get<double>();
				appendPoint(path, tuple.at(0).get<double>(), tuple.at(1).get<double>(), height);
			};
			auto point = [&](const Json& tuple)
			{
				auto path = feature;
				position(path, tuple);
				finish(paths, std::move(path), "Point");
			};
			auto line = [&](const Json& tuples, bool closed, bool hole)
			{
				requireInput(tuples.is_array(), "expected positions");
				auto path = feature;
				path.hole = hole;
				for (const auto& tuple : tuples)
					position(path, tuple);
				finish(paths, std::move(path), closed ? "LinearRing" : "LineString");
			};
			auto polygon = [&](const Json& rings)
			{
				requireInput(rings.is_array() && !rings.empty(), "expected polygon rings");
				for (std::size_t i = 0; i < rings.size(); ++i)
					line(rings.at(i), true, i != 0);
			};
			if (type == "Point")
				point(coords);
			else if (type == "LineString")
				line(coords, false, false);
			else if (type == "Polygon")
				polygon(coords);
			else if (type == "MultiPoint")
				for (const auto& tuple : coords)
					point(tuple);
			else if (type == "MultiLineString")
				for (const auto& tuples : coords)
					line(tuples, false, false);
			else if (type == "MultiPolygon")
				for (const auto& rings : coords)
					polygon(rings);
			else
				throw std::runtime_error("unsupported GeoJSON geometry " + type);
		}

		Paths readJson(const std::filesystem::path& file, std::string_view key = {}, std::string_view value = {})
		{
			return readPaths(file,
			                 [&](std::istream& input, Paths& paths)
			                 {
				                 const auto root = Json::parse(input);
				                 checkCrs(root);
				                 auto feature = [&](const Json& item, std::size_t index)
				                 {
					                 try
					                 {
						                 requireInput(item.at("type") == "Feature", "expected Feature");
						                 checkCrs(item);
						                 const auto& properties = item.at("properties");
						                 requireInput(properties.is_null() || properties.is_object(), "expected properties object or null");
						                 if (!key.empty() && (!properties.contains(key) || !properties.at(key).is_string() ||
						                                      properties.at(key).get_ref<const std::string&>() != value))
							                 return;
						                 GeographicPath base;
						                 base.feature      = index;
						                 base.altitudeMode = "ellipsoid";
						                 for (const auto* name : {"name", "NAME", "ADMIN"})
							                 if (properties.contains(name) && properties.at(name).is_string())
							                 {
								                 base.name = properties.at(name).get<std::string>();
								                 break;
							                 }
						                 readGeometry(paths, item.at("geometry"), base);
					                 }
					                 catch (const std::exception& ex)
					                 {
						                 throw std::runtime_error("feature " + std::to_string(index) + ": " + ex.what());
					                 }
				                 };
				                 if (root.at("type") == "FeatureCollection")
				                 {
					                 const auto& items = root.at("features");
					                 requireInput(items.is_array(), "expected features array");
					                 for (std::size_t i = 0; i < items.size(); ++i)
						                 feature(items.at(i), i);
				                 }
				                 else if (root.at("type") == "Feature")
					                 feature(root, 0);
				                 else
				                 {
					                 requireInput(key.empty(), "selection needs GeoJSON features");
					                 GeographicPath base;
					                 base.altitudeMode = "ellipsoid";
					                 readGeometry(paths, root, base);
				                 }
			                 });
		}

		std::string_view localName(const Element& node)
		{
			const std::string_view name(node.Name());
			const auto             pos = name.rfind(':');
			return pos == std::string_view::npos ? name : name.substr(pos + 1);
		}

		const Element* child(const Element& parent, std::string_view name)
		{
			for (auto* node = parent.FirstChildElement(); node; node = node->NextSiblingElement())
				if (localName(*node) == name)
					return node;
			return nullptr;
		}

		std::string_view trim(std::string_view text)
		{
			constexpr std::string_view space = " \t\r\n";
			const auto                 begin = text.find_first_not_of(space);
			if (begin == std::string_view::npos)
				return {};
			return text.substr(begin, text.find_last_not_of(space) - begin + 1);
		}

		std::string_view content(const Element& parent, std::string_view name)
		{
			const auto* node = child(parent, name);
			return node && node->GetText() ? trim(node->GetText()) : std::string_view{};
		}

		double number(std::string_view text)
		{
			text = trim(text);
			requireInput(!text.empty(), "missing number");
			if (text.front() == '+')
				text.remove_prefix(1);
			double     value{};
			const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
			requireInput(result.ec == std::errc{} && result.ptr == text.data() + text.size() && std::isfinite(value), "invalid coordinate");
			return value;
		}

		void kmlPath(Paths& paths, const Element& node, GeographicPath path)
		{
			const auto type = localName(node);
			const auto mode = content(node, "altitudeMode");
			if (!mode.empty())
				path.altitudeMode = mode;
			if (type == "MultiGeometry")
			{
				requireInput(node.FirstChildElement() != nullptr, "empty MultiGeometry");
				for (auto* part = node.FirstChildElement(); part; part = part->NextSiblingElement())
					kmlPath(paths, *part, path);
				return;
			}
			if (type == "Polygon")
			{
				const auto* outer = child(node, "outerBoundaryIs");
				requireInput(outer && child(*outer, "LinearRing"), "missing exterior ring");
				kmlPath(paths, *child(*outer, "LinearRing"), path);
				path.hole = true;
				for (auto* part = node.FirstChildElement(); part; part = part->NextSiblingElement())
					if (localName(*part) == "innerBoundaryIs")
					{
						const auto* ring = child(*part, "LinearRing");
						requireInput(ring != nullptr, "missing interior ring");
						kmlPath(paths, *ring, path);
					}
				return;
			}
			requireInput(type == "Point" || type == "LineString" || type == "LinearRing", "unsupported KML geometry " + std::string(type));
			auto text = content(node, "coordinates");
			while (!text.empty())
			{
				auto tuple       = text.substr(0, text.find_first_of(" \t\r\n"));
				text             = trim(text.substr(tuple.size()));
				const auto comma = tuple.find(',');
				requireInput(comma != std::string_view::npos, "missing latitude");
				const auto lon = number(tuple.substr(0, comma));
				tuple.remove_prefix(comma + 1);
				const auto            next = tuple.find(',');
				const auto            lat  = number(tuple.substr(0, next));
				std::optional<double> height;
				if (next != std::string_view::npos)
					height = number(tuple.substr(next + 1));
				appendPoint(path, lon, lat, height);
			}
			finish(paths, std::move(path), type);
		}
		void kmlDocument(Paths& paths, const Element& parent, std::size_t& index)
		{
			for (auto* node = parent.FirstChildElement(); node; node = node->NextSiblingElement())
			{
				const auto type = localName(*node);
				if (type == "Document" || type == "Folder")
					kmlDocument(paths, *node, index);
				else if (type == "Placemark")
				{
					GeographicPath base;
					base.feature      = index++;
					base.name         = content(*node, "name");
					base.altitudeMode = "clampToGround";
					const auto before = paths.size();
					try
					{
						for (auto* part = node->FirstChildElement(); part; part = part->NextSiblingElement())
						{
							const auto tag = localName(*part);
							if (tag == "Point" || tag == "LineString" || tag == "Polygon" || tag == "LinearRing" || tag == "MultiGeometry" || tag == "Model" ||
							    tag == "Track" || tag == "MultiTrack")
								kmlPath(paths, *part, base);
						}
						requireInput(paths.size() != before, "missing geometry");
					}
					catch (const std::exception& ex)
					{
						throw std::runtime_error("Placemark " + std::to_string(base.feature) + " " + base.name + " at line " +
						                         std::to_string(node->GetLineNum()) + ": " + ex.what());
					}
				}
				else if (type == "NetworkLink" || type.ends_with("Overlay"))
					throw std::runtime_error("unsupported KML element " + std::string(type));
			}
		}

		void gpxDocument(Paths& paths, const Element& root)
		{
			std::size_t index = 0;
			for (auto* node = root.FirstChildElement(); node; node = node->NextSiblingElement())
			{
				const auto type = localName(*node);
				if (type != "trk" && type != "rte" && type != "wpt")
					continue;
				GeographicPath base;
				base.name         = content(*node, "name");
				base.feature      = index++;
				base.altitudeMode = "ele";
				auto point        = [](GeographicPath& path, const Element& item)
				{
					const auto* lat = item.Attribute("lat");
					const auto* lon = item.Attribute("lon");
					requireInput(lat && lon, "missing GPX coordinates at line " + std::to_string(item.GetLineNum()));
					std::optional<double> height;
					if (child(item, "ele"))
						height = number(content(item, "ele"));
					appendPoint(path, number(lon), number(lat), height);
				};
				auto segment = [&](const Element& part, std::string_view expected)
				{
					auto path = base;
					for (auto* item = part.FirstChildElement(); item; item = item->NextSiblingElement())
						if (localName(*item) == expected)
							point(path, *item);
					const bool single = path.points.size() == 1;
					finish(paths, std::move(path), single ? "Point" : "LineString");
				};
				if (type == "trk")
				{
					const auto before = paths.size();
					for (auto* part = node->FirstChildElement(); part; part = part->NextSiblingElement())
						if (localName(*part) == "trkseg")
							segment(*part, "trkpt");
					requireInput(paths.size() != before, "track has no segments");
				}
				else if (type == "rte")
					segment(*node, "rtept");
				else
				{
					point(base, *node);
					finish(paths, std::move(base), "Point");
				}
			}
		}

		Paths readXml(const std::filesystem::path& file, std::string_view type)
		{
			return readPaths(file,
			                 [&](std::istream& input, Paths& paths)
			                 {
				                 const std::string xml{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
				                 requireInput(xml.find('<') != std::string::npos && xml.find('\0') == std::string::npos &&
				                                      xml.find("<!DOCTYPE") == std::string::npos && xml.find("<!ENTITY") == std::string::npos,
				                              "expected UTF-8 XML without DTDs or entity declarations");
				                 tinyxml2::XMLDocument doc;
				                 if (doc.Parse(xml.data(), xml.size()) != tinyxml2::XML_SUCCESS)
					                 throw std::runtime_error(doc.ErrorStr());
				                 const auto* root = doc.RootElement();
				                 requireInput(root && localName(*root) == type && !root->NextSiblingElement(),
				                              "expected one " + std::string(type) + " element");
				                 if (type == "kml")
				                 {
					                 std::size_t index = 0;
					                 kmlDocument(paths, *root, index);
				                 }
				                 else
					                 gpxDocument(paths, *root);
			                 });
		}
	}    // namespace

	GeoJSON::GeoJSON(const std::filesystem::path& file)
	    : GeographicFeatures(readJson(file))
	{
	}
	GeoJSON::GeoJSON(const std::filesystem::path& file, std::string_view property, std::string_view value)
	    : GeographicFeatures(readJson(file, property, value))
	{
	}
	KML::KML(const std::filesystem::path& file)
	    : GeographicFeatures(readXml(file, "kml"))
	{
	}
	GPX::GPX(const std::filesystem::path& file)
	    : GeographicFeatures(readXml(file, "gpx"))
	{
	}
}    // namespace coordinates
