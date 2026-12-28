// SPDX-License-Identifier: MIT
#include "parallel.h"
#include <gtest/gtest.h>
#include <stdexcept>

namespace
{
	using coordinates::algorithmDetail::parallelRows;
	TEST(ParallelRows, NonDivisibleRangesAndNestedCalls)
	{
		std::vector<std::atomic<int>> visits(113 * 9);
		std::atomic<unsigned>         migrations{};
		parallelRows(
		        113,
		        [&](std::size_t i)
		        {
			        const auto id = std::this_thread::get_id();
			        parallelRows(
			                9,
			                [&](std::size_t j)
			                {
				                ++visits[9 * i + j];
				                if (id != std::this_thread::get_id())
					                ++migrations;
			                },
			                1);
		        },
		        7);
		for (const auto& n : visits)
			EXPECT_EQ(n.load(), 1);
		EXPECT_EQ(migrations.load(), 0u);
	}
	TEST(ParallelRows, ZeroSmallAndExplicitSerial)
	{
		std::size_t calls = 0;
		const auto  id    = std::this_thread::get_id();
		const auto  check = [&](std::size_t i)
		{
			EXPECT_EQ(i, calls++);
			EXPECT_EQ(id, std::this_thread::get_id());
		};
		parallelRows(0, check, 0);
		EXPECT_EQ(calls, 0u);
		parallelRows(3, check, 3);
		EXPECT_EQ(calls, 3u);
		calls = 0;
		parallelRows(101, check, 1, 1);
		EXPECT_EQ(calls, 101u);
	}
	TEST(ParallelRows, FirstErrorAndReuse)
	{
		std::atomic<int> active{};
		struct Guard
		{
			std::atomic<int>& count;
			~Guard()
			{
				--count;
			}
		};
		try
		{
			parallelRows(
			        307,
			        [&](std::size_t i)
			        {
				        ++active;
				        Guard guard{active};
				        if (i == 1 || i == 19 || i == 33)
					        throw std::range_error(std::to_string(i));
			        },
			        1,
			        4);
			FAIL() << "expected a row error";
		}
		catch (const std::range_error& error)
		{
			EXPECT_STREQ(error.what(), "1");
		}
		EXPECT_EQ(active.load(), 0);
		EXPECT_FALSE(coordinates::algorithmDetail::insideRows);
		parallelRows(127, [&](std::size_t) { ++active; }, 4);
		EXPECT_EQ(active.load(), 127);
	}
	TEST(ParallelRows, SimultaneousCallers)
	{
		std::atomic<int> calls{};
		const auto       run = [&]
		{
			for (int repeat = 0; repeat < 10; ++repeat)
				parallelRows(103, [&](std::size_t) { ++calls; }, 3, 3);
		};
		{
			std::jthread first(run), second(run);
			run();
		}
		EXPECT_EQ(calls.load(), 3090);
	}
}    // namespace
