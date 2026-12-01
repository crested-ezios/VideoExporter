# VideoExporter

## 仓库与分支模型

- 单分支 `main` 仓库（`git-work/VideoExporter/main`）。
- **检查点提交边界**：`feat/<name>` 与 `fix/<name>` 分支完成一轮修改后自动本地提交作为检查点，保持工作区干净；涉及实机运行的主干（`main`）集成改动若仅通过离线测试而尚未经过实机验收，则保留在工作区，待实机验收通过（或经授权的纯文档/契约治理）后再本地提交；除非获得明确授权，否则不要推送到远程仓库。

## 构建与验证

- 使用 `build.ps1`（`-Target Runtime|Frontend|Tests|All`）执行本地 MSVC/MSBuild 构建（`VideoExporter.vcxproj`）、前端产物暂存（frontend staging）及原生测试。
- 使用 `tests/run_tests.ps1` 进行离线 C++ 验证（`test_video_exporter.cpp`，同时会调用 `tools/check_contract_headers.ps1`）。
- 运行 `powershell -NoProfile -ExecutionPolicy Bypass -File tools\check_contract_headers.ps1`，以校验内置（vendored）头文件与同级 `GakuLoader-API`/`GakuLoader`、`GakuMotion`、`ScreenshotManager`、`GakuAudio` 及 `GakuAutoTools` 检出目录的 SHA256 一致性。
- 涉及 `frontend/` 改动时，需运行 `npm run typecheck`、`npm test` 以及 `powershell -NoProfile -ExecutionPolicy Bypass -File frontend\build.ps1`（在 `vite.config.ts` 中保持 `base: './'`，以支持离线的 `VideoExporter.UI` 虚拟主机资源加载）。
- **运行时前提条件**：`PATH` 中必须存在可用的 `ffmpeg.exe` 与 `ffprobe.exe`，以支持 `tests/run_tests.ps1`（4K 端到端测试）及运行时导出管线。

## 跨插件契约稳定性

- 保持跨插件契约及内置头文件在以下仓库与模块间的一致性与 ABI 兼容性：`ScreenshotManager`（`GakuScreenshot.h`）、`GakuMotion`（`GakuMotionClock.h`）、`GakuAudio`（`GakuAudio.h`）、`GakuAutoTools`（`GakuAutoToolsRegistry.h`）以及 `GakuLoader-API`（`GakuPlugin.h`、`GakuPluginMetadata.h`、`GakuPaths.h`、`GakuPaths.hpp`、`GakuWebPanel.h`）。

## 工程卫生与边界约束

- 所有 `.ps1` 脚本必须严格保持纯 ASCII 编码（兼容 Windows PowerShell 5.1 ANSI 解析）。
- 将本地交接与规划文档存放在 `DevAgents/handoffs/` 下（已通过 `DevAgents/` 在 Git 中忽略）。
- **实机部署与验收边界**：
  - 当具备自动化实机验收条件（如已知游戏目录 `F:\Games\gakumas` 与 `GakuAutoTools` 自动化工具）时，可先将游戏目录中将被覆盖的现有文件备份至 `backup/{timestamp}/`（勿提交入 Git），再部署至游戏目录自行执行实机验收。
  - 若为不稳定的新功能探索，默认需在验收完毕后从 `backup/{timestamp}/` 还原游戏环境；若为针对已知问题的修复，实机验收通过后可默认留在游戏目录。
  - 不具备自动化实机验收条件时，仍不得擅自部署或控制游戏。
- **对外 PR 边界**：向上游或外部仓库提交 PR 时，默认不要把 `AGENTS.md`、`DevAgents/` 等本地代理治理文档一并带入。
