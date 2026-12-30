// SPDX-License-Identifier: MIT
#include "dtedTile.h"
#include "map.h"
#include <chrono>
#include <iostream>
#include <thread>
#ifdef _WIN32
#	define NOMINMAX
#	define WIN32_LEAN_AND_MEAN
#	include <windows.h>
#else
#	include <ctime>
#endif
using namespace units::literals;
using Clock = std::chrono::steady_clock;
double cpuSeconds()
{
#ifdef _WIN32
	FILETIME created, ended, kernel, user;
	if (!GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user))
		throw std::runtime_error("GetProcessTimes");
	auto seconds = [](const FILETIME& t)
	{
		return (4294967296. * t.dwHighDateTime + t.dwLowDateTime) * 1e-7;
	};
	return seconds(kernel) + seconds(user);
#else
	return double(std::clock()) / CLOCKS_PER_SEC;
#endif
}
struct Check
{
	std::uint64_t value = 14695981039346656037ULL;
	void          add(std::uint64_t x)
	{
		value = (value ^ x) * 1099511628211ULL;
	}
	void operator()(std::uint64_t x)
	{
		add(x);
	}
	void operator()(const Image& img)
	{
		for (auto b : img.rgb())
			add(b);
	}
	template<class T>
	void operator()(const std::vector<std::vector<T>>& buf)
	{
		for (const auto& row : buf)
			for (auto b : row)
				add(static_cast<unsigned char>(b));
	}
};
void measure(const std::string& name, int samples, auto fn)
{
	std::vector<double> times;
	std::uint64_t       expected = 0;
	for (int i = 0; i <= samples; ++i)
	{
		auto  start   = Clock::now();
		auto  result  = fn();
		auto  elapsed = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
		Check hash;
		hash(result);
		if (!i)
			expected = hash.value;
		else if (expected != hash.value)
			throw std::runtime_error("unstable output");
		else
			times.push_back(elapsed);
	}
	std::sort(times.begin(), times.end());
	std::cout << name << "," << samples << "," << times[times.size() / 2] << "," << times[(samples * 95 - 1) / 100] << "," << expected << std::endl;
}
int main(int argc, char** argv)
{
	if (argc != 2)
		return 2;
	DTEDTile tile(argv[1]);
	if (!tile.load())
		return 3;
	// Warm up the active runtime before measuring background CPU.
	(void) topography::image(&tile, 12.0_arcsec);
	std::this_thread::sleep_for(std::chrono::milliseconds(100));
	const auto start = cpuSeconds();
	std::this_thread::sleep_for(std::chrono::seconds(1));
	std::cout << "hardware_threads," << std::thread::hardware_concurrency() << ",idle_cpu_seconds," << cpuSeconds() - start
	          << "\nname,samples,median_us,p95_us,hash" << std::endl;
	for (int step : {120, 12, 3})
	{
		const auto resolution = units::angle::arcseconds<>(step);
		const auto suffix     = std::to_string(3600 / step + 1);
		const int  count      = step == 3 ? 11 : 31;
		measure("image" + suffix, count, [&] { return topography::image(&tile, resolution); });
		measure("hillshade" + suffix, count, [&] { return topography::hillshade(&tile, resolution); });
	}
	HillshadeCanvas terrain(&tile, 12.0_arcsec);
	Map             map(Mercator{-114.5_deg});
	const auto&     p = map.projection();
	map.fit(p.project(37.0_deg, -115.0_deg), p.project(38.0_deg, -114.0_deg));
	measure("mercator1080", 11, [&] { return map.image(1920, 1080, terrain); });
	measure("mercator2160", 7, [&] { return map.image(3840, 2160, terrain); });
}
