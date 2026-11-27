// SPDX-License-Identifier: MIT
#pragma once

#include "../include/GakuAutoToolsRegistry.h"
#include "../include/GakuPlugin.h"
#include "../include/GakuPluginMetadata.h"
#include "CommonUtils.hpp"
#include "Config.hpp"
#include "GkJsonLite.hpp"
#include "VideoExporterWebPanel.hpp"
#include "VideoRecorder.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace VideoExporter::autotools
{
	inline constexpr const char* kOwnerPluginId = "videoexporter";
	inline constexpr const char* kToolStatus = "video.status";
	inline constexpr const char* kToolStart = "video.start";
	inline constexpr const char* kToolStop = "video.stop";

	inline bool ParseResolutionString(std::string_view raw, uint32_t& outW, uint32_t& outH) noexcept
	{
		auto trim = [](std::string_view sv) -> std::string_view {
			while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
			while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
			return sv;
		};
		std::string lower;
		const std::string_view trimmed = trim(raw);
		if (trimmed.empty()) return false;
		lower.reserve(trimmed.size());
		for (const unsigned char ch : trimmed)
		{
			lower.push_back(static_cast<char>(std::tolower(ch)));
		}

		if (lower == "4k" || lower == "2160p" || lower == "uhd")
		{
			outW = 3840u;
			outH = 2160u;
			return true;
		}
		if (lower == "1440p" || lower == "2k" || lower == "qhd")
		{
			outW = 2560u;
			outH = 1440u;
			return true;
		}
		if (lower == "1080p" || lower == "fhd")
		{
			outW = 1920u;
			outH = 1080u;
			return true;
		}
		if (lower == "720p" || lower == "hd")
		{
			outW = 1280u;
			outH = 720u;
			return true;
		}

		const size_t xPos = lower.find('x');
		if (xPos == std::string::npos || lower.find('x', xPos + 1) != std::string::npos)
		{
			return false;
		}
		const std::string_view lhs = trim(std::string_view(lower).substr(0, xPos));
		const std::string_view rhs = trim(std::string_view(lower).substr(xPos + 1));
		if (lhs.empty() || rhs.empty()) return false;

		auto parseUint = [](std::string_view sv, uint32_t& val) -> bool {
			uint64_t acc = 0;
			for (const char c : sv)
			{
				if (c < '0' || c > '9') return false;
				acc = acc * 10u + static_cast<uint64_t>(c - '0');
				if (acc > 65536u) return false;
			}
			if (acc == 0) return false;
			val = static_cast<uint32_t>(acc);
			return true;
		};

		return parseUint(lhs, outW) && parseUint(rhs, outH);
	}

	inline bool BuildStartConfigPatch(const GakuMotion::jsonlite::Value& args,
		GakuMotion::jsonlite::Value& outPatch, bool& outHasPatch, std::string& error)
	{
		outPatch = GakuMotion::jsonlite::Value{};
		outPatch.type = GakuMotion::jsonlite::Type::Object;
		outHasPatch = false;
		error.clear();

		if (!args.IsObject())
		{
			error = "Tool arguments must be a JSON object";
			return false;
		}

		auto applyObject = [&](const GakuMotion::jsonlite::Value& obj) -> bool {
			for (const auto& kv : obj.objectMembers)
			{
				if (kv.first == "config") continue;
				if (kv.first == "resolution")
				{
					uint32_t rw = 0;
					uint32_t rh = 0;
					if (kv.second.IsString())
					{
						if (!ParseResolutionString(kv.second.stringValue, rw, rh))
						{
							error = "Invalid resolution format; expected WxH (e.g. 1920x1080) or preset (720p, 1080p, 1440p, 4k)";
							return false;
						}
					}
					else if (kv.second.IsObject())
					{
						const auto* wVal = kv.second.Find("width");
						const auto* hVal = kv.second.Find("height");
						if (!wVal || !hVal || !wVal->IsNumber() || !hVal->IsNumber() ||
							!std::isfinite(wVal->numberValue) || !std::isfinite(hVal->numberValue) ||
							wVal->numberValue <= 0.0 || hVal->numberValue <= 0.0 ||
							wVal->numberValue != std::floor(wVal->numberValue) ||
							hVal->numberValue != std::floor(hVal->numberValue))
						{
							error = "resolution object must contain positive integer width and height";
							return false;
						}
						rw = static_cast<uint32_t>(wVal->numberValue);
						rh = static_cast<uint32_t>(hVal->numberValue);
					}
					else
					{
						error = "resolution must be a string (WxH) or object ({width, height})";
						return false;
					}

					GakuMotion::jsonlite::Value wJson;
					wJson.type = GakuMotion::jsonlite::Type::Number;
					wJson.numberValue = static_cast<double>(rw);
					GakuMotion::jsonlite::Value hJson;
					hJson.type = GakuMotion::jsonlite::Type::Number;
					hJson.numberValue = static_cast<double>(rh);
					outPatch.objectMembers.emplace_back("width", std::move(wJson));
					outPatch.objectMembers.emplace_back("height", std::move(hJson));
					continue;
				}
				outPatch.objectMembers.push_back(kv);
			}
			return true;
		};

		if (const auto* cfgVal = args.Find("config"); cfgVal != nullptr && !cfgVal->IsNull())
		{
			if (!cfgVal->IsObject())
			{
				error = "config must be a JSON object";
				return false;
			}
			if (!applyObject(*cfgVal)) return false;
		}
		if (!applyObject(args)) return false;

		outHasPatch = !outPatch.objectMembers.empty();
		return true;
	}

	class Adapter
	{
	public:
		using LogFn = std::function<void(GakuLogLevel, const std::string&)>;
		using WakeFn = std::function<void()>;

		Adapter(const GakuHostApi& host, VideoRecorder& recorder, LogFn logFn = {}, WakeFn wakeFn = {})
			: host_(host), recorder_(recorder), logFn_(std::move(logFn)), wakeFn_(std::move(wakeFn))
		{
		}

		~Adapter()
		{
			Shutdown();
		}

		Adapter(const Adapter&) = delete;
		Adapter& operator=(const Adapter&) = delete;

		void TryConnect()
		{
			if (shuttingDown_.load(std::memory_order_acquire) ||
				connected_.load(std::memory_order_acquire) ||
				permanentlyUnavailable_.load(std::memory_order_acquire))
			{
				return;
			}

			std::lock_guard<std::mutex> lock(mutex_);
			if (shuttingDown_.load(std::memory_order_acquire) ||
				connected_.load(std::memory_order_acquire) ||
				permanentlyUnavailable_.load(std::memory_order_acquire))
			{
				return;
			}
			if (!host_.queryService) return;

			GakuAutoToolsRegistryV1 reg{};
			const GakuStatus st = host_.queryService(
				host_.hostContext,
				GAKU_SERVICE_AUTOTOOLS_REGISTRY,
				GAKU_AUTOTOOLS_REGISTRY_VERSION,
				sizeof(reg),
				&reg);
			if (st != GAKU_OK)
			{
				if (IsAutoToolsPluginUnavailableLocked())
				{
					permanentlyUnavailable_.store(true, std::memory_order_release);
				}
				return;
			}

			if (reg.abiVersion != GAKU_AUTOTOOLS_REGISTRY_VERSION ||
				reg.structSize < sizeof(GakuAutoToolsRegistryV1) ||
				!reg.registerTool)
			{
				if (!invalidTableLogged_)
				{
					invalidTableLogged_ = true;
					Log(GAKU_LOG_WARNING, "[VideoExporter] gakuautotools.registry/v1 table is invalid; skipping tool registration.");
				}
				return;
			}

			const GakuAutoToolsToolDescV1 descs[] = {
				MakeToolDesc(
					kToolStatus,
					"Get current VideoExporter recorder status, config, live service availability, and FFmpeg probe state.",
					"{}",
					&Adapter::InvokeStatus),
				MakeToolDesc(
					kToolStart,
					"Start VideoExporter recording using current config with optional overrides (fps, width, height, resolution, outputDir, recordingMode, codec, etc.).",
					R"({"type":"object","properties":{"fps":{"type":"integer","minimum":1,"maximum":240},"width":{"type":"integer","minimum":64,"maximum":4096},"height":{"type":"integer","minimum":64,"maximum":4096},"resolution":{"oneOf":[{"type":"string"},{"type":"object","properties":{"width":{"type":"integer"},"height":{"type":"integer"}}}]},"outputDir":{"type":"string"},"recordingMode":{"type":"string","enum":["lockstep_full","lockstep_range","freerun"]},"rangeStartSeconds":{"type":"number","minimum":0},"rangeEndSeconds":{"type":"number"},"codec":{"type":"string"},"pixelFormat":{"type":"string"},"alphaMode":{"type":"string"},"crf":{"type":"integer","minimum":14,"maximum":28},"muxAudio":{"type":"boolean"},"bakeAudioEffects":{"type":"boolean"},"config":{"type":"object"}}})",
					&Adapter::InvokeStart),
				MakeToolDesc(
					kToolStop,
					"Stop active VideoExporter recording and return current status and output path.",
					R"({"type":"object","properties":{"wait":{"type":"boolean"},"timeoutMs":{"type":"integer","minimum":0,"maximum":60000}}})",
					&Adapter::InvokeStop),
			};

			size_t registeredCount = 0;
			GakuStatus regErr = GAKU_OK;
			for (const auto& desc : descs)
			{
				regErr = reg.registerTool(reg.context, &desc);
				if (regErr != GAKU_OK)
				{
					break;
				}
				++registeredCount;
			}

			if (regErr != GAKU_OK)
			{
				UnregisterToolsLocked(reg, registeredCount, descs);
				if (!regFailureLogged_)
				{
					regFailureLogged_ = true;
					Log(GAKU_LOG_WARNING,
						"[VideoExporter] Failed to register tools with gakuautotools.registry/v1 (status=" +
						std::to_string(regErr) + ").");
				}
				return;
			}

			registry_ = reg;
			connected_.store(true, std::memory_order_release);
			Log(GAKU_LOG_INFO, "[VideoExporter] Registered video.status, video.start, video.stop with gakuautotools.registry/v1.");
		}

		void OnTick()
		{
			if (shuttingDown_.load(std::memory_order_acquire) ||
				connected_.load(std::memory_order_acquire) ||
				permanentlyUnavailable_.load(std::memory_order_acquire))
			{
				return;
			}
			const uint32_t tick = retryTickCounter_.fetch_add(1, std::memory_order_relaxed);
			if (tick < kInitialTickRetries || (tick % kTickRetryInterval) == 0)
			{
				TryConnect();
			}
		}

		void Shutdown()
		{
			shuttingDown_.store(true, std::memory_order_release);
			{
				std::lock_guard<std::mutex> lock(mutex_);
				if (connected_.exchange(false, std::memory_order_acq_rel))
				{
					if (registry_.unregisterOwner)
					{
						registry_.unregisterOwner(registry_.context, kOwnerPluginId);
					}
					else if (registry_.unregisterTool)
					{
						registry_.unregisterTool(registry_.context, kToolStatus);
						registry_.unregisterTool(registry_.context, kToolStart);
						registry_.unregisterTool(registry_.context, kToolStop);
					}
				}
				registry_ = {};
			}

			const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
			while (activeCalls_.load(std::memory_order_acquire) > 0 &&
				std::chrono::steady_clock::now() < deadline)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		}

		bool IsConnected() const noexcept
		{
			return connected_.load(std::memory_order_acquire);
		}

		bool IsPermanentlyUnavailable() const noexcept
		{
			return permanentlyUnavailable_.load(std::memory_order_acquire);
		}

	private:
		static constexpr uint32_t kInitialTickRetries = 8u;
		static constexpr uint32_t kTickRetryInterval = 60u;

		struct ActiveCallGuard
		{
			Adapter* self{nullptr};
			bool entered{false};

			explicit ActiveCallGuard(Adapter* adapter) noexcept
				: self(adapter)
			{
				if (!self) return;
				self->activeCalls_.fetch_add(1, std::memory_order_acq_rel);
				if (self->shuttingDown_.load(std::memory_order_acquire))
				{
					self->activeCalls_.fetch_sub(1, std::memory_order_acq_rel);
					return;
				}
				entered = true;
			}

			~ActiveCallGuard()
			{
				if (entered && self)
				{
					self->activeCalls_.fetch_sub(1, std::memory_order_acq_rel);
				}
			}
		};

		GakuAutoToolsToolDescV1 MakeToolDesc(
			const char* name,
			const char* description,
			const char* inputSchemaJson,
			GakuAutoToolsInvokeFn invokeFn) noexcept
		{
			GakuAutoToolsToolDescV1 desc{};
			desc.abiVersion = GAKU_AUTOTOOLS_REGISTRY_VERSION;
			desc.structSize = sizeof(GakuAutoToolsToolDescV1);
			desc.ownerPluginId = kOwnerPluginId;
			desc.name = name;
			desc.description = description;
			desc.inputSchemaJson = inputSchemaJson;
			desc.executionThread = GAKU_AUTOTOOLS_THREAD_ANY;
			desc.reserved = 0u;
			desc.invoke = invokeFn;
			desc.userData = this;
			return desc;
		}

		void Log(GakuLogLevel level, const std::string& msg) const
		{
			if (logFn_) logFn_(level, msg);
		}

		bool IsAutoToolsPluginUnavailableLocked() const
		{
			if (!host_.queryService) return false;
			GakuPluginsServiceV1 plugins{};
			const GakuStatus st = host_.queryService(
				host_.hostContext,
				GAKU_SERVICE_PLUGINS,
				GAKU_PLUGINS_SERVICE_VERSION,
				sizeof(plugins),
				&plugins);
			if (st != GAKU_OK ||
				plugins.abiVersion != GAKU_PLUGINS_SERVICE_VERSION ||
				plugins.structSize < sizeof(GakuPluginsServiceV1) ||
				!plugins.findPlugin)
			{
				return false;
			}
			GakuPluginSummaryV1 summary{};
			if (plugins.findPlugin("gakuautotools", sizeof(summary), &summary) != GAKU_OK)
			{
				return false;
			}
			if (summary.abiVersion != GAKU_PLUGINS_SERVICE_VERSION ||
				summary.structSize < sizeof(GakuPluginSummaryV1))
			{
				return false;
			}
			return summary.state == GAKU_PLUGIN_STATE_NOT_FOUND ||
				summary.state == GAKU_PLUGIN_STATE_DISABLED ||
				summary.state == GAKU_PLUGIN_STATE_DEPENDENCY_ERROR ||
				summary.state == GAKU_PLUGIN_STATE_INCOMPATIBLE ||
				summary.state == GAKU_PLUGIN_STATE_FAILED;
		}

		static void UnregisterToolsLocked(const GakuAutoToolsRegistryV1& reg, size_t count, const GakuAutoToolsToolDescV1* descs)
		{
			if (reg.unregisterOwner)
			{
				reg.unregisterOwner(reg.context, kOwnerPluginId);
				return;
			}
			if (reg.unregisterTool)
			{
				for (size_t i = 0; i < count; ++i)
				{
					reg.unregisterTool(reg.context, descs[i].name);
				}
			}
		}

		static GakuStatus WriteJsonResponse(const std::string& response,
			uint32_t responseCapacity, char* responseJson, uint32_t* requiredBytes) noexcept
		{
			if (!requiredBytes) return GAKU_E_INVALID_ARGUMENT;
			const uint64_t needed = static_cast<uint64_t>(response.size()) + 1ull;
			if (needed > 0xFFFFFFFFull) return GAKU_E_LIMIT;
			*requiredBytes = static_cast<uint32_t>(needed);
			if (!responseJson || responseCapacity < needed) return GAKU_E_SIZE;
			std::memcpy(responseJson, response.c_str(), static_cast<size_t>(needed));
			return GAKU_OK;
		}

		bool TryConsumePendingRetry(const char* toolName, const char* argsJson, std::string& outResponse)
		{
			const std::string keyArgs = argsJson ? argsJson : "";
			std::lock_guard<std::mutex> lock(retryCacheMutex_);
			if (!pendingRetry_.valid) return false;
			if (std::chrono::steady_clock::now() - pendingRetry_.createdAt > std::chrono::seconds(5))
			{
				pendingRetry_ = {};
				return false;
			}
			if (pendingRetry_.toolName == toolName && pendingRetry_.argsJson == keyArgs)
			{
				outResponse = std::move(pendingRetry_.responseJson);
				pendingRetry_ = {};
				return true;
			}
			return false;
		}

		GakuStatus FinishInvocation(const char* toolName, const char* argsJson, const std::string& response,
			uint32_t responseCapacity, char* responseJson, uint32_t* requiredBytes)
		{
			const GakuStatus st = WriteJsonResponse(response, responseCapacity, responseJson, requiredBytes);
			if (st == GAKU_E_SIZE)
			{
				std::lock_guard<std::mutex> lock(retryCacheMutex_);
				pendingRetry_.valid = true;
				pendingRetry_.toolName = toolName ? toolName : "";
				pendingRetry_.argsJson = argsJson ? argsJson : "";
				pendingRetry_.responseJson = response;
				pendingRetry_.createdAt = std::chrono::steady_clock::now();
			}
			return st;
		}

		static std::string MakeErrorJson(const std::string& error, const RecorderStatusSnapshot* status = nullptr)
		{
			std::string out = "{\"ok\":false,\"error\":" + util::JString(error);
			if (status)
			{
				out += ",\"outputPath\":" + util::JString(status->lastOutputPath);
				out += ",\"status\":" + webpanel::Bridge::StatusToJson(*status);
			}
			out += "}";
			return out;
		}

		static bool ParseArgsObject(const char* argsJson, GakuMotion::jsonlite::Value& outArgs, std::string& error)
		{
			outArgs = GakuMotion::jsonlite::Value{};
			outArgs.type = GakuMotion::jsonlite::Type::Object;
			if (!argsJson || argsJson[0] == '\0') return true;
			if (!GakuMotion::jsonlite::ParseText(argsJson, outArgs, error))
			{
				error = "Malformed arguments JSON: " + error;
				return false;
			}
			if (!outArgs.IsObject())
			{
				error = "Tool arguments must be a JSON object";
				return false;
			}
			return true;
		}

		static GakuStatus InvokeStatus(void* userData, const char* argsJson,
			uint32_t responseCapacity, char* responseJson, uint32_t* requiredBytes)
		{
			auto* self = static_cast<Adapter*>(userData);
			if (!self) return GAKU_E_UNAVAILABLE;
			ActiveCallGuard guard(self);
			if (!guard.entered)
			{
				return WriteJsonResponse(MakeErrorJson("VideoExporter plugin is shutting down"),
					responseCapacity, responseJson, requiredBytes);
			}
			try
			{
				std::string cached;
				if (self->TryConsumePendingRetry(kToolStatus, argsJson, cached))
				{
					return self->FinishInvocation(kToolStatus, argsJson, cached, responseCapacity, responseJson, requiredBytes);
				}
				const RecorderStatusSnapshot status = self->recorder_.GetStatus();
				const std::string body = "{\"ok\":true," +
					webpanel::Bridge::BuildRecorderStateFieldsJson(self->recorder_, status) + "}";
				return self->FinishInvocation(kToolStatus, argsJson, body, responseCapacity, responseJson, requiredBytes);
			}
			catch (...)
			{
				return WriteJsonResponse(MakeErrorJson("Unhandled exception in video.status"),
					responseCapacity, responseJson, requiredBytes);
			}
		}

		static GakuStatus InvokeStart(void* userData, const char* argsJson,
			uint32_t responseCapacity, char* responseJson, uint32_t* requiredBytes)
		{
			auto* self = static_cast<Adapter*>(userData);
			if (!self) return GAKU_E_UNAVAILABLE;
			ActiveCallGuard guard(self);
			if (!guard.entered)
			{
				return WriteJsonResponse(MakeErrorJson("VideoExporter plugin is shutting down"),
					responseCapacity, responseJson, requiredBytes);
			}
			try
			{
				std::string cached;
				if (self->TryConsumePendingRetry(kToolStart, argsJson, cached))
				{
					return self->FinishInvocation(kToolStart, argsJson, cached, responseCapacity, responseJson, requiredBytes);
				}

				GakuMotion::jsonlite::Value args;
				std::string err;
				if (!ParseArgsObject(argsJson, args, err))
				{
					return self->FinishInvocation(kToolStart, argsJson, MakeErrorJson(err),
						responseCapacity, responseJson, requiredBytes);
				}

				GakuMotion::jsonlite::Value patch;
				bool hasPatch = false;
				if (!BuildStartConfigPatch(args, patch, hasPatch, err))
				{
					const auto st = self->recorder_.GetStatus();
					return self->FinishInvocation(kToolStart, argsJson, MakeErrorJson(err, &st),
						responseCapacity, responseJson, requiredBytes);
				}
				if (hasPatch && !self->recorder_.UpdateConfig(patch, err))
				{
					const auto st = self->recorder_.GetStatus();
					return self->FinishInvocation(kToolStart, argsJson, MakeErrorJson(err, &st),
						responseCapacity, responseJson, requiredBytes);
				}
				if (!self->recorder_.RequestStart(err))
				{
					const auto st = self->recorder_.GetStatus();
					return self->FinishInvocation(kToolStart, argsJson, MakeErrorJson(err, &st),
						responseCapacity, responseJson, requiredBytes);
				}

				const RecorderConfig cfg = self->recorder_.GetConfig();
				const RecorderStatusSnapshot status = self->recorder_.GetStatus();
				const std::string body = "{\"ok\":true,\"started\":true,\"config\":" + ConfigToJson(cfg) +
					",\"status\":" + webpanel::Bridge::StatusToJson(status) + "}";
				return self->FinishInvocation(kToolStart, argsJson, body, responseCapacity, responseJson, requiredBytes);
			}
			catch (...)
			{
				return WriteJsonResponse(MakeErrorJson("Unhandled exception in video.start"),
					responseCapacity, responseJson, requiredBytes);
			}
		}

		static GakuStatus InvokeStop(void* userData, const char* argsJson,
			uint32_t responseCapacity, char* responseJson, uint32_t* requiredBytes)
		{
			auto* self = static_cast<Adapter*>(userData);
			if (!self) return GAKU_E_UNAVAILABLE;
			ActiveCallGuard guard(self);
			if (!guard.entered)
			{
				return WriteJsonResponse(MakeErrorJson("VideoExporter plugin is shutting down"),
					responseCapacity, responseJson, requiredBytes);
			}
			try
			{
				std::string cached;
				if (self->TryConsumePendingRetry(kToolStop, argsJson, cached))
				{
					return self->FinishInvocation(kToolStop, argsJson, cached, responseCapacity, responseJson, requiredBytes);
				}

				GakuMotion::jsonlite::Value args;
				std::string err;
				if (!ParseArgsObject(argsJson, args, err))
				{
					return self->FinishInvocation(kToolStop, argsJson, MakeErrorJson(err),
						responseCapacity, responseJson, requiredBytes);
				}

				bool wait = false;
				int64_t timeoutMs = 15000;
				if (const auto* wVal = args.Find("wait"); wVal != nullptr)
				{
					if (!wVal->IsBool())
					{
						return self->FinishInvocation(kToolStop, argsJson, MakeErrorJson("wait must be a boolean"),
							responseCapacity, responseJson, requiredBytes);
					}
					wait = wVal->boolValue;
				}
				if (const auto* tVal = args.Find("timeoutMs"); tVal != nullptr)
				{
					if (!tVal->IsNumber() || !std::isfinite(tVal->numberValue) ||
						tVal->numberValue < 0.0 || tVal->numberValue != std::floor(tVal->numberValue))
					{
						return self->FinishInvocation(kToolStop, argsJson, MakeErrorJson("timeoutMs must be a non-negative integer"),
							responseCapacity, responseJson, requiredBytes);
					}
					timeoutMs = std::clamp<int64_t>(static_cast<int64_t>(tVal->numberValue), 0, 60000);
				}

				if (!self->recorder_.RequestStop(err))
				{
					const auto st = self->recorder_.GetStatus();
					return self->FinishInvocation(kToolStop, argsJson, MakeErrorJson(err, &st),
						responseCapacity, responseJson, requiredBytes);
				}

				if (self->wakeFn_)
				{
					self->wakeFn_();
				}

				if (wait && timeoutMs > 0)
				{
					const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
					while (!self->shuttingDown_.load(std::memory_order_acquire))
					{
						if (!self->recorder_.IsBusy()) break;
						if (std::chrono::steady_clock::now() >= deadline) break;
						std::this_thread::sleep_for(std::chrono::milliseconds(25));
					}
				}

				const RecorderStatusSnapshot status = self->recorder_.GetStatus();
				const std::string body = "{\"ok\":true,\"stopping\":" + util::JBool(status.busy) +
					",\"outputPath\":" + util::JString(status.lastOutputPath) +
					",\"status\":" + webpanel::Bridge::StatusToJson(status) + "}";
				return self->FinishInvocation(kToolStop, argsJson, body, responseCapacity, responseJson, requiredBytes);
			}
			catch (...)
			{
				return WriteJsonResponse(MakeErrorJson("Unhandled exception in video.stop"),
					responseCapacity, responseJson, requiredBytes);
			}
		}

		struct PendingRetryEntry
		{
			bool valid{false};
			std::string toolName;
			std::string argsJson;
			std::string responseJson;
			std::chrono::steady_clock::time_point createdAt{};
		};

		GakuHostApi host_{};
		VideoRecorder& recorder_;
		LogFn logFn_;
		WakeFn wakeFn_;

		mutable std::mutex mutex_;
		mutable std::mutex retryCacheMutex_;
		PendingRetryEntry pendingRetry_;
		GakuAutoToolsRegistryV1 registry_{};
		std::atomic<bool> connected_{false};
		std::atomic<bool> permanentlyUnavailable_{false};
		std::atomic<bool> shuttingDown_{false};
		std::atomic<uint32_t> retryTickCounter_{0};
		std::atomic<uint32_t> activeCalls_{0};
		bool invalidTableLogged_{false};
		bool regFailureLogged_{false};
	};
} // namespace VideoExporter::autotools
