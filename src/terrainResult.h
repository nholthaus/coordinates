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
/// @file terrainResult.h
/// @brief Distinguish missing terrain from a measured elevation of zero.

#pragma once

#include <expected>
#include <stdexcept>
#include <utility>

inline namespace coordinates
{
	enum class TerrainError
	{
		InvalidLocation,
		OutsideCoverage,
		Ocean,
		NoData,
		ReadFailure,
		WrongReference,
		ConversionUnavailable,
		RangeLimit
	};

	template<class T>
	using TerrainResult = std::expected<T, TerrainError>;

	/// Failure at a terrain API that returns a height, a visibility decision or an optional hit.
	class TerrainException : public std::runtime_error
	{
	public:
		explicit TerrainException(TerrainError error)
		    : std::runtime_error(message(error)), m_error(error)
		{
		}

		[[nodiscard]] TerrainError error() const noexcept { return m_error; }

	private:
		TerrainError m_error;

		static constexpr const char* message(TerrainError error) noexcept
		{
			switch (error)
			{
			case TerrainError::InvalidLocation: return "Invalid terrain coordinates";
			case TerrainError::OutsideCoverage: return "Location outside terrain coverage";
			case TerrainError::Ocean: return "Terrain source identifies open water";
			case TerrainError::NoData: return "Missing terrain sample";
			case TerrainError::ReadFailure: return "Invalid or unreadable terrain data";
			case TerrainError::WrongReference: return "Incompatible terrain reference";
			case TerrainError::ConversionUnavailable: return "Terrain reference conversion unavailable";
			case TerrainError::RangeLimit: return "Target beyond terrain search range";
			}
			return "Terrain query failed";
		}
	};

	namespace terrainDetail
	{
		template<class T>
		[[nodiscard]] T valueOrThrow(TerrainResult<T> result)
		{
			if (!result)
				throw TerrainException(result.error());
			return std::move(*result);
		}
	}
}    // namespace coordinates
