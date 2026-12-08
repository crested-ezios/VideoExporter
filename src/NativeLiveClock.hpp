// SPDX-License-Identifier: MIT
#pragma once

#include <windows.h>

#include <algorithm>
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

		enum class FrameStatus { Ready, Wait, Error };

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
			setCaptureDelta_(step_);
			captureDeltaAcquired_ = (HasCaptureDelta());
			if (!captureDeltaAcquired_)
			{
				setCaptureDelta_(previousCaptureDelta_);
				error = "Unity rejected the fixed Live capture delta.";
				End();
				return false;
			}

			// Seek at the next frame's render boundary, once Unity is using
			// the fixed delta and the frame's DirectorUpdate has run.
			range_ = range;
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

		// OnTick can still run if only the after-render callback is firing.
		bool StartTimedOut() noexcept
		{
			return seekPending_ && ++seekWaitTicks_ > 30;
		}

		// Immediately before outer rendering, after the normal timeline tick.
		bool PrepareFrame(std::string& error)
		{
			if (!seekPending_ || seeking_) return true;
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
			// The seek may cause a nested render before the outer render hook
			// has incremented its depth. Ignore that render until the seek ends.
			seeking_ = true;
			const bool sought = Alive(presenter) && Alive(director) &&
				Master(Controller(presenter)) == director && Invoke(setTimelineTime_, presenter, args);
			seeking_ = false;
			double actual{};
			if (!sought || !Read(getDirectorTime_, director, actual) || !range_.MatchesStart(actual))
			{
				error = "Could not pin the Native Live timeline to the requested first frame.";
				return false;
			}
			seekPending_ = false;
			seekFrame_ = static_cast<uint64_t>(unityFrame);
			sessionReady_ = true;
			return true;
		}

		FrameStatus GetRenderedFrame(RenderedFrame& out, std::string& error)
		{
			if (!sessionReady_) return FrameStatus::Wait;
			void* presenter = GetHandle(presenterHandle_);
			void* director = GetHandle(directorHandle_);
			int state{}, mode{}, unityFrame{};
			double seconds{};
			float gameDelta{};
			if (!Alive(presenter) || !Alive(director) || Master(Controller(presenter)) != director ||
				!Read(getDirectorState_, director, state) || state != kPlaying ||
				!Read(getDirectorMode_, director, mode) || mode != kGameTime ||
				!Read(getDirectorTime_, director, seconds) || !std::isfinite(seconds) ||
				!Read(getFrameCount_, nullptr, unityFrame) || unityFrame <= 0 || !HasCaptureDelta() ||
				!Read(getDeltaTime_, nullptr, gameDelta) || !MatchesStep(gameDelta))
			{
				error = "The playing Live or its capture clock changed during recording.";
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
			else if (frame != seekFrame_ || !range_.MatchesStart(seconds))
			{
				error = "The first rendered Live frame missed the requested timeline start (director " +
					std::to_string(seconds) + ", start " + std::to_string(range_.startSeconds) + ", step " +
					std::to_string(step_) + ").";
				return FrameStatus::Error;
			}

			out = {frame, seconds};
			return FrameStatus::Ready;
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
			FreeHandle(directorHandle_);
			FreeHandle(presenterHandle_);
			nextProbe_ = {};
			Publish({});
		}

	private:
		static constexpr int kGameTime = 1;
		static constexpr int kPlaying = 1;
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

			bool Bind(HMODULE assembly)
			{
				auto load = [assembly](auto& pointer, const char* name) {
					pointer = reinterpret_cast<std::decay_t<decltype(pointer)>>(GetProcAddress(assembly, name));
					return pointer != nullptr;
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
			return controllerField_ && environmentField_ && findObjects_ && getComponents_ && isAlive_ && isActive_ &&
				getMaster_ && getMonitor_ && getDuration_ && setTimelineTime_ && applyGameTimeUpdate_ &&
				getDirectorTime_ && getDirectorDuration_ &&
				getDirectorState_ && getDirectorMode_ && setDirectorMode_ && getVideoMode_ && setVideoMode_ &&
				getSkipOnDrop_ && setSkipOnDrop_ && getFrameCount_ && getTimeScale_ && getDeltaTime_ &&
				getCaptureDelta_ && setCaptureDelta_;
		}

		bool Invoke(const void* method, void* instance, void** args = nullptr, void** result = nullptr) const
		{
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

		bool FindPlayingLive(Target& target) const
		{
			void* type = api_.Type(presenterClass_);
			if (!type) return false;
			int excludeInactive = 0;
			int unsorted = 0;
			void* args[] = {type, &excludeInactive, &unsorted};
			void* found = nullptr;
			if (!Invoke(findObjects_, nullptr, args, &found) || !found) return false;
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

		bool SetMovieModes(const Target& live)
		{
			std::vector<void*> videos;
			void* monitor = nullptr;
			if (!Invoke(getMonitor_, live.controller, nullptr, &monitor)) return false;
			if (Alive(monitor)) videos.push_back(monitor);
			if (!Components(live.controller, videoClass_, videos)) return false;
			void* environment = nullptr;
			api_.getFieldValue(live.presenter, environmentField_, &environment);
			if (Alive(environment) && !Components(environment, videoClass_, videos)) return false;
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
		RenderedFrame previousFrame_{};
		bool hasPreviousFrame_{};
		mutable std::mutex snapshotMutex_;
		NativeLiveSnapshot snapshot_{};
	};
} // namespace VideoExporter
