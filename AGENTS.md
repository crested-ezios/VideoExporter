# VideoExporter

## Repository & Branch Model

- Single-branch `main` repository (`git-work/VideoExporter/main`).
- Make local Git checkpoints on `main` after validating requested changes; do not push to remote repositories unless explicitly authorized.

## Build & Verification

- Use `build.ps1` (`-Target Runtime|Frontend|Tests|All`) for local MSVC/MSBuild builds (`VideoExporter.vcxproj`), frontend staging, and native tests.
- Use `tests/run_tests.ps1` for offline C++ verification (`test_video_exporter.cpp`, also invokes `tools/check_contract_headers.ps1`).
- Run `powershell -NoProfile -ExecutionPolicy Bypass -File tools\check_contract_headers.ps1` to verify SHA256 parity of vendored headers against sibling `GakuLoader-API`/`GakuLoader`, `GakuMotion`, `ScreenshotManager`, `GakuAudio`, and `GakuAutoTools` checkouts.
- For `frontend/` changes, run `npm run typecheck`, `npm test`, and `powershell -NoProfile -ExecutionPolicy Bypass -File frontend\build.ps1` (keep `base: './'` in `vite.config.ts` for offline `VideoExporter.UI` virtual-host assets).
- **Runtime prerequisite**: `ffmpeg.exe` and `ffprobe.exe` must be available on `PATH` for `tests/run_tests.ps1` (4K E2E tests) and runtime export pipelines.

## Cross-Plugin Contract Stability

- Keep cross-plugin contracts and vendored headers aligned and ABI-compatible across `ScreenshotManager` (`GakuScreenshot.h`), `GakuMotion` (`GakuMotionClock.h`), `GakuAudio` (`GakuAudio.h`), `GakuAutoTools` (`GakuAutoToolsRegistry.h`), and `GakuLoader-API` (`GakuPlugin.h`, `GakuPluginMetadata.h`, `GakuPaths.h`, `GakuPaths.hpp`, `GakuWebPanel.h`).

## Hygiene & Boundaries

- Keep all `.ps1` scripts strictly ASCII-only (Windows PowerShell 5.1 ANSI parsing).
- Store local handoff/planning notes under `DevAgents/handoffs/` (gitignored via `DevAgents/`).
- Do not deploy to any game directory or push to remote repositories unless authorized.
