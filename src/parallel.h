// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <thread>
#include <vector>

#if defined(_MSVC_STL_VERSION) && !defined(COORDINATES_USE_JTHREADS)
#	include <execution>
#endif

inline namespace coordinates
{
	namespace algorithmDetail
	{
		inline thread_local bool insideRows = false;

		/// Apply a shared callable to independent rows. No threads or pending work are owned
		/// by the library between calls. A limit of one or a nested operation runs inline.
		template<class F>
		void parallelRows(std::size_t count, F&& row, std::size_t grain, std::size_t limit = 0)
		{
			grain = std::max<std::size_t>(1, grain);
			if (!count)
				return;
			const auto blocks = 1 + (count - 1) / grain;
			const auto lanes  = blocks == 1 || limit == 1 || insideRows ?
			                            std::size_t{1} :
			                            std::min({blocks, static_cast<std::size_t>(std::max(1u, std::thread::hardware_concurrency())), limit ? limit : blocks});
			if (lanes == 1)
			{
				for (std::size_t i = 0; i < count; ++i)
					row(i);
				return;
			}

			// A bounded number of contiguous chunks balances rows with different costs.
			// Claim chunk indices, not pixel indices. No coordination inside a chunk.
			const auto               chunk  = std::max(grain, 1 + (count - 1) / (8 * lanes));
			const auto               chunks = 1 + (count - 1) / chunk;
			std::atomic<std::size_t> next{0};
			struct Failure
			{
				std::size_t        index;
				std::exception_ptr exception;
			};
			std::vector<Failure> failures(lanes);
			auto                 work = [&](Failure& failure) noexcept
			{
				const bool previous = insideRows;
				insideRows          = true;
				std::size_t i       = 0;
				try
				{
					for (;;)
					{
						const auto part = next.fetch_add(1, std::memory_order_relaxed);
						if (part >= chunks)
							break;
						i              = part * chunk;
						const auto end = i + std::min(count - i, chunk);
						for (; i < end; ++i)
							row(i);
					}
				}
				catch (...)
				{
					// Execution policies terminate on escaping exceptions. Join all callers,
					// then propagate the original error with the lowest input index.
					failure = {i, std::current_exception()};
				}
				insideRows = previous;
			};
#if defined(_MSVC_STL_VERSION) && !defined(COORDINATES_USE_JTHREADS)
			std::for_each(std::execution::par, failures.begin(), failures.end(), work);
#else
			// Some standard libraries only provide a serial parallel-algorithm backend.
			// Scoped threads retain parallel execution there without a scheduler dependency.
			{
				std::vector<std::jthread> workers;
				workers.reserve(lanes - 1);
				for (std::size_t i = 1; i < lanes; ++i)
					workers.emplace_back([&, i] { work(failures[i]); });
				work(failures.front());
			}
#endif
			const Failure* first = nullptr;
			for (const auto& failure : failures)
				if (failure.exception && (!first || failure.index < first->index))
					first = &failure;
			if (first)
				std::rethrow_exception(first->exception);
		}
	}    // namespace algorithmDetail
}    // namespace coordinates
