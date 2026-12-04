// SPDX-License-Identifier: MIT
#pragma once

#include "../include/GakuLiveMusicClock.h"
#include "UnityBundleAudio.hpp"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace VideoExporter
{
	struct NativeLiveAudio
	{
		GakuLiveMusicSourceV1 source{};
		std::vector<float> pcm;
		std::vector<uint8_t> bundle;

		static GakuStatus Receive(void* userData, const GakuLiveMusicSourceV1* info,
			const void* bytes, uint32_t byteCount) noexcept
		{
			auto& audio = *static_cast<NativeLiveAudio*>(userData);
			if (!info || info->abiVersion != GAKU_LIVE_MUSIC_SOURCE_VERSION || info->structSize < sizeof(*info) ||
				!bytes || byteCount == 0 || byteCount > kMaxLiveAudioBytes ||
				info->sampleRate < 8000 || info->sampleRate > 384000 || info->channels == 0 || info->channels > 8 ||
				info->sampleFrames == 0 || !std::isfinite(info->timelineStartSeconds) ||
				!std::isfinite(info->timelineEndSeconds) || info->timelineEndSeconds <= info->timelineStartSeconds ||
				!std::isfinite(info->clipStartSeconds) || info->clipStartSeconds < 0.0 ||
				!std::isfinite(info->clipRate) || info->clipRate <= 0.0)
				return GAKU_E_INVALID_ARGUMENT;

			try
			{
				if (info->format == GAKU_LIVE_MUSIC_PCM_F32 &&
					uint64_t{info->sampleFrames} * info->channels * sizeof(float) == byteCount)
				{
					audio.pcm.resize(byteCount / sizeof(float));
					std::memcpy(audio.pcm.data(), bytes, byteCount);
				}
				else if (info->format == GAKU_LIVE_MUSIC_UNITYFS)
				{
					audio.bundle.resize(byteCount);
					std::memcpy(audio.bundle.data(), bytes, byteCount);
				}
				else return GAKU_E_INVALID_ARGUMENT;
				audio.source = *info;
				return GAKU_OK;
			}
			catch (...)
			{
				return GAKU_E_INTERNAL;
			}
		}
	};

	inline void WriteLiveFsb(const std::filesystem::path& path, std::span<const uint8_t> data)
	{
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
		out.close();
		if (!out) throw std::runtime_error("Could not write the temporary Live music sample bank.");
	}

	inline void ReadLiveDecodedWav(const std::filesystem::path& path, NativeLiveAudio& audio)
	{
		const auto& info = audio.source;
		const uint64_t sampleValues = uint64_t{info.sampleFrames} * info.channels;
		if (sampleValues > kMaxLiveAudioBytes / sizeof(float))
			throw std::runtime_error("The decoded Live clip exceeds the audio buffer limit.");
		std::ifstream wav(path, std::ios::binary);
		const auto invalid = std::runtime_error("vgmstream WAV metadata does not match the bound Live AudioClip.");
		char header[12]{};
		if (!wav.read(header, sizeof(header)) || std::memcmp(header, "RIFF", 4) != 0 ||
			std::memcmp(header + 8, "WAVE", 4) != 0) throw invalid;
		bool validFormat = false;
		uint8_t chunk[8]{};
		while (wav.read(reinterpret_cast<char*>(chunk), sizeof(chunk)))
		{
			const auto size = LiveAudioU32(std::span{chunk}.subspan(4, 4));
			if (std::memcmp(chunk, "fmt ", 4) == 0)
			{
				uint16_t format{}, channels{}, alignment{}, bits{};
				uint32_t rate{}, byteRate{};
				if (size < 16 || !wav.read(reinterpret_cast<char*>(&format), 2) ||
					!wav.read(reinterpret_cast<char*>(&channels), 2) ||
					!wav.read(reinterpret_cast<char*>(&rate), 4) ||
					!wav.read(reinterpret_cast<char*>(&byteRate), 4) ||
					!wav.read(reinterpret_cast<char*>(&alignment), 2) ||
					!wav.read(reinterpret_cast<char*>(&bits), 2) ||
					format != 3 || channels != info.channels || rate != info.sampleRate ||
					alignment != channels * sizeof(float) || bits != 32 || byteRate != rate * alignment)
					throw invalid;
				wav.seekg(size - 16 + (size & 1u), std::ios::cur);
				validFormat = true;
			}
			else if (std::memcmp(chunk, "data", 4) == 0)
			{
				if (!validFormat || size != sampleValues * sizeof(float)) throw invalid;
				audio.pcm.resize(static_cast<size_t>(sampleValues));
				if (!wav.read(reinterpret_cast<char*>(audio.pcm.data()), size)) throw invalid;
				return;
			}
			else wav.seekg(static_cast<std::streamoff>(size) + (size & 1u), std::ios::cur);
		}
		throw invalid;
	}

	inline double LiveSourceFrame(const GakuLiveMusicSourceV1& source, double timelineTime)
	{
		return (source.clipStartSeconds + (timelineTime - source.timelineStartSeconds) * source.clipRate) *
			source.sampleRate;
	}

	inline void AlignLiveAudio(const NativeLiveAudio& audio, double start, double duration,
		const std::filesystem::path& path, const std::atomic<bool>& cancel)
	{
		const auto& source = audio.source;
		const uint32_t rate = source.sampleRate;
		const auto channels = static_cast<uint16_t>(source.channels);
		const size_t sourceFrames = audio.pcm.size() / channels;
		const uint16_t alignment = channels * sizeof(float);
		const double requestedFrames = duration * rate;
		if (!std::isfinite(requestedFrames) || requestedFrames < 0.5 ||
			requestedFrames > kMaxLiveAudioBytes / alignment || sourceFrames != source.sampleFrames)
			throw std::runtime_error("The Live audio range has an invalid sample count.");
		const auto totalFrames = static_cast<uint32_t>(std::llround(requestedFrames));
		const uint32_t dataSize = totalFrames * alignment;
		const uint32_t riffSize = 36 + dataSize, fmtSize = 16, byteRate = rate * alignment;
		const uint16_t format = 3, bits = 32; // IEEE float PCM

		std::ofstream wav(path, std::ios::binary | std::ios::trunc);
		auto write = [&](const auto& value) {
			wav.write(reinterpret_cast<const char*>(&value), sizeof(value));
		};
		wav.write("RIFF", 4);
		write(riffSize);
		wav.write("WAVEfmt ", 8);
		write(fmtSize);
		write(format);
		write(channels);
		write(rate);
		write(byteRate);
		write(alignment);
		write(bits);
		wav.write("data", 4);
		write(dataSize);

		constexpr uint32_t blockFrames = 4096;
		std::vector<float> block(blockFrames * channels);
		double sourceAtStart = LiveSourceFrame(source, start);
		const double nearestSourceFrame = std::round(sourceAtStart);
		if (std::abs(sourceAtStart - nearestSourceFrame) < 1e-7)
			sourceAtStart = nearestSourceFrame;
		const double from = (source.timelineStartSeconds - start) * rate;
		const double until = (source.timelineEndSeconds - start) * rate;
		for (uint32_t frame = 0; frame < totalFrames;)
		{
			if (cancel.load(std::memory_order_acquire)) throw std::runtime_error("Recording cancelled.");
			const uint32_t count = (std::min)(totalFrames - frame, blockFrames);
			std::fill_n(block.begin(), count * channels, 0.0f);
			for (uint32_t index = 0; index < count; ++index)
			{
				const uint32_t outputFrame = frame + index;
				if (outputFrame + 1e-7 < from || outputFrame + 1e-7 >= until) continue;
				double position = (std::max)(0.0, sourceAtStart + outputFrame * source.clipRate);
				if (source.loop) position = std::fmod(position, static_cast<double>(sourceFrames));
				if (position >= sourceFrames) continue;
				const auto current = static_cast<size_t>(position);
				const auto next = current + 1 < sourceFrames ? current + 1 : (source.loop ? 0 : current);
				const float fraction = static_cast<float>(position - current);
				for (uint16_t ch = 0; ch < channels; ++ch)
				{
					const float a = audio.pcm[current * channels + ch], b = audio.pcm[next * channels + ch];
					block[index * channels + ch] = fraction == 0.0f ? a : a + (b - a) * fraction;
				}
			}
			wav.write(reinterpret_cast<const char*>(block.data()), count * alignment);
			if (!wav) break;
			frame += count;
		}
		wav.close();
		if (!wav) throw std::runtime_error("Could not write aligned Live audio.");
	}
}
