// SPDX-License-Identifier: MIT
#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <type_traits>
#include <vector>

namespace VideoExporter
{
	struct NativeLiveSnapshot
	{
		double timeSeconds{0.0};
		double durationSeconds{0.0};
	};

	struct NativeLiveFrameRange
	{
		double startSeconds{};
		double endSeconds{};
		uint32_t fps{};

		uint64_t FrameCount() const noexcept
		{
			const double frames = (endSeconds - startSeconds) * fps;
			if (!std::isfinite(frames) || startSeconds < 0.0 || frames <= 0.0 ||
				frames >= static_cast<double>((std::numeric_limits<uint64_t>::max)()))
				return 0;

			// Keep exact n-frame intervals on the same grid when endpoint
			// subtraction lands just above an integer due to floating point.
			const double nearest = std::round(frames);
			const double tolerance = 4.0 * std::numeric_limits<double>::epsilon() * endSeconds * fps;
			const double count = std::abs(frames - nearest) <= tolerance ? nearest : std::ceil(frames);
			return static_cast<uint64_t>((std::max)(1.0, count));
		}

		bool MatchesStart(double seconds) const noexcept
		{
			const double seek = static_cast<float>(startSeconds);
			const double tolerance = (std::min)(0.02 / fps, std::abs(seek - startSeconds) + 1e-7);
			return seconds < endSeconds && std::abs(seconds - startSeconds) <= tolerance;
		}
	};

	// All managed calls and session mutations run on the Unity main thread.
	// The desktop and automation threads may read the last published snapshot.
	class NativeLiveClock
	{
	public:
		struct RenderedFrame
		{
			uint64_t unityFrame{0};
			double seconds{0.0};
		};

		enum class FrameStatus { Ready, Wait, Ended, Error };

		enum class CameraPushPhase { BeforeSeek, DuringSeek, AfterSeek };

		struct CameraPushSample
		{
			uint64_t serial{};
			RenderedFrame frame{};
			int cameraId{};
			CameraPushPhase phase{};
		};

		// This correlates a camera submission with a capture. It does not certify visual readiness.
		static bool CameraPushMatchesCapture(const CameraPushSample& push, const RenderedFrame& capture,
			int cameraId) noexcept
		{
			return push.serial != 0 && push.phase == CameraPushPhase::AfterSeek &&
				cameraId != 0 && push.cameraId == cameraId && capture.unityFrame != 0 &&
				push.frame.unityFrame == capture.unityFrame && std::isfinite(capture.seconds) &&
				push.frame.seconds == capture.seconds;
		}

		static bool IsFirstFrameAtTarget(const NativeLiveFrameRange& range, uint64_t seekFrame,
			const RenderedFrame& frame) noexcept
		{
			return seekFrame != 0 && frame.unityFrame == seekFrame && range.MatchesStart(frame.seconds);
		}

		static bool FirstOffscreenFrameMatches(const RenderedFrame& expected, const RenderedFrame& actual,
			uint64_t screenshotFrame) noexcept
		{
			return screenshotFrame != 0 && screenshotFrame == expected.unityFrame &&
				actual.unityFrame == expected.unityFrame && std::isfinite(expected.seconds) &&
				actual.seconds == expected.seconds;
		}

		struct PlaybackEndFlags
		{
			bool started{};
			bool ended{};
			bool paused{};
			bool skipped{};
		};

		static bool CanFinishAfterLiveEnd(const RenderedFrame& previous, const RenderedFrame& stopped,
			double step, const PlaybackEndFlags& flags) noexcept
		{
			if (!flags.started || !flags.ended || flags.paused || flags.skipped || previous.unityFrame == 0 ||
				stopped.unityFrame <= previous.unityFrame || stopped.unityFrame - previous.unityFrame != 1 ||
				!std::isfinite(step) || step <= 0.0)
				return false;
			// The stopped director may hold the last time or take one more fixed step.
			const double advance = stopped.seconds - previous.seconds;
			const double tolerance = step * 0.05 + 0.00001;
			return std::isfinite(advance) && advance >= -tolerance && advance <= step + tolerance;
		}

		NativeLiveSnapshot GetSnapshot() const
		{
			std::lock_guard<std::mutex> lock(snapshotMutex_);
			return snapshot_;
		}

		void Refresh(HMODULE assembly)
		{
			if (!assembly || presenterHandle_) return;
			const auto now = std::chrono::steady_clock::now();
			if (now < nextProbe_) return;
			nextProbe_ = now + std::chrono::milliseconds(350);
			if (!ready_) ready_ = Bind(assembly);
			if (!ready_) return;
			Target target{};
			FindPlayingLive(target);
			Publish({target.seconds, target.duration});
		}

		void* ResolveCameraLateUpdate(HMODULE assembly)
		{
			if (!assembly || !ready_ || !getMainCamera_ || !getInstanceId_) return nullptr;
			// Use the same reflected Cinemachine package as the host camera observer.
			void* brain = api_.Class("Cinemachine", "Cinemachine", "CinemachineBrain");
			if (!brain) return nullptr;
			const void* lateUpdate = api_.NonGenericMethod(brain, "LateUpdate", 0);
			const void* outputCamera = api_.findMethod(brain, "get_OutputCamera", 0);
			if (!lateUpdate || !outputCamera) return nullptr;

			uint32_t (*flags)(const void*, uint32_t*){};
			const void* (*resultType)(const void*){};
			int (*typeKind)(const void*){};
			if (!Il2CppApi::Load(assembly, flags, "il2cpp_method_get_flags") ||
				!Il2CppApi::Load(assembly, resultType, "il2cpp_method_get_return_type") ||
				!Il2CppApi::Load(assembly, typeKind, "il2cpp_type_get_type"))
				return nullptr;
			uint32_t implementationFlags{};
			constexpr uint32_t kStatic = 0x10;
			constexpr int kVoid = 0x01;
			const void* type = resultType(lateUpdate);
			if (!type || typeKind(type) != kVoid || (flags(lateUpdate, &implementationFlags) & kStatic))
				return nullptr;

			// MethodInfo begins with the native method pointer on this IL2CPP ABI.
			void* entry = nullptr;
			std::memcpy(&entry, lateUpdate, sizeof(entry));
			MEMORY_BASIC_INFORMATION region{};
			if (!entry || !VirtualQuery(entry, &region, sizeof(region)) ||
				region.AllocationBase != assembly || region.State != MEM_COMMIT ||
				(region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
				!(region.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
				return nullptr;
			getBrainOutputCamera_ = outputCamera;
			return entry;
		}

		bool Begin(const NativeLiveFrameRange& range, std::string& error)
		{
			Target target{};
			if (!ready_ || !FindPlayingLive(target) || range.FrameCount() == 0 ||
				range.endSeconds > target.duration)
			{
				error = "The requested range is unavailable in the playing 3D Live.";
				return false;
			}

			float timeScale{};
			int unityFrame{};
			previousCaptureDelta_ = getCaptureDelta_();
			if (!Read(getTimeScale_, nullptr, timeScale) || timeScale != 1.0f || previousCaptureDelta_ != 0.0f ||
				!Read(getFrameCount_, nullptr, unityFrame) || unityFrame <= 0)
			{
				error = "Native Live lockstep requires Unity timeScale 1 and an available capture clock.";
				return false;
			}
			step_ = 1.0f / static_cast<float>(range.fps);
			presenterHandle_ = api_.newHandle(target.presenter, false);
			directorHandle_ = api_.newHandle(target.director, false);
			if (!presenterHandle_ || !directorHandle_ || !SetDirectorModes(target) || !SetMovieModes(target))
			{
				error = "Could not switch the Live directors and movie players to GameTime.";
				End();
				return false;
			}
			BindSessionEnd(target.presenter);
			setCaptureDelta_(step_);
			captureDeltaAcquired_ = (HasCaptureDelta());
			if (!captureDeltaAcquired_)
			{
				setCaptureDelta_(previousCaptureDelta_);
				error = "Unity rejected the fixed Live capture delta.";
				End();
				return false;
			}

			// The first eligible Brain LateUpdate runs after DirectorUpdate, with
			// Unity already using the capture delta. Its original commits the camera.
			range_ = range;
			cameraPush_ = {};
			beginFrame_ = static_cast<uint64_t>(unityFrame);
			seekFrame_ = 0;
			previousFrame_ = {};
			hasPreviousFrame_ = false;
			sessionReady_ = false;
			seekPending_ = true;
			seekWaitTicks_ = 0;
			Publish({range_.startSeconds, target.duration});
			return true;
		}

		// OnTick can still run if the main camera's LateUpdate is unavailable.
		bool StartTimedOut() noexcept
		{
			return seekPending_ && ++seekWaitTicks_ > 30;
		}

		// Before the main camera Brain's own LateUpdate, after the normal timeline tick.
		bool PrepareBeforeCameraLateUpdate(void* brain, std::string& error, std::string& trace)
		{
			if (!seekPending_ || seeking_) return true;
			void* camera = nullptr;
			void* output = nullptr;
			bool active{};
			if (!brain || !Invoke(getMainCamera_, nullptr, nullptr, &camera) || !Alive(camera) ||
				!Invoke(getBrainOutputCamera_, brain, nullptr, &output) || output != camera ||
				!Read(isActive_, brain, active) || !active)
				return true;
			int unityFrame{};
			float gameDelta{};
			if (!Read(getFrameCount_, nullptr, unityFrame) || unityFrame <= 0 ||
				static_cast<uint64_t>(unityFrame) <= beginFrame_ ||
				!Read(getDeltaTime_, nullptr, gameDelta) || !MatchesStep(gameDelta) || !HasCaptureDelta())
				return true;

			// The DMM 2026-11-08 dump shows set_TimelineTime seeks the master,
			// evaluates it and resets the actor. Subsequent frames use the game
			// graphs' normal GameTime tick. MotionDefinePlayerTimelineTrackLayerBehaviour.ProcessFrame
			// passes the native duration to the actor graph that runs Swing.
			void* presenter = GetHandle(presenterHandle_);
			void* director = GetHandle(directorHandle_);
			float start = static_cast<float>(range_.startSeconds);
			void* args[] = {&start};
			// Any nested render during the seek must leave the first frame uncommitted.
			const std::string before = DescribeFrame("before-seek");
			seeking_ = true;
			const bool sought = Alive(presenter) && Alive(director) &&
				Master(Controller(presenter)) == director && Invoke(setTimelineTime_, presenter, args);
			seeking_ = false;
			double actual{};
			const bool pinned = sought && Read(getDirectorTime_, director, actual) && range_.MatchesStart(actual);
			if (pinned)
			{
				seekPending_ = false;
				seekFrame_ = static_cast<uint64_t>(unityFrame);
				sessionReady_ = true;
			}
			try
			{
				trace = before + " seekSource=cinemachine-late-update\n" + DescribeFrame("after-seek");
			}
			catch (...) {} // Diagnostic allocations must not repeat a seek.
			if (!pinned) error = "Could not pin the Native Live timeline to the requested first frame.";
			return pinned;
		}

		FrameStatus GetRenderedFrame(RenderedFrame& out, std::string& error)
		{
			if (!sessionReady_) return FrameStatus::Wait;
			void* presenter = GetHandle(presenterHandle_);
			void* director = GetHandle(directorHandle_);
			int state{-1}, mode{-1}, unityFrame{};
			double seconds = std::numeric_limits<double>::quiet_NaN();
			float gameDelta = std::numeric_limits<float>::quiet_NaN();
			const bool sameDirector = Alive(presenter) && Alive(director) && Master(Controller(presenter)) == director;
			const bool directorReadable = sameDirector && Read(getDirectorState_, director, state) &&
				Read(getDirectorMode_, director, mode) && Read(getDirectorTime_, director, seconds) && std::isfinite(seconds);
			const bool clockReadable = Read(getFrameCount_, nullptr, unityFrame) && unityFrame > 0 &&
				Read(getDeltaTime_, nullptr, gameDelta);
			const bool fixedStep = clockReadable && HasCaptureDelta() && MatchesStep(gameDelta);
			if (!directorReadable || mode != kGameTime || !fixedStep || state != kPlaying)
			{
				PlaybackEndFlags flags{};
				const bool hasEndFlags = sameDirector && ReadSessionEnd(presenter, flags);
				if (directorReadable && mode == kGameTime && fixedStep && state == kPaused && hasEndFlags && hasPreviousFrame_)
				{
					out = {static_cast<uint64_t>(unityFrame), seconds};
					if (flags.started && flags.ended && !flags.paused && !flags.skipped &&
						out.unityFrame == previousFrame_.unityFrame)
						return FrameStatus::Wait;
					if (CanFinishAfterLiveEnd(previousFrame_, out, step_, flags)) return FrameStatus::Ended;
				}
				error = "The playing Live or its capture clock changed during recording."
					" (sameDirector=" + std::to_string(sameDirector) + ", state=" + std::to_string(state) +
					", mode=" + std::to_string(mode) + ", unityFrame=" + std::to_string(unityFrame) +
					", timeline=" + std::to_string(seconds) + ", delta=" + std::to_string(gameDelta) +
					", expectedDelta=" + std::to_string(step_) + ", fixedStep=" + std::to_string(fixedStep) +
					", endObserverBound=" + std::to_string(liveOwnerHandle_ && livePlayerHandle_ && liveExecutionHandle_) +
					", endFlags=" + (hasEndFlags ? DescribeEndFlags(flags) : "unavailable") + ").";
				return FrameStatus::Error;
			}

			const auto frame = static_cast<uint64_t>(unityFrame);
			if (hasPreviousFrame_ && frame == previousFrame_.unityFrame) return FrameStatus::Wait;
			if (hasPreviousFrame_)
			{
				const double expected = range_.startSeconds + static_cast<double>(frame - seekFrame_) * step_;
				if (frame != previousFrame_.unityFrame + 1 || seconds >= range_.endSeconds ||
					!MatchesStep(seconds - previousFrame_.seconds) || std::abs(seconds - expected) > StepTolerance())
				{
					error = "Live lockstep lost frame continuity at Unity frame " + std::to_string(frame) +
						" (timeline delta " + std::to_string(seconds - previousFrame_.seconds) + ").";
					return FrameStatus::Error;
				}
			}
			else
			{
				const RenderedFrame first{frame, seconds};
				if (!IsFirstFrameAtTarget(range_, seekFrame_, first))
				{
					error = "The first rendered Live frame missed the requested timeline start (director " +
						std::to_string(seconds) + ", start " + std::to_string(range_.startSeconds) + ", step " +
						std::to_string(step_) + ").";
					return FrameStatus::Error;
				}
				void* camera = nullptr;
				int cameraId{};
				if (!Invoke(getMainCamera_, nullptr, nullptr, &camera) || !Alive(camera) ||
					!Read(getInstanceId_, camera, cameraId) || !CameraPushMatchesCapture(cameraPush_, first, cameraId))
				{
					error = "The main Live camera did not commit at the requested first frame.";
					return FrameStatus::Error;
				}
			}

			out = {frame, seconds};
			return FrameStatus::Ready;
		}

		bool VerifyFirstOffscreenFrame(const RenderedFrame& first, uint64_t screenshotFrame) const
		{
			void* director = GetHandle(directorHandle_);
			void* presenter = GetHandle(presenterHandle_);
			int unityFrame{};
			double seconds{};
			return Alive(presenter) && Alive(director) && Master(Controller(presenter)) == director &&
				Read(getFrameCount_, nullptr, unityFrame) && unityFrame > 0 &&
				Read(getDirectorTime_, director, seconds) &&
				FirstOffscreenFrameMatches(first, {static_cast<uint64_t>(unityFrame), seconds}, screenshotFrame);
		}

		bool NeedsFirstFrameSeek() const noexcept { return seekPending_ && !seeking_; }

		bool WantsCameraPushTrace() const noexcept
		{
			return (seekPending_ || sessionReady_) &&
				(!hasPreviousFrame_ || previousFrame_.unityFrame < seekFrame_ + 2);
		}

		void SetCameraPushCapability(bool available) noexcept { cameraPushCapability_ = available; }

		void ObserveCameraPush(void* outputCamera) noexcept try
		{
			if (!outputCamera || !WantsCameraPushTrace()) return;
			void* camera = nullptr;
			if (!Invoke(getMainCamera_, nullptr, nullptr, &camera) || camera != outputCamera || !Alive(camera)) return;

			void* presenter = GetHandle(presenterHandle_);
			void* director = GetHandle(directorHandle_);
			int unityFrame{}, cameraId{};
			double seconds{};
			if (!Alive(presenter) || !Alive(director) || Master(Controller(presenter)) != director ||
				!Read(getFrameCount_, nullptr, unityFrame) || unityFrame <= 0 ||
				!Read(getDirectorTime_, director, seconds) || !std::isfinite(seconds) ||
				!Read(getInstanceId_, camera, cameraId) || cameraId == 0)
				return;

			const auto phase = sessionReady_ ? CameraPushPhase::AfterSeek :
				(seeking_ ? CameraPushPhase::DuringSeek : CameraPushPhase::BeforeSeek);
			cameraPush_ = {cameraPush_.serial + 1, {static_cast<uint64_t>(unityFrame), seconds}, cameraId, phase};
		}
		catch (...) {} // Observation must leave the host camera callback unaffected.

		// Only called at the seek boundary and around the first three captures.
		std::string DescribeFrame(const char* phase) const noexcept try
		{
			int unityFrame{}, cameraId{};
			double seconds = std::numeric_limits<double>::quiet_NaN();
			float delta{};
			void* director = GetHandle(directorHandle_);
			std::string trace = std::string("[VideoExporter] Native Live visual phase=") + phase;
			if (Read(getFrameCount_, nullptr, unityFrame)) trace += " unityFrame=" + std::to_string(unityFrame);
			if (Alive(director) && Read(getDirectorTime_, director, seconds)) trace += " timeline=" + std::to_string(seconds);
			if (Read(getDeltaTime_, nullptr, delta)) trace += " deltaTime=" + std::to_string(delta);
			void* camera = nullptr;
			if (Invoke(getMainCamera_, nullptr, nullptr, &camera) && Alive(camera))
			{
				if (Read(getInstanceId_, camera, cameraId)) trace += " mainCameraId=" + std::to_string(cameraId);
				float fov{};
				if (Read(getCameraFov_, camera, fov)) trace += " fov=" + std::to_string(fov);
				void* transform = nullptr;
				if (Invoke(getTransform_, camera, nullptr, &transform) && Alive(transform))
				{
					std::array<float, 3> position{};
					std::array<float, 4> rotation{};
					if (Read(getPosition_, transform, position)) AppendVector(trace, " cameraPos=", position);
					if (Read(getRotation_, transform, rotation)) AppendVector(trace, " cameraRot=", rotation);
				}
			}
			else
			{
				trace += " mainCamera=unavailable";
			}
			AppendCameraPushTrace(trace, {unityFrame > 0 ? static_cast<uint64_t>(unityFrame) : 0, seconds}, cameraId);
			void* presenter = GetHandle(presenterHandle_);
			std::vector<void*> videos;
			if (!Alive(presenter) || !FindMovies(presenter, Controller(presenter), videos))
				return trace + " videos=unavailable";
			trace += " videos=" + std::to_string(videos.size());
			for (size_t i = 0; i < (std::min)(videos.size(), size_t{4}); ++i)
			{
				trace += " video[" + std::to_string(i) + "]";
				AppendInstanceId(trace, " id=", videos[i]);
				bool prepared{};
				int64_t movieFrame{};
				double movieTime{};
				if (Read(getVideoPrepared_, videos[i], prepared)) trace += " prepared=" + std::to_string(prepared);
				if (Read(getVideoFrame_, videos[i], movieFrame)) trace += " frame=" + std::to_string(movieFrame);
				if (Read(getVideoTime_, videos[i], movieTime)) trace += " time=" + std::to_string(movieTime);
			}
			return trace;
		}
		catch (...)
		{
			return {};
		}

		void CommitFrame(const RenderedFrame& frame)
		{
			previousFrame_ = frame;
			hasPreviousFrame_ = true;
			std::lock_guard<std::mutex> lock(snapshotMutex_);
			snapshot_.timeSeconds = frame.seconds;
		}

		void End()
		{
			sessionReady_ = false;
			seekPending_ = false;
			if (captureDeltaAcquired_ && HasCaptureDelta()) setCaptureDelta_(previousCaptureDelta_);
			captureDeltaAcquired_ = false;
			for (auto it = changes_.rbegin(); it != changes_.rend(); ++it)
			{
				void* target = GetHandle(it->handle);
				if (Alive(target))
				{
					if (it->boolean)
					{
						bool current{};
						if (Read(it->get, target, current) && !current)
						{
							bool previous = it->previous != 0;
							void* args[] = {&previous};
							Invoke(it->set, target, args);
						}
					}
					else
					{
						int current{};
						if (Read(it->get, target, current) && current == kGameTime)
						{
							void* args[] = {&it->previous};
							Invoke(it->set, target, args);
						}
					}
				}
				FreeHandle(it->handle);
			}
			changes_.clear();
			FreeHandle(liveExecutionHandle_);
			FreeHandle(livePlayerHandle_);
			FreeHandle(liveOwnerHandle_);
			FreeHandle(directorHandle_);
			FreeHandle(presenterHandle_);
			nextProbe_ = {};
			Publish({});
		}

	private:
		static constexpr int kGameTime = 1;
		static constexpr int kPlaying = 1;
		static constexpr int kPaused = 0;
		static constexpr uintptr_t kMaxSceneObjects = 256;

		struct Il2CppApi
		{
			void* (*domainGet)(){};
			void* (*openAssembly)(void*, const char*){};
			void* (*getImage)(void*){};
			void* (*findClass)(void*, const char*, const char*){};
			void* (*getClassType)(void*){};
			void* (*getTypeObject)(void*){};
			const void* (*findMethod)(void*, const char*, int){};
			const void* (*getMethods)(void*, void**){};
			const char* (*getMethodName)(const void*){};
			uint32_t (*getParamCount)(const void*){};
			bool (*isGeneric)(const void*){};
			void* (*findField)(void*, const char*){};
			void (*getFieldValue)(void*, void*, void*){};
			void* (*invoke)(const void*, void*, void**, void**){};
			void* (*unbox)(void*){};
			uintptr_t (*arrayLength)(void*){};
			void* (*newHandle)(void*, bool){};
			void* (*getHandleTarget)(void*){};
			void (*freeHandle)(void*){};
			void* (*resolveIcall)(const char*){};

			template<class T>
			static bool Load(HMODULE assembly, T& pointer, const char* name)
			{
				pointer = reinterpret_cast<T>(GetProcAddress(assembly, name));
				return pointer != nullptr;
			}

			bool Bind(HMODULE assembly)
			{
				auto load = [assembly](auto& pointer, const char* name) {
					return Load(assembly, pointer, name);
				};
				return load(domainGet, "il2cpp_domain_get") &&
					load(openAssembly, "il2cpp_domain_assembly_open") && load(getImage, "il2cpp_assembly_get_image") &&
					load(findClass, "il2cpp_class_from_name") && load(getClassType, "il2cpp_class_get_type") &&
					load(getTypeObject, "il2cpp_type_get_object") && load(findMethod, "il2cpp_class_get_method_from_name") &&
					load(getMethods, "il2cpp_class_get_methods") && load(getMethodName, "il2cpp_method_get_name") &&
					load(getParamCount, "il2cpp_method_get_param_count") && load(isGeneric, "il2cpp_method_is_generic") &&
					load(findField, "il2cpp_class_get_field_from_name") && load(getFieldValue, "il2cpp_field_get_value") &&
					load(invoke, "il2cpp_runtime_invoke") && load(unbox, "il2cpp_object_unbox") &&
					load(arrayLength, "il2cpp_array_length") && load(newHandle, "il2cpp_gchandle_new") &&
					load(getHandleTarget, "il2cpp_gchandle_get_target") && load(freeHandle, "il2cpp_gchandle_free") &&
					load(resolveIcall, "il2cpp_resolve_icall");
			}

			void* Class(const char* assembly, const char* ns, const char* name) const
			{
				void* domain = domainGet();
				void* entry = domain ? openAssembly(domain, assembly) : nullptr;
				void* image = entry ? getImage(entry) : nullptr;
				return image ? findClass(image, ns, name) : nullptr;
			}

			const void* NonGenericMethod(void* klass, const char* name, uint32_t paramCount) const
			{
				const void* found = nullptr;
				void* iterator = nullptr;
				while (const void* method = getMethods(klass, &iterator))
				{
					if (std::strcmp(getMethodName(method), name) == 0 && !isGeneric(method) &&
						getParamCount(method) == paramCount)
					{
						if (found) return nullptr;
						found = method;
					}
				}
				return found;
			}

			void* Type(void* klass) const
			{
				void* type = getClassType(klass);
				return type ? getTypeObject(type) : nullptr;
			}
		};

		struct Target
		{
			void* presenter{};
			void* controller{};
			void* director{};
			double seconds{};
			double duration{};
		};

		struct SettingChange
		{
			void* handle;
			const void* get;
			const void* set;
			int previous;
			bool boolean;
		};

		bool Bind(HMODULE assembly)
		{
			if (!api_.Bind(assembly)) return false;
			void* presenterClass = api_.Class("Assembly-CSharp.dll", "Campus.Live", "Live3DPresenter");
			void* controllerClass = api_.Class("campus-submodule.Runtime.dll", "Campus.Common.Live", "CampusLiveTimelineController");
			void* timelineClass = api_.Class("vl-unity.Runtime.dll", "VL.Timeline", "VLTimelineController");
			void* directorClass = api_.Class("UnityEngine.DirectorModule.dll", "UnityEngine.Playables", "PlayableDirector");
			void* videoClass = api_.Class("UnityEngine.VideoModule.dll", "UnityEngine.Video", "VideoPlayer");
			void* objectClass = api_.Class("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
			void* componentClass = api_.Class("UnityEngine.CoreModule.dll", "UnityEngine", "Component");
			void* behaviourClass = api_.Class("UnityEngine.CoreModule.dll", "UnityEngine", "Behaviour");
			void* timeClass = api_.Class("UnityEngine.CoreModule.dll", "UnityEngine", "Time");
			if (!presenterClass || !controllerClass || !timelineClass || !directorClass || !videoClass ||
				!objectClass || !componentClass || !behaviourClass || !timeClass) return false;

			directorClass_ = directorClass;
			videoClass_ = videoClass;
			presenterClass_ = presenterClass;
			controllerField_ = api_.findField(presenterClass, "_controller");
			environmentField_ = api_.findField(presenterClass, "_environment");
			findObjects_ = api_.findMethod(objectClass, "FindObjectsByType", 3);
			getComponents_ = api_.NonGenericMethod(componentClass, "GetComponentsInChildren", 2);
			isAlive_ = api_.findMethod(objectClass, "op_Implicit", 1);
			isActive_ = api_.findMethod(behaviourClass, "get_isActiveAndEnabled", 0);
			getMaster_ = api_.findMethod(timelineClass, "get_master", 0);
			getMonitor_ = api_.findMethod(controllerClass, "get_MonitorVideoPlayer", 0);
			getDuration_ = api_.findMethod(presenterClass, "get_Duration", 0);
			setTimelineTime_ = api_.findMethod(presenterClass, "set_TimelineTime", 1);
			applyGameTimeUpdate_ = api_.findMethod(presenterClass, "ApplyGameTimeUpdate", 0);
			getDirectorTime_ = api_.findMethod(directorClass, "get_time", 0);
			getDirectorDuration_ = api_.findMethod(directorClass, "get_duration", 0);
			getDirectorState_ = api_.findMethod(directorClass, "get_state", 0);
			getDirectorMode_ = api_.findMethod(directorClass, "get_timeUpdateMode", 0);
			setDirectorMode_ = api_.findMethod(directorClass, "set_timeUpdateMode", 1);
			getVideoMode_ = api_.findMethod(videoClass, "get_timeUpdateMode", 0);
			setVideoMode_ = api_.findMethod(videoClass, "set_timeUpdateMode", 1);
			getSkipOnDrop_ = api_.findMethod(videoClass, "get_skipOnDrop", 0);
			setSkipOnDrop_ = api_.findMethod(videoClass, "set_skipOnDrop", 1);
			getFrameCount_ = api_.findMethod(timeClass, "get_frameCount", 0);
			getTimeScale_ = api_.findMethod(timeClass, "get_timeScale", 0);
			getDeltaTime_ = api_.findMethod(timeClass, "get_deltaTime", 0);

			// The DMM managed dump strips Time.captureDeltaTime. The November 9 DMM
			// UnityPlayer 6000.0.77f1 contains both engine internal call names.
			getCaptureDelta_ = reinterpret_cast<float(*)()>(api_.resolveIcall("UnityEngine.Time::get_captureDeltaTime"));
			setCaptureDelta_ = reinterpret_cast<void(*)(float)>(api_.resolveIcall("UnityEngine.Time::set_captureDeltaTime"));
			BindLiveObservations(assembly, objectClass, componentClass, videoClass);

			return controllerField_ && environmentField_ && findObjects_ && getComponents_ && isAlive_ && isActive_ &&
				getMaster_ && getMonitor_ && getDuration_ && setTimelineTime_ && applyGameTimeUpdate_ &&
				getDirectorTime_ && getDirectorDuration_ &&
				getDirectorState_ && getDirectorMode_ && setDirectorMode_ && getVideoMode_ && setVideoMode_ &&
				getSkipOnDrop_ && setSkipOnDrop_ && getFrameCount_ && getTimeScale_ && getDeltaTime_ &&
				getCaptureDelta_ && setCaptureDelta_;
		}

		void BindLiveObservations(HMODULE assembly, void* objectClass, void* componentClass, void* videoClass)
		{
			void* ownerClass = api_.Class("Assembly-CSharp.dll", "Campus.Live", "LivePresenter");
			void* playerClass = api_.Class("Assembly-CSharp.dll", "Campus.Live", "LivePlayerPresenter");
			void* executionClass = api_.Class("Assembly-CSharp.dll", "Campus.Live.Data", "LiveExecutionData");
			const void* (*fieldType)(void*){};
			int (*typeKind)(const void*){};
			if (ownerClass && playerClass && executionClass &&
				Il2CppApi::Load(assembly, fieldType, "il2cpp_field_get_type") &&
				Il2CppApi::Load(assembly, typeKind, "il2cpp_type_get_type"))
			{
				liveOwnerClass_ = ownerClass;
				livePlayerField_ = api_.findField(ownerClass, "_livePlayer");
				if (void* field = api_.findField(ownerClass, "_isSkipped"))
				{
					const void* type = fieldType(field);
					if (type && typeKind(type) == 0x02) liveSkippedField_ = field; // IL2CPP_TYPE_BOOLEAN
				}
				getThreeDLive_ = api_.findMethod(playerClass, "get_ThreeDLive", 0);
				getExecutionData_ = api_.findMethod(playerClass, "get_ExecutionData", 0);
				getLiveStarted_ = api_.findMethod(executionClass, "get_IsLiveStarted", 0);
				getLiveEnded_ = api_.findMethod(executionClass, "get_IsLiveEnded", 0);
				getLivePaused_ = api_.findMethod(executionClass, "get_IsPause", 0);
			}

			if (void* cameraClass = api_.Class("UnityEngine.CoreModule.dll", "UnityEngine", "Camera"))
			{
				getMainCamera_ = api_.findMethod(cameraClass, "get_main", 0);
				getCameraFov_ = api_.findMethod(cameraClass, "get_fieldOfView", 0);
			}
			if (void* transformClass = api_.Class("UnityEngine.CoreModule.dll", "UnityEngine", "Transform"))
			{
				getPosition_ = api_.findMethod(transformClass, "get_position", 0);
				getRotation_ = api_.findMethod(transformClass, "get_rotation", 0);
			}
			getTransform_ = api_.findMethod(componentClass, "get_transform", 0);
			getInstanceId_ = api_.findMethod(objectClass, "GetInstanceID", 0);
			getVideoPrepared_ = api_.findMethod(videoClass, "get_isPrepared", 0);
			getVideoFrame_ = api_.findMethod(videoClass, "get_frame", 0);
			getVideoTime_ = api_.findMethod(videoClass, "get_time", 0);
		}

		bool Invoke(const void* method, void* instance, void** args = nullptr, void** result = nullptr) const
		{
			if (!method) return false;
			void* exception = nullptr;
			void* value = api_.invoke(method, instance, args, &exception);
			if (result) *result = value;
			return !exception;
		}

		template<class T>
		bool Read(const void* method, void* instance, T& value, void** args = nullptr) const
		{
			void* result = nullptr;
			if (!Invoke(method, instance, args, &result) || !result) return false;
			const void* unboxed = api_.unbox(result);
			if (!unboxed) return false;
			std::memcpy(&value, unboxed, sizeof(value));
			return true;
		}

		bool Alive(void* object) const
		{
			if (!object) return false;
			bool alive{};
			void* args[] = {object};
			return Read(isAlive_, nullptr, alive, args) && alive;
		}

		void* Controller(void* presenter) const
		{
			void* controller = nullptr;
			api_.getFieldValue(presenter, controllerField_, &controller);
			return controller;
		}

		void* Master(void* controller) const
		{
			void* director = nullptr;
			if (Alive(controller)) Invoke(getMaster_, controller, nullptr, &director);
			return director;
		}

		static void* ArrayObject(void* array, uintptr_t index)
		{
			// DMM 2026-11-08 dump, Live3DPresenter.ApplyGameTimeUpdate:
			// the x64 managed reference-array elements start at +0x20.
			void* object{};
			std::memcpy(&object, static_cast<const uint8_t*>(array) + 0x20 + index * sizeof(void*), sizeof(object));
			return object;
		}

		void* FindActiveObjects(void* klass) const
		{
			void* type = api_.Type(klass);
			if (!type) return nullptr;
			int excludeInactive = 0;
			int unsorted = 0;
			void* args[] = {type, &excludeInactive, &unsorted};
			void* found = nullptr;
			return Invoke(findObjects_, nullptr, args, &found) ? found : nullptr;
		}

		void BindSessionEnd(void* presenter)
		{
			if (!liveOwnerClass_ || !livePlayerField_ || !liveSkippedField_ || !getThreeDLive_ ||
				!getExecutionData_ || !getLiveStarted_ || !getLiveEnded_ || !getLivePaused_) return;
			void* owners = FindActiveObjects(liveOwnerClass_);
			if (!owners) return;
			const auto count = api_.arrayLength(owners);
			if (count > kMaxSceneObjects) return;
			void* matchedOwner = nullptr;
			void* matchedPlayer = nullptr;
			for (uintptr_t i = 0; i < count; ++i)
			{
				void* owner = ArrayObject(owners, i);
				if (!Alive(owner)) continue;
				void* player = nullptr;
				void* live = nullptr;
				api_.getFieldValue(owner, livePlayerField_, &player);
				if (!Alive(player) || !Invoke(getThreeDLive_, player, nullptr, &live) || live != presenter) continue;
				if (matchedOwner) return;
				matchedOwner = owner;
				matchedPlayer = player;
			}
			void* execution = nullptr;
			PlaybackEndFlags flags{};
			if (!matchedPlayer || !Invoke(getExecutionData_, matchedPlayer, nullptr, &execution) ||
				!ReadEndFlags(matchedOwner, execution, flags) || !flags.started || flags.ended || flags.paused || flags.skipped)
				return;
			liveOwnerHandle_ = api_.newHandle(matchedOwner, false);
			livePlayerHandle_ = api_.newHandle(matchedPlayer, false);
			liveExecutionHandle_ = api_.newHandle(execution, false);
		}

		bool ReadEndFlags(void* owner, void* execution, PlaybackEndFlags& flags) const
		{
			if (!execution || !Read(getLiveStarted_, execution, flags.started) ||
				!Read(getLiveEnded_, execution, flags.ended) || !Read(getLivePaused_, execution, flags.paused))
				return false;
			flags.skipped = true;
			api_.getFieldValue(owner, liveSkippedField_, &flags.skipped);
			return true;
		}

		bool ReadSessionEnd(void* presenter, PlaybackEndFlags& flags) const
		{
			void* owner = GetHandle(liveOwnerHandle_);
			void* player = GetHandle(livePlayerHandle_);
			void* execution = GetHandle(liveExecutionHandle_);
			if (!Alive(owner) || !Alive(player) || !execution) return false;
			void* currentPlayer = nullptr;
			api_.getFieldValue(owner, livePlayerField_, &currentPlayer);
			void* currentLive = nullptr;
			void* currentExecution = nullptr;
			return currentPlayer == player && Invoke(getThreeDLive_, player, nullptr, &currentLive) &&
				currentLive == presenter && Invoke(getExecutionData_, player, nullptr, &currentExecution) &&
				currentExecution == execution && ReadEndFlags(owner, execution, flags);
		}

		static std::string DescribeEndFlags(const PlaybackEndFlags& flags)
		{
			return "started=" + std::to_string(flags.started) + "/ended=" + std::to_string(flags.ended) +
				"/paused=" + std::to_string(flags.paused) + "/skipped=" + std::to_string(flags.skipped);
		}

		void AppendCameraPushTrace(std::string& trace, const RenderedFrame& frame, int cameraId) const
		{
			trace += " cameraPushCapability=" + std::to_string(cameraPushCapability_);
			if (!cameraPush_.serial)
			{
				trace += " cameraPush=unobserved";
				return;
			}
			const char* phase = cameraPush_.phase == CameraPushPhase::AfterSeek ? "after-seek" :
				(cameraPush_.phase == CameraPushPhase::DuringSeek ? "during-seek" : "before-seek");
			trace += std::string(" cameraPush=") + phase + " cameraPushSerial=" + std::to_string(cameraPush_.serial) +
				" cameraPushFrame=" + std::to_string(cameraPush_.frame.unityFrame) +
				" cameraPushTimeline=" + std::to_string(cameraPush_.frame.seconds) +
				" cameraPushCameraId=" + std::to_string(cameraPush_.cameraId) +
				" cameraPushMatches=" + std::to_string(CameraPushMatchesCapture(cameraPush_, frame, cameraId));
		}

		void AppendInstanceId(std::string& trace, const char* name, void* object) const
		{
			int id{};
			if (Read(getInstanceId_, object, id)) trace += name + std::to_string(id);
		}

		template<size_t N>
		static void AppendVector(std::string& trace, const char* name, const std::array<float, N>& values)
		{
			trace += name;
			for (size_t i = 0; i < N; ++i)
			{
				if (i) trace += ',';
				trace += std::to_string(values[i]);
			}
		}

		bool FindPlayingLive(Target& target) const
		{
			void* found = FindActiveObjects(presenterClass_);
			if (!found) return false;
			const uintptr_t count = api_.arrayLength(found);
			if (count > kMaxSceneObjects) return false;
			for (uintptr_t i = 0; i < count; ++i)
			{
				void* presenter = ArrayObject(found, i);
				bool active{};
				if (!Alive(presenter) || !Read(isActive_, presenter, active) || !active) continue;
				void* controller = Controller(presenter);
				void* director = Master(controller);
				int state{};
				float duration{};
				double directorDuration{}, seconds{};
				if (!Alive(director) || !Read(getDirectorState_, director, state) || state != kPlaying ||
					!Read(getDuration_, presenter, duration) || !std::isfinite(duration) || duration <= 0 ||
					!Read(getDirectorDuration_, director, directorDuration) || !(directorDuration > 0) ||
					!Read(getDirectorTime_, director, seconds) || !std::isfinite(seconds)) continue;
				if (target.presenter)
				{
					target = {};
					return false;
				}
				target = {presenter, controller, director, seconds, (std::min)(static_cast<double>(duration), directorDuration)};
			}
			return target.presenter != nullptr;
		}

		bool Components(void* root, void* klass, std::vector<void*>& objects) const
		{
			void* type = api_.Type(klass);
			if (!Alive(root) || !type) return false;
			bool includeInactive = true;
			void* args[] = {type, &includeInactive};
			void* array = nullptr;
			if (!Invoke(getComponents_, root, args, &array) || !array) return false;
			const uintptr_t count = api_.arrayLength(array);
			if (count > kMaxSceneObjects) return false;
			for (uintptr_t i = 0; i < count; ++i)
			{
				void* object = ArrayObject(array, i);
				if (Alive(object) && std::find(objects.begin(), objects.end(), object) == objects.end())
					objects.push_back(object);
			}
			return true;
		}

		template<class T>
		bool SaveSetting(void* object, const void* get, const void* set, T desired, bool& changed)
		{
			T previous{};
			if (!Read(get, object, previous)) return false;
			changed = (previous != desired);
			if (!changed) return true;
			changes_.push_back({nullptr, get, set, static_cast<int>(previous), std::is_same_v<T, bool>});
			changes_.back().handle = api_.newHandle(object, false);
			return changes_.back().handle != nullptr;
		}

		template<class T>
		bool ChangeSetting(void* object, const void* get, const void* set, T value)
		{
			bool changed{};
			if (!SaveSetting(object, get, set, value, changed)) return false;
			if (!changed) return true;
			T applied{};
			void* args[] = {&value};
			return Invoke(set, object, args) && Read(get, object, applied) && applied == value;
		}

		bool SetDirectorModes(const Target& live)
		{
			// DMM 2026-11-08 dump, Live3DPresenter.ApplyGameTimeUpdate: all
			// nested directors, then the master. Preserve each original value.
			std::vector<void*> directors{live.director};
			if (!Components(live.controller, directorClass_, directors)) return false;
			for (void* director : directors)
			{
				bool changed{};
				if (!SaveSetting(director, getDirectorMode_, setDirectorMode_, kGameTime, changed)) return false;
			}
			if (!Invoke(applyGameTimeUpdate_, live.presenter)) return false;
			for (void* director : directors)
			{
				int mode{};
				if (!Read(getDirectorMode_, director, mode) || mode != kGameTime) return false;
			}
			return true;
		}

		bool FindMovies(void* presenter, void* controller, std::vector<void*>& videos) const
		{
			void* monitor = nullptr;
			if (!Alive(controller) || !Invoke(getMonitor_, controller, nullptr, &monitor)) return false;
			if (Alive(monitor)) videos.push_back(monitor);
			if (!Components(controller, videoClass_, videos)) return false;
			void* environment = nullptr;
			api_.getFieldValue(presenter, environmentField_, &environment);
			return !Alive(environment) || Components(environment, videoClass_, videos);
		}

		bool SetMovieModes(const Target& live)
		{
			std::vector<void*> videos;
			if (!FindMovies(live.presenter, live.controller, videos)) return false;
			for (void* video : videos)
			{
				if (!ChangeSetting(video, getVideoMode_, setVideoMode_, kGameTime) ||
					!ChangeSetting(video, getSkipOnDrop_, setSkipOnDrop_, false)) return false;
			}
			return true;
		}

		bool HasCaptureDelta() const
		{
			return std::abs(getCaptureDelta_() - step_) <= 0.0000001f;
		}

		bool MatchesStep(double delta) const noexcept
		{
			return std::abs(delta - step_) <= StepTolerance();
		}

		double StepTolerance() const noexcept { return static_cast<double>(step_) * 0.05 + 0.00001; }

		void* GetHandle(void* handle) const { return handle ? api_.getHandleTarget(handle) : nullptr; }

		void FreeHandle(void*& handle) const
		{
			if (handle) api_.freeHandle(handle);
			handle = nullptr;
		}

		void Publish(const NativeLiveSnapshot& value)
		{
			std::lock_guard<std::mutex> lock(snapshotMutex_);
			snapshot_ = value;
		}

		Il2CppApi api_{};
		bool ready_{false};
		std::chrono::steady_clock::time_point nextProbe_{};
		void* presenterClass_{};
		void* directorClass_{};
		void* videoClass_{};
		void* controllerField_{};
		void* environmentField_{};
		const void* findObjects_{};
		const void* getComponents_{};
		const void* isAlive_{};
		const void* isActive_{};
		const void* getFrameCount_{};
		const void* getTimeScale_{};
		const void* getDeltaTime_{};
		const void* getMaster_{};
		const void* getMonitor_{};
		const void* getDuration_{};
		const void* setTimelineTime_{};
		const void* applyGameTimeUpdate_{};
		const void* getDirectorTime_{};
		const void* getDirectorDuration_{};
		const void* getDirectorState_{};
		const void* getDirectorMode_{};
		const void* setDirectorMode_{};
		const void* getVideoMode_{};
		const void* setVideoMode_{};
		const void* getSkipOnDrop_{};
		const void* setSkipOnDrop_{};
		float (*getCaptureDelta_)(){};
		void (*setCaptureDelta_)(float){};

		void* liveOwnerClass_{};
		void* livePlayerField_{};
		void* liveSkippedField_{};
		const void* getThreeDLive_{};
		const void* getExecutionData_{};
		const void* getLiveStarted_{};
		const void* getLiveEnded_{};
		const void* getLivePaused_{};
		const void* getMainCamera_{};
		const void* getBrainOutputCamera_{};
		const void* getCameraFov_{};
		const void* getTransform_{};
		const void* getInstanceId_{};
		const void* getPosition_{};
		const void* getRotation_{};
		const void* getVideoPrepared_{};
		const void* getVideoFrame_{};
		const void* getVideoTime_{};

		void* liveOwnerHandle_{};
		void* livePlayerHandle_{};
		void* liveExecutionHandle_{};
		void* presenterHandle_{};
		void* directorHandle_{};
		std::vector<SettingChange> changes_;
		float previousCaptureDelta_{};
		float step_{};
		bool captureDeltaAcquired_{};
		bool sessionReady_{};
		bool seekPending_{};
		bool seeking_{};
		int seekWaitTicks_{};
		uint64_t beginFrame_{};
		uint64_t seekFrame_{};
		NativeLiveFrameRange range_{};
		CameraPushSample cameraPush_{};
		bool cameraPushCapability_{};
		RenderedFrame previousFrame_{};
		bool hasPreviousFrame_{};
		mutable std::mutex snapshotMutex_;
		NativeLiveSnapshot snapshot_{};
	};
} // namespace VideoExporter
