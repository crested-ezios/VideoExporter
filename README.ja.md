[简体中文](README.md) | [English](README.en.md) | **日本語**

# VideoExporter

GakuLoader 向けのネイティブ 4K ロックステップ録画および FFmpeg ポストコンポジットプラグイン（`videoexporter`）です。`ScreenshotManager`（`screenshotmanager.capture/v1`）、`GakuMotion`（`gakumotion.clock/v1`）、`GakuAudio`（`gakuaudio.core/v1`）、および外部 `ffmpeg.exe` パイプラインを組み合わせることで、フレームドロップなしのロックステップ高解像度録画、グリーンスクリーン透過チャンネル出力、音声／フィルター合成を実現します。

## 主な機能

- **4 スロット・バックプレッシャーリングバッファ（4K フレームドロップなしロックステップ）**
  - 録画開始時に `width × height × 4`（最大 4K `3840×2160` / `4096×2160` / 縦向き `2160×3840`）で 4 つのフレームスロットを確保し、録画終了時に即座に解放します。
  - **ロックステップ録画モード**（フル楽曲／開始・終了時間範囲）：`acquireRecordingLease` + `recordingBegin` + `notifyFrameRendered(1)` により `GakuMotion` クロックと 1 フレームずつロックステップで進行し、リングバッファが満杯の間は `notifyFrameRendered` の呼び出しを一時停止します。
  - **ゲーム内 3D ライブ・ロックステップ**：先にゲーム内 3D ライブを再生してから、フル楽曲または範囲ロックステップを選択します。ネイティブライブは停止中の GakuMotion 楽曲より優先されます。VideoExporter はネイティブライブのタイムラインと Unity 固定フレーム間隔で演出を駆動するため、GakuLoader のフックサービス、カメラコミット監視、レンダリング後コールバック、および ScreenshotManager のオフスクリーンキャプチャが必要です。先頭フレームはメインカメラの Cinemachine 更新前に選択した開始位置へシークし、カメラコミット・オフスクリーン取得・タイムラインがすべて揃った場合のみ書き込まれます。以降は出力フレームレートでサンプリングされ、範囲の終点はサンプリングされません。先頭フレーム検証に失敗した場合やクロック／描画フレームの連続性が失われた場合は、録画を停止しクロック設定を復元します。
  - **フリー録画モード**：`gakumotion.clock/v1` リースに依存せず、各レンダリングフレームを独立してキャプチャします。
- **デュアルパスフレームキャプチャ＆レンダリング後コールバックスケジューリング**
  - **レンダリング後遅延キャプチャ（`gakuloader.render-frame` / `gakuloader.render-frame-status`）**：`afterRender` コールバックをバインドし、メインレンダリングフレーム終了後にフレームキャプチャを実行します。ホストのレンダリングフックが利用できない場合（`GAKU_RENDER_FRAME_HOOK_UNAVAILABLE`）、GakuMotion ロックステップおよびフリー録画は `OnTick` キャプチャへフォールバックします。
  - **Swapchain Present 不透明ウィンドウ直接キャプチャ（`swapchain-present`）**：不透明出力が有効で、ターゲット解像度がウィンドウと一致し、エンコーダーがアルファ透過形式でない場合、`ScreenshotManager` の `armPresentCapture` / `consumePresentCapture`（キャンセル時は `cancelPresentCapture`）を通じて `IDXGISwapChain::Present` バックバッファから優先取得します。それ以外のケース（解像度スケーリング、アルファチャンネル、グリーンスクリーン透過など）は `captureFrameImmediate`（`offscreen-camera`）を使用します。
- **FFmpeg 2 段階パイプライン（`FfmpegPipeline`）**
  - **Stage A（リアルタイムパイプエンコード）**：`CreateProcessW`（`CREATE_NO_WINDOW`）で `ffmpeg.exe` を起動し、標準入力から `rawvideo rgba` ストリームを受け取りつつ非同期で `stderr` の進捗を読み取ります。以下に対応：
    - **MP4 H.264 / HEVC**：`auto`（`h264_nvenc` を優先し、利用不可時は `libx264` にフォールバック）、`h264_nvenc`、`hevc_nvenc`、`libx264`、`libx265`（`yuv420p` / `yuv444p` および CRF `14..28` をサポート）。
    - **グリーンスクリーン透過チャンネル動画**：`prores_ks`（`-profile:v 4444 -pix_fmt yuva444p10le`、`.mov` 出力）および `libvpx-vp9`（`-pix_fmt yuva420p`、`.webm` 出力）。
  - **Stage B（ポストプロセス＆音声ミキシング）**：
    - `gakuaudio.core/v1::renderOfflineWav` を呼び出して `GakuAudio` のステージ空間 DSP エフェクトとタイムラインオフセットをベイクするか、FFmpeg フィルター（`atempo` / `adelay` / `volume` / `apad`）で直接ミキシングできます。
    - ゲーム内ライブで音声ミキシングを有効にする場合、GakuAudio の `gakuaudio.live-music-source/v1` を通じて現在バインドされている BGM を読み取り、最初にレンダリングされたフレームのネイティブタイムライン位置に合わせて同期します。このサービスには GakuAudio #1 を含むビルドが必要です。圧縮音源のデコードには `vgmstream-cli.exe` を使用し、`vgmstreamPathOverride` に実行ファイルまたはそのディレクトリを設定できます（空欄時は `PATH` から検索）。音源またはサービスの欠落、デコード失敗、ミキシング失敗時は映像のみの保持を試み、パネル上に音声警告を表示します。音声ミキシングをオフにすると映像のみを直接出力できます。[GakuAudio マージコミット](https://github.com/crested-ezios/GakuAudio/commit/d17a71f16cef123d40fac8e7318a417ee2ec2083)
    - フィルター未使用時は無劣化ストリームコピー（`-c:v copy`）＋音声エンコード（MP4 `aac 320k` / MOV `pcm_s16le` / WebM `libopus`）に対応し、フィルター有効時は `sharpen`（`unsharp`）、`vivid`（`eq`）、`motion_smooth`（`tblend`）、カスタム `-vf` フィルターおよび追加 FFmpeg 引数を適用した後にアトミックリネームで出力します。
- **独立 WebView2 管理パネル（`videoexporter.web-panel/v1`）＆ホットキー**
  - フロントエンドプロジェクトは `frontend/` に配置され、ビルド成果物は `<dllDir>\VideoExporter.UI`（仮想ホスト `videoexporter.invalid`）に展開されます。
  - オプションでフォアグラウンドホットキー `toggle-recording`（デフォルト `F12`）を登録し、録画の開始／停止を行えます。
  - 設定ファイルは `<configRoot>/config.json` にアトミック書き込みされ、デフォルトの出力先は `<userData or localRoot>/Videos` です。
- **自動化連携＆ホストプラグインメタデータ（`gakuautotools.registry/v1` / `gakuloader.plugins`）**
  - オプションで `gakuautotools.registry/v1`（`include/GakuAutoToolsRegistry.h`）と連携し、`GakuAutoTools` へ `video.status`、`video.start`、`video.stop` ツールを登録します。
  - `GakuPlugin_QueryMetadata` をエクスポートし（`screenshotmanager` を必須依存、`gakumotion` および `gakuaudio` を任意依存として宣言）、`gakuloader.plugins`（`include/GakuPluginMetadata.h`）経由で依存プラグインのロード状態を検出して診断情報を記録します。

## ビルドとテスト

```powershell
# ネイティブプラグイン DLL、フロントエンド VideoExporter.UI リソースを一括ビルドし、C++ および 4K FFmpeg E2E テストを実行
powershell -NoProfile -File build.ps1 -Target All

# オフライン C++ および実 4K FFmpeg/ffprobe E2E テストのみ実行
powershell -NoProfile -File tests/run_tests.ps1

# フロントエンドの型チェックと Vitest テスト
cd frontend
npm run typecheck
npm test
```

> E2E テストを実行するには、システム `PATH` に `ffmpeg.exe` および `ffprobe.exe` が含まれている必要があります。
