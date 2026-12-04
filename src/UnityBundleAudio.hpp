// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace VideoExporter
{
	// The DMM 2026-11-08 Octo loader opens a decoded UnityFS stream.
	// The PC Live music bundles hold one FSB5 stream in their .resource entry.
	inline constexpr uint32_t kMaxLiveAudioBytes = 256u * 1024u * 1024u;

	class BundleReader
	{
	public:
		explicit BundleReader(std::span<const uint8_t> data) : data_(data) {}

		std::span<const uint8_t> Take(size_t count)
		{
			if (count > data_.size()) throw std::runtime_error("Truncated UnityFS data.");
			auto result = data_.first(count);
			data_ = data_.subspan(count);
			position_ += count;
			return result;
		}

		uint64_t BigEndian(size_t count)
		{
			uint64_t value = 0;
			for (uint8_t byte : Take(count)) value = (value << 8) | byte;
			return value;
		}

		std::string_view String()
		{
			const auto end = std::find(data_.begin(), data_.end(), uint8_t{});
			const auto length = static_cast<size_t>(end - data_.begin());
			const auto bytes = Take(length + 1);
			return {reinterpret_cast<const char*>(bytes.data()), length};
		}

		void Align() { Take((16 - (position_ % 16)) % 16); }
		size_t Remaining() const { return data_.size(); }

	private:
		std::span<const uint8_t> data_;
		size_t position_{};
	};

	inline void ExpandBundleBlock(std::span<const uint8_t> bytes, uint32_t flags,
		std::span<uint8_t> output)
	{
		const auto compression = flags & 0x3f;
		if (compression == 0 && bytes.size() == output.size())
		{
			std::copy(bytes.begin(), bytes.end(), output.begin());
			return;
		}
		if (compression != 2 && compression != 3)
			throw std::runtime_error("Unsupported UnityFS compression for Live music.");

		// UnityFS block types 2 and 3 use the LZ4 block format.
		BundleReader reader(bytes);
		size_t written = 0;
		auto extend = [&](size_t length) {
			if (length == 15)
			{
				uint8_t extension;
				do
				{
					extension = reader.Take(1)[0];
					length += extension;
					if (length > output.size()) throw std::runtime_error("Oversized UnityFS LZ4 run.");
				} while (extension == 255);
			}
			return length;
		};
		while (reader.Remaining() != 0)
		{
			const auto token = reader.Take(1)[0];
			const auto literals = reader.Take(extend(token >> 4));
			if (literals.size() > output.size() - written) throw std::runtime_error("Invalid UnityFS LZ4 literals.");
			std::copy(literals.begin(), literals.end(), output.begin() + written);
			written += literals.size();
			if (reader.Remaining() == 0) break;

			const auto distanceBytes = reader.Take(2);
			const size_t distance = distanceBytes[0] | (static_cast<size_t>(distanceBytes[1]) << 8);
			const size_t length = extend(token & 15) + 4;
			if (distance == 0 || distance > written || length > output.size() - written)
				throw std::runtime_error("Invalid UnityFS LZ4 match.");
			for (size_t index = 0; index < length; ++index, ++written)
				output[written] = output[written - distance];
		}
		if (written != output.size()) throw std::runtime_error("Incomplete UnityFS LZ4 block.");
	}

	inline uint32_t LiveAudioU32(std::span<const uint8_t> value)
	{
		return value[0] | (uint32_t{value[1]} << 8) | (uint32_t{value[2]} << 16) | (uint32_t{value[3]} << 24);
	}

	inline std::vector<uint8_t> ExtractLiveFsb(std::span<const uint8_t> bundle)
	{
		BundleReader reader(bundle);
		if (reader.String() != "UnityFS") throw std::runtime_error("Live music source is not UnityFS.");
		const auto version = reader.BigEndian(4);
		if (version != 7 && version != 8) throw std::runtime_error("Unsupported Live music UnityFS version.");
		reader.String(); // Player version
		reader.String(); // Engine version
		const auto archiveBytes = reader.BigEndian(8);
		const auto storedBytes = static_cast<size_t>(reader.BigEndian(4));
		const auto infoBytes = static_cast<size_t>(reader.BigEndian(4));
		const auto flags = static_cast<uint32_t>(reader.BigEndian(4));
		reader.Align();
		if (archiveBytes != bundle.size() || storedBytes > reader.Remaining() || infoBytes > kMaxLiveAudioBytes ||
			(flags & ~0x2ffu) != 0 || (flags & 0x40u) == 0)
			throw std::runtime_error("Invalid Live music UnityFS header.");

		const bool infoAtEnd = (flags & 0x80u) != 0;
		const auto storedInfo = infoAtEnd ? bundle.last(storedBytes) : reader.Take(storedBytes);
		std::vector<uint8_t> info(infoBytes);
		ExpandBundleBlock(storedInfo, flags, info);
		if (flags & 0x200u) reader.Align();
		const auto blockData = reader.Take(reader.Remaining() - (infoAtEnd ? storedBytes : 0));

		BundleReader directory(info);
		directory.Take(16); // Uncompressed data hash
		const auto blockCount = directory.BigEndian(4);
		if (blockCount > directory.Remaining() / 10) throw std::runtime_error("Invalid UnityFS block count.");
		const auto blocks = directory.Take(static_cast<size_t>(blockCount) * 10);
		const auto entryCount = directory.BigEndian(4);
		uint64_t resourceStart = 0;
		uint64_t resourceSize = 0;
		for (uint64_t index = 0; index < entryCount; ++index)
		{
			const auto offset = directory.BigEndian(8);
			const auto size = directory.BigEndian(8);
			directory.Take(4); // Node flags
			if (!directory.String().ends_with(".resource")) continue;
			if (resourceSize != 0 || size < 60 || size > kMaxLiveAudioBytes ||
				offset > kMaxLiveAudioBytes - size)
				throw std::runtime_error("Ambiguous Live music resource in UnityFS.");
			resourceStart = offset;
			resourceSize = size;
		}
		if (resourceSize == 0) throw std::runtime_error("No Live music resource in UnityFS.");

		std::vector<uint8_t> resource(static_cast<size_t>(resourceSize));
		std::vector<uint8_t> expanded;
		BundleReader blockList(blocks);
		BundleReader data(blockData);
		uint64_t blockStart = 0;
		const uint64_t resourceEnd = resourceStart + resourceSize;
		for (uint64_t index = 0; index < blockCount && blockStart < resourceEnd; ++index)
		{
			const auto blockSize = static_cast<size_t>(blockList.BigEndian(4));
			const auto compressed = static_cast<size_t>(blockList.BigEndian(4));
			const auto blockFlags = static_cast<uint32_t>(blockList.BigEndian(2));
			const auto storedBlock = data.Take(compressed);
			const uint64_t blockEnd = blockStart + blockSize;
			if (blockSize > kMaxLiveAudioBytes) throw std::runtime_error("Oversized UnityFS block.");
			if (blockEnd > resourceStart && blockSize != 0)
			{
				expanded.resize(blockSize);
				ExpandBundleBlock(storedBlock, blockFlags, expanded);
				const auto begin = (std::max)(blockStart, resourceStart);
				const auto end = (std::min)(blockEnd, resourceEnd);
				std::copy_n(expanded.begin() + (begin - blockStart), end - begin,
					resource.begin() + (begin - resourceStart));
			}
			blockStart = blockEnd;
		}
		const auto bytes = std::span<const uint8_t>(resource);
		if (blockStart < resourceEnd || std::memcmp(bytes.data(), "FSB5", 4) != 0 ||
			LiveAudioU32(bytes.subspan(4, 4)) != 1 || LiveAudioU32(bytes.subspan(8, 4)) != 1 ||
			60ull + LiveAudioU32(bytes.subspan(12, 4)) + LiveAudioU32(bytes.subspan(16, 4)) +
			LiveAudioU32(bytes.subspan(20, 4)) != resourceSize)
			throw std::runtime_error("The Live music resource is not a complete single-stream FSB5.");
		return resource;
	}
}
