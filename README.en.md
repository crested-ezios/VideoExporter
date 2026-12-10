[简体中文](README.md) | **English** | [日本語](README.ja.md)

# VideoExporter

A native GakuLoader 4K lockstep video recording and FFmpeg post-compositing plugin (`videoexporter`). By combining `ScreenshotManager` (`screenshotmanager.capture/v1`), `GakuMotion` (`gakumotion.clock/v1`), `GakuAudio` (`gakuaudio.core/v1`), and an external `ffmpeg.exe` pipeline, it achieves zero-drop-frame lockstep HD/4K recording, green-screen alpha channel export, and audio/filter post-compositing.

## Core Capabilities

- **4-Slot Backpressure Ring Buffer (4K Zero-Drop-Frame Lockstep)**
  - Allocates 4 frame slots at `width × height × 4` (up to 4K `3840×2160` / `4096×2160` / portrait `2160×3840`) when recording starts, and releases them immediately upon completion.
  - **Lockstep Recording Mode** (full track / start-end time range): Advances frame-by-frame in lockstep with the `GakuMotion` clock via `acquireRecordingLease` + `recordingBegin` + `notifyFrameRendered(1)`; pauses `notifyFrameRendered` calls whenever the ring buffer is full.
  - **In-Game 3D Live Lockstep**: Play the in-game 3D Live first, then select full-track or range lockstep. Native Live takes priority over a stopped GakuMotion track. VideoExporter drives the performance using the native Live timeline and Unity fixed frame delta, requiring GakuLoader's hook service, camera commit observation, post-render callbacks, and ScreenshotManager offscreen capture. The first frame seeks to the selected start point before the main camera's Cinemachine update and is written only when camera commit, offscreen capture, and timeline are all aligned. Subsequent frames are sampled at the output frame rate, and the range end point is not sampled. If first-frame verification fails or clock/rendered-frame continuity is lost, recording stops and clock settings are restored.
  - **Free Recording Mode**: Does not rely on a `gakumotion.clock/v1` lease and independently captures every rendered frame.
- **Dual-Path Frame Capture & Post-Render Callback Scheduling**
  - **Deferred Post-Render Capture (`gakuloader.render-frame` / `gakuloader.render-frame-status`)**: Binds the `afterRender` callback to execute frame capture after the main render frame finishes; when the host render hook is unavailable (`GAKU_RENDER_FRAME_HOOK_UNAVAILABLE`), GakuMotion lockstep and free recording fall back to `OnTick` capture.
  - **Swapchain Present Opaque Window Direct Capture (`swapchain-present`)**: When opaque export is enabled, the target resolution matches the window, and the encoder is not an alpha-transparent format, prefers capturing from the `IDXGISwapChain::Present` backbuffer via `ScreenshotManager`'s `armPresentCapture` / `consumePresentCapture` (and `cancelPresentCapture` on cancellation); all other scenarios (such as scaled resolution, alpha channel, or green-screen matting) use `captureFrameImmediate` (`offscreen-camera`).
- **Two-Stage FFmpeg Pipeline (`FfmpegPipeline`)**
  - **Stage A (Real-Time Piped Encoding)**: Launches `ffmpeg.exe` via `CreateProcessW` (`CREATE_NO_WINDOW`) to ingest a `rawvideo rgba` stdin stream while asynchronously reading `stderr` progress, supporting:
    - **MP4 H.264 / HEVC**: `auto` (prefers `h264_nvenc` or falls back to `libx264`), `h264_nvenc`, `hevc_nvenc`, `libx264`, and `libx265` (supports `yuv420p` / `yuv444p` and CRF `14..28`).
    - **Green-Screen Alpha Channel Video**: `prores_ks` (`-profile:v 4444 -pix_fmt yuva444p10le`, outputs `.mov`) and `libvpx-vp9` (`-pix_fmt yuva420p`, outputs `.webm`).
  - **Stage B (Post-Processing & Audio Muxing)**:
    - Supports calling `gakuaudio.core/v1::renderOfflineWav` to bake `GakuAudio` stage spatial DSP effects and timeline offsets, or muxing directly via FFmpeg filters (`atempo` / `adelay` / `volume` / `apad`).
    - When audio muxing is enabled for in-game Live, reads the currently bound BGM via GakuAudio's `gakuaudio.live-music-source/v1` and aligns it to the native timeline position of the first rendered frame. This service requires a build that includes GakuAudio #1. Compressed audio sources are decoded with `vgmstream-cli.exe`; `vgmstreamPathOverride` can be configured as either the executable path or its containing directory, or left empty to search `PATH`. If the audio source or service is missing, decoding fails, or muxing fails, it attempts to preserve the video-only output and displays an audio warning in the panel. Disabling audio muxing exports video-only directly. [GakuAudio merge commit](https://github.com/crested-ezios/GakuAudio/commit/d17a71f16cef123d40fac8e7318a417ee2ec2083)
    - Supports lossless stream copy (`-c:v copy`) + audio encoding (MP4 `aac 320k` / MOV `pcm_s16le` / WebM `libopus`) when no filters are enabled, or applying `sharpen` (`unsharp`), `vivid` (`eq`), `motion_smooth` (`tblend`), custom `-vf` filters, and extra FFmpeg arguments before atomic rename output.
- **Standalone WebView2 Panel (`videoexporter.web-panel/v1`) & Hotkeys**
  - The frontend project lives in `frontend/`, with build artifacts deployed to `<dllDir>\VideoExporter.UI` (virtual host `videoexporter.invalid`).
  - Optionally registers the foreground hotkey `toggle-recording` (default `F12`) to start/stop recording.
  - Configuration files are written atomically to `<configRoot>/config.json`, with the default output directory set to `<userData or localRoot>/Videos`.
- **Automation Integration & Host Plugin Metadata (`gakuautotools.registry/v1` / `gakuloader.plugins`)**
  - Optionally integrates with `gakuautotools.registry/v1` (`include/GakuAutoToolsRegistry.h`) to register the `video.status`, `video.start`, and `video.stop` tools with `GakuAutoTools`.
  - Exports `GakuPlugin_QueryMetadata` (declaring a required dependency on `screenshotmanager` and optional dependencies on `gakumotion` and `gakuaudio`), and inspects dependency load states and logs diagnostics via `gakuloader.plugins` (`include/GakuPluginMetadata.h`).

## Build & Test

```powershell
# Build native plugin DLL, frontend VideoExporter.UI assets, and run C++ & 4K FFmpeg E2E tests
powershell -NoProfile -File build.ps1 -Target All

# Run only offline C++ & real 4K FFmpeg/ffprobe E2E tests
powershell -NoProfile -File tests/run_tests.ps1

# Frontend typecheck and Vitest suite
cd frontend
npm run typecheck
npm test
```

> Running E2E tests requires `ffmpeg.exe` and `ffprobe.exe` to be present in the system `PATH`.
