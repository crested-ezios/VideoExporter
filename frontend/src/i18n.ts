import type {
  AlphaMode,
  PostFilterPreset,
  RecorderPhase,
  RecordingMode,
  UiLanguage,
  VideoCodec,
} from './protocol'

const STRINGS = {
  'zh-CN': {
    appTitle: '视频导出',
    connecting: '正在连接…',
    initializing: '正在初始化…',
    bridgeUnavailableTitle: '无法连接插件桥接',
    bridgeUnavailableHelp: '未检测到宿主 WebView2 桥接。请在 GakuLoader 中打开此面板。',
    bridgeDisconnected: '插件会话已断开。请点击“重新连接”恢复连接。',
    reconnect: '重新连接',
    refreshState: '刷新状态',
    startRecording: '开始录制 (F12)',
    stopRecording: '停止录制 (F12)',
    phaseIdle: '待机',
    phaseStarting: '正在启动',
    phaseRecording: '录制中',
    phasePostProcessing: '合成中',
    phaseCompleted: '已完成',
    phaseError: '失败',
    errorAlertTitle: '导出失败',
    audioWarningTitle: '音频导出警告',
    audioOmitted: '仅导出视频。',
    serviceSummaryLabel: '服务状态',
    serviceNameCol: '组件',
    serviceStatusCol: '状态',
    serviceDetailCol: '详情',
    serviceScreenshot: 'ScreenshotManager',
    serviceClock: '录制时钟',
    serviceAudio: 'GakuAudio',
    serviceFfmpeg: 'FFmpeg',
    serviceConnected: '就绪',
    serviceWaitingCamera: '等待相机',
    serviceDisconnected: '未连接',
    serviceNotFound: '未找到',
    serviceNoTrack: '未加载曲目',
    serviceTrackLoaded: '已加载',
    greenScreenTag: '绿幕透明',
    encodersLabel: '编码器',
    progressTitle: '录制进度',
    metricCaptured: '已捕获帧',
    metricEncoded: '已编码帧',
    metricFps: '帧率',
    metricElapsed: '耗时',
    metricPhase: '阶段',
    recentOutputPrefix: '最近导出：',
    locateFile: '定位文件',
    sectionVideoScope: '画面与录制范围',
    resolutionPresetLabel: '分辨率预设',
    resolutionCustomPrefix: '自定义',
    resolutionPortraitFhd: '1080×1920 竖屏',
    resolutionPortrait4k: '2160×3840 竖屏',
    widthLabel: '宽度 (px)',
    heightLabel: '高度 (px)',
    fpsLabel: '帧率',
    recordingModeLabel: '同步模式',
    modeLockstepFull: '完整曲目锁步',
    modeLockstepRange: '区间锁步',
    modeFreerun: '自由录制',
    rangeStartLabel: '开始时间 (秒)',
    rangeEndLabel: '结束时间 (秒)',
    sectionCodecAlpha: '编码与透明通道',
    codecLabel: '输出格式与编码器',
    codecAuto: 'MP4 H.264 · 自动',
    codecH264Nvenc: 'MP4 H.264 · NVENC',
    codecLibx264: 'MP4 H.264 · x264',
    codecHevcNvenc: 'MP4 HEVC · NVENC',
    codecLibx265: 'MP4 HEVC · x265',
    codecProres: 'MOV ProRes 4444',
    codecVp9: 'WebM VP9',
    alphaModeLabel: '透明通道',
    alphaAuto: '自动绿幕',
    alphaForce: '强制透明',
    alphaOpaque: '不透明',
    pixelFormatLabel: '色度采样',
    crfLabel: '画质系数 (CRF / CQ)',
    sectionPostPaths: '音频、滤镜与路径',
    muxAudioLabel: '混流曲目音频',
    bakeAudioLabel: '烘焙舞台音效',
    postFilterLabel: '视频滤镜',
    filterNone: '无',
    filterSharpen: '锐化',
    filterVivid: '鲜艳',
    filterMotionSmooth: '帧混合',
    filterCustom: '自定义',
    extraFfmpegArgsLabel: '额外 FFmpeg 参数',
    extraFfmpegArgsPlaceholder: '-metadata comment=Gakumas',
    customVfLabel: '自定义 -vf 滤镜',
    customVfPlaceholder: 'unsharp=5:5:0.8:5:5:0.0,eq=saturation=1.1',
    ffmpegPathLabel: 'FFmpeg 路径',
    ffmpegPathPlaceholder: '留空以自动探测 PATH 中的 ffmpeg.exe',
    browse: '浏览…',
    probe: '探测',
    outputDirLabel: '输出目录',
    openFolder: '打开目录',
  },
  'zh-TW': {
    appTitle: '影片匯出',
    connecting: '正在連線…',
    initializing: '正在初始化…',
    bridgeUnavailableTitle: '無法連線外掛橋接',
    bridgeUnavailableHelp: '未偵測到宿主 WebView2 橋接。請在 GakuLoader 中開啟此面板。',
    bridgeDisconnected: '外掛工作階段已中斷。請點擊「重新連線」恢復連線。',
    reconnect: '重新連線',
    refreshState: '重新整理',
    startRecording: '開始錄製 (F12)',
    stopRecording: '停止錄製 (F12)',
    phaseIdle: '待機',
    phaseStarting: '正在啟動',
    phaseRecording: '錄製中',
    phasePostProcessing: '合成中',
    phaseCompleted: '已完成',
    phaseError: '失敗',
    errorAlertTitle: '匯出失敗',
    audioWarningTitle: '音訊匯出警告',
    audioOmitted: '僅匯出影片。',
    serviceSummaryLabel: '服務狀態',
    serviceNameCol: '元件',
    serviceStatusCol: '狀態',
    serviceDetailCol: '詳情',
    serviceScreenshot: 'ScreenshotManager',
    serviceClock: '錄製時鐘',
    serviceAudio: 'GakuAudio',
    serviceFfmpeg: 'FFmpeg',
    serviceConnected: '就緒',
    serviceWaitingCamera: '等待相機',
    serviceDisconnected: '未連線',
    serviceNotFound: '未找到',
    serviceNoTrack: '未載入曲目',
    serviceTrackLoaded: '已載入',
    greenScreenTag: '綠幕透明',
    encodersLabel: '編碼器',
    progressTitle: '錄製進度',
    metricCaptured: '已擷取影格',
    metricEncoded: '已編碼影格',
    metricFps: '影格率',
    metricElapsed: '耗時',
    metricPhase: '階段',
    recentOutputPrefix: '最近匯出：',
    locateFile: '定位檔案',
    sectionVideoScope: '畫面與錄製範圍',
    resolutionPresetLabel: '解析度預設',
    resolutionCustomPrefix: '自訂',
    resolutionPortraitFhd: '1080×1920 直向',
    resolutionPortrait4k: '2160×3840 直向',
    widthLabel: '寬度 (px)',
    heightLabel: '高度 (px)',
    fpsLabel: '影格率',
    recordingModeLabel: '同步模式',
    modeLockstepFull: '完整曲目鎖步',
    modeLockstepRange: '區間鎖步',
    modeFreerun: '自由錄製',
    rangeStartLabel: '開始時間 (秒)',
    rangeEndLabel: '結束時間 (秒)',
    sectionCodecAlpha: '編碼與透明通道',
    codecLabel: '輸出格式與編碼器',
    codecAuto: 'MP4 H.264 · 自動',
    codecH264Nvenc: 'MP4 H.264 · NVENC',
    codecLibx264: 'MP4 H.264 · x264',
    codecHevcNvenc: 'MP4 HEVC · NVENC',
    codecLibx265: 'MP4 HEVC · x265',
    codecProres: 'MOV ProRes 4444',
    codecVp9: 'WebM VP9',
    alphaModeLabel: '透明通道',
    alphaAuto: '自動綠幕',
    alphaForce: '強制透明',
    alphaOpaque: '不透明',
    pixelFormatLabel: '色度取樣',
    crfLabel: '畫質係數 (CRF / CQ)',
    sectionPostPaths: '音訊、濾鏡與路徑',
    muxAudioLabel: '混流曲目音訊',
    bakeAudioLabel: '烘焙舞台音效',
    postFilterLabel: '視訊濾鏡',
    filterNone: '無',
    filterSharpen: '銳化',
    filterVivid: '鮮豔',
    filterMotionSmooth: '影格混合',
    filterCustom: '自訂',
    extraFfmpegArgsLabel: '額外 FFmpeg 參數',
    extraFfmpegArgsPlaceholder: '-metadata comment=Gakumas',
    customVfLabel: '自訂 -vf 濾鏡',
    customVfPlaceholder: 'unsharp=5:5:0.8:5:5:0.0,eq=saturation=1.1',
    ffmpegPathLabel: 'FFmpeg 路徑',
    ffmpegPathPlaceholder: '留空以自動偵測 PATH 中的 ffmpeg.exe',
    browse: '瀏覽…',
    probe: '探測',
    outputDirLabel: '輸出目錄',
    openFolder: '開啟資料夾',
  },
  en: {
    appTitle: 'Video export',
    connecting: 'Connecting…',
    initializing: 'Initializing…',
    bridgeUnavailableTitle: 'Plugin bridge unavailable',
    bridgeUnavailableHelp: 'Host WebView2 bridge was not found. Open this panel inside GakuLoader.',
    bridgeDisconnected: 'Plugin session disconnected. Click Reconnect to restore the session.',
    reconnect: 'Reconnect',
    refreshState: 'Refresh',
    startRecording: 'Start recording (F12)',
    stopRecording: 'Stop recording (F12)',
    phaseIdle: 'Idle',
    phaseStarting: 'Starting',
    phaseRecording: 'Recording',
    phasePostProcessing: 'Compositing',
    phaseCompleted: 'Completed',
    phaseError: 'Failed',
    errorAlertTitle: 'Export failed',
    audioWarningTitle: 'Audio export warning',
    audioOmitted: 'Video-only export.',
    serviceSummaryLabel: 'Services',
    serviceNameCol: 'Service',
    serviceStatusCol: 'Status',
    serviceDetailCol: 'Details',
    serviceScreenshot: 'ScreenshotManager',
    serviceClock: 'Recording clock',
    serviceAudio: 'GakuAudio',
    serviceFfmpeg: 'FFmpeg',
    serviceConnected: 'Ready',
    serviceWaitingCamera: 'Waiting for camera',
    serviceDisconnected: 'Offline',
    serviceNotFound: 'Not found',
    serviceNoTrack: 'No track',
    serviceTrackLoaded: 'Loaded',
    greenScreenTag: 'Green screen',
    encodersLabel: 'Encoders',
    progressTitle: 'Recording progress',
    metricCaptured: 'Captured',
    metricEncoded: 'Encoded',
    metricFps: 'Frame rate',
    metricElapsed: 'Elapsed',
    metricPhase: 'Phase',
    recentOutputPrefix: 'Last export: ',
    locateFile: 'Show in folder',
    sectionVideoScope: 'Video and capture scope',
    resolutionPresetLabel: 'Resolution preset',
    resolutionCustomPrefix: 'Custom',
    resolutionPortraitFhd: '1080×1920 Portrait',
    resolutionPortrait4k: '2160×3840 Portrait',
    widthLabel: 'Width (px)',
    heightLabel: 'Height (px)',
    fpsLabel: 'Frame rate',
    recordingModeLabel: 'Sync mode',
    modeLockstepFull: 'Full track lockstep',
    modeLockstepRange: 'Time range',
    modeFreerun: 'Free run',
    rangeStartLabel: 'Start (s)',
    rangeEndLabel: 'End (s)',
    sectionCodecAlpha: 'Codec and alpha',
    codecLabel: 'Container and codec',
    codecAuto: 'MP4 H.264 · Auto',
    codecH264Nvenc: 'MP4 H.264 · NVENC',
    codecLibx264: 'MP4 H.264 · x264',
    codecHevcNvenc: 'MP4 HEVC · NVENC',
    codecLibx265: 'MP4 HEVC · x265',
    codecProres: 'MOV ProRes 4444',
    codecVp9: 'WebM VP9',
    alphaModeLabel: 'Alpha mode',
    alphaAuto: 'Auto green screen',
    alphaForce: 'Force transparent',
    alphaOpaque: 'Opaque',
    pixelFormatLabel: 'Pixel format',
    crfLabel: 'Quality (CRF / CQ)',
    sectionPostPaths: 'Audio, filters, and paths',
    muxAudioLabel: 'Mux track audio',
    bakeAudioLabel: 'Bake stage audio effects',
    postFilterLabel: 'Video filter',
    filterNone: 'None',
    filterSharpen: 'Sharpen',
    filterVivid: 'Vivid',
    filterMotionSmooth: 'Frame blend',
    filterCustom: 'Custom',
    extraFfmpegArgsLabel: 'Extra FFmpeg arguments',
    extraFfmpegArgsPlaceholder: '-metadata comment=Gakumas',
    customVfLabel: 'Custom -vf filter',
    customVfPlaceholder: 'unsharp=5:5:0.8:5:5:0.0,eq=saturation=1.1',
    ffmpegPathLabel: 'FFmpeg path',
    ffmpegPathPlaceholder: 'Leave empty to auto-detect ffmpeg.exe from PATH',
    browse: 'Browse…',
    probe: 'Probe',
    outputDirLabel: 'Output folder',
    openFolder: 'Open folder',
  },
  ja: {
    appTitle: '動画書き出し',
    connecting: '接続中…',
    initializing: '初期化中…',
    bridgeUnavailableTitle: 'プラグインブリッジに接続できません',
    bridgeUnavailableHelp: 'ホストの WebView2 ブリッジが見つかりません。GakuLoader 内でこのパネルを開いてください。',
    bridgeDisconnected: 'セッションが切断されました。「再接続」をクリックして復旧してください。',
    reconnect: '再接続',
    refreshState: '更新',
    startRecording: '録画開始 (F12)',
    stopRecording: '録画停止 (F12)',
    phaseIdle: '待機',
    phaseStarting: '起動中',
    phaseRecording: '録画中',
    phasePostProcessing: '合成中',
    phaseCompleted: '完了',
    phaseError: '失敗',
    errorAlertTitle: '書き出し失敗',
    audioWarningTitle: '音声書き出しの警告',
    audioOmitted: '映像のみ書き出します。',
    serviceSummaryLabel: 'サービス状態',
    serviceNameCol: 'サービス',
    serviceStatusCol: '状態',
    serviceDetailCol: '詳細',
    serviceScreenshot: 'ScreenshotManager',
    serviceClock: '録画クロック',
    serviceAudio: 'GakuAudio',
    serviceFfmpeg: 'FFmpeg',
    serviceConnected: '準備完了',
    serviceWaitingCamera: 'カメラ待機中',
    serviceDisconnected: '未接続',
    serviceNotFound: '未検出',
    serviceNoTrack: '楽曲未読込',
    serviceTrackLoaded: '読込済み',
    greenScreenTag: 'グリーンスクリーン',
    encodersLabel: 'エンコーダ',
    progressTitle: '録画進捗',
    metricCaptured: '取得フレーム',
    metricEncoded: '変換フレーム',
    metricFps: 'フレームレート',
    metricElapsed: '経過時間',
    metricPhase: 'フェーズ',
    recentOutputPrefix: '最新の出力：',
    locateFile: 'フォルダで表示',
    sectionVideoScope: '映像と録画範囲',
    resolutionPresetLabel: '解像度プリセット',
    resolutionCustomPrefix: 'カスタム',
    resolutionPortraitFhd: '1080×1920 縦画面',
    resolutionPortrait4k: '2160×3840 縦画面',
    widthLabel: '幅 (px)',
    heightLabel: '高さ (px)',
    fpsLabel: 'フレームレート',
    recordingModeLabel: '同期モード',
    modeLockstepFull: '全曲ロックステップ',
    modeLockstepRange: '区間ロックステップ',
    modeFreerun: 'フリーラン',
    rangeStartLabel: '開始時間 (秒)',
    rangeEndLabel: '終了時間 (秒)',
    sectionCodecAlpha: 'コーデックとアルファ',
    codecLabel: '形式とコーデック',
    codecAuto: 'MP4 H.264 · 自動',
    codecH264Nvenc: 'MP4 H.264 · NVENC',
    codecLibx264: 'MP4 H.264 · x264',
    codecHevcNvenc: 'MP4 HEVC · NVENC',
    codecLibx265: 'MP4 HEVC · x265',
    codecProres: 'MOV ProRes 4444',
    codecVp9: 'WebM VP9',
    alphaModeLabel: 'アルファモード',
    alphaAuto: 'グリーンスクリーン自動',
    alphaForce: '強制透過',
    alphaOpaque: '不透明',
    pixelFormatLabel: 'ピクセル形式',
    crfLabel: '品質係数 (CRF / CQ)',
    sectionPostPaths: '音声・フィルタ・保存先',
    muxAudioLabel: '楽曲音声を合成',
    bakeAudioLabel: 'ステージ音響を焼き込み',
    postFilterLabel: '映像フィルタ',
    filterNone: 'なし',
    filterSharpen: 'シャープ',
    filterVivid: 'ビビッド',
    filterMotionSmooth: 'フレームブレンド',
    filterCustom: 'カスタム',
    extraFfmpegArgsLabel: '追加 FFmpeg 引数',
    extraFfmpegArgsPlaceholder: '-metadata comment=Gakumas',
    customVfLabel: 'カスタム -vf フィルタ',
    customVfPlaceholder: 'unsharp=5:5:0.8:5:5:0.0,eq=saturation=1.1',
    ffmpegPathLabel: 'FFmpeg パス',
    ffmpegPathPlaceholder: '空欄で PATH 内の ffmpeg.exe を自動検出',
    browse: '参照…',
    probe: '検出',
    outputDirLabel: '出力フォルダ',
    openFolder: 'フォルダを開く',
  },
} as const

export type I18nKey = keyof (typeof STRINGS)['zh-CN']

export function normalizeUiLanguage(value: unknown): UiLanguage {
  if (value === 'en' || value === 'zh-CN' || value === 'zh-TW' || value === 'ja') {
    return value
  }
  return 'zh-CN'
}

export function t(lang: UiLanguage, key: I18nKey): string {
  return STRINGS[lang]?.[key] ?? STRINGS['zh-CN'][key]
}

export function phaseLabel(lang: UiLanguage, phase: RecorderPhase): string {
  switch (phase) {
    case 'idle':
      return t(lang, 'phaseIdle')
    case 'starting':
      return t(lang, 'phaseStarting')
    case 'recording':
      return t(lang, 'phaseRecording')
    case 'post_processing':
      return t(lang, 'phasePostProcessing')
    case 'completed':
      return t(lang, 'phaseCompleted')
    case 'error':
      return t(lang, 'phaseError')
  }
}

export function codecLabel(lang: UiLanguage, codec: VideoCodec): string {
  switch (codec) {
    case 'auto':
      return t(lang, 'codecAuto')
    case 'h264_nvenc':
      return t(lang, 'codecH264Nvenc')
    case 'libx264':
      return t(lang, 'codecLibx264')
    case 'hevc_nvenc':
      return t(lang, 'codecHevcNvenc')
    case 'libx265':
      return t(lang, 'codecLibx265')
    case 'prores_ks':
      return t(lang, 'codecProres')
    case 'libvpx-vp9':
      return t(lang, 'codecVp9')
  }
}

export function postFilterLabel(lang: UiLanguage, preset: PostFilterPreset): string {
  switch (preset) {
    case 'none':
      return t(lang, 'filterNone')
    case 'sharpen':
      return t(lang, 'filterSharpen')
    case 'vivid':
      return t(lang, 'filterVivid')
    case 'motion_smooth':
      return t(lang, 'filterMotionSmooth')
    case 'custom':
      return t(lang, 'filterCustom')
  }
}

export function recordingModeLabel(lang: UiLanguage, mode: RecordingMode): string {
  switch (mode) {
    case 'lockstep_full':
      return t(lang, 'modeLockstepFull')
    case 'lockstep_range':
      return t(lang, 'modeLockstepRange')
    case 'freerun':
      return t(lang, 'modeFreerun')
  }
}

export function alphaModeLabel(lang: UiLanguage, mode: AlphaMode): string {
  switch (mode) {
    case 'auto':
      return t(lang, 'alphaAuto')
    case 'force_transparent':
      return t(lang, 'alphaForce')
    case 'opaque':
      return t(lang, 'alphaOpaque')
    case 'greenscreen':
      return t(lang, 'alphaAuto')
  }
}

export function resolutionPresetLabel(lang: UiLanguage, id: string, fallback: string): string {
  if (id === '1080x1920') return t(lang, 'resolutionPortraitFhd')
  if (id === '2160x3840') return t(lang, 'resolutionPortrait4k')
  return fallback
}

export function msgFfmpegSelected(lang: UiLanguage, path: string): string {
  switch (lang) {
    case 'en':
      return `Selected FFmpeg: ${path}`
    case 'ja':
      return `FFmpeg を選択しました：${path}`
    case 'zh-TW':
      return `已選擇 FFmpeg：${path}`
    default:
      return `已选择 FFmpeg：${path}`
  }
}

export function msgFfmpegProbeOk(lang: UiLanguage, info: string): string {
  switch (lang) {
    case 'en':
      return `FFmpeg ready: ${info}`
    case 'ja':
      return `FFmpeg 検出完了：${info}`
    case 'zh-TW':
      return `FFmpeg 探測成功：${info}`
    default:
      return `FFmpeg 探测成功：${info}`
  }
}

export function msgFolderOpened(lang: UiLanguage, path: string): string {
  switch (lang) {
    case 'en':
      return `Opened folder: ${path}`
    case 'ja':
      return `フォルダを開きました：${path}`
    case 'zh-TW':
      return `已開啟目錄：${path}`
    default:
      return `已打开目录：${path}`
  }
}

export function msgActionFailed(
  lang: UiLanguage,
  action: 'connect' | 'refresh' | 'config' | 'start' | 'stop' | 'openFolder' | 'browseFfmpeg' | 'probeFfmpeg',
  detail: string,
): string {
  const cause = detail.trim() || (lang === 'en' ? 'unknown error' : lang === 'ja' ? '不明なエラー' : '未知错误')
  if (lang === 'en') {
    switch (action) {
      case 'connect':
        return `Bridge connection failed: ${cause}. Reopen the panel inside GakuLoader.`
      case 'refresh':
        return `Status refresh failed: ${cause}. Check host connection and retry.`
      case 'config':
        return `Save settings failed: ${cause}. Check parameter values and retry.`
      case 'start':
        return `Cannot start recording: ${cause}. Verify FFmpeg, camera, and output folder.`
      case 'stop':
        return `Cannot stop recording: ${cause}. Check recorder state and retry.`
      case 'openFolder':
        return `Open folder failed: ${cause}. Verify the output path exists.`
      case 'browseFfmpeg':
        return `Browse FFmpeg failed: ${cause}. Enter the path to ffmpeg.exe manually.`
      case 'probeFfmpeg':
        return `FFmpeg probe failed: ${cause}. Specify a valid ffmpeg.exe path.`
    }
  }
  if (lang === 'ja') {
    switch (action) {
      case 'connect':
        return `ブリッジ接続に失敗しました：${cause}。GakuLoader 内でパネルを開き直してください。`
      case 'refresh':
        return `状態更新に失敗しました：${cause}。接続を確認して再試行してください。`
      case 'config':
        return `設定の保存に失敗しました：${cause}。入力値を確認して再試行してください。`
      case 'start':
        return `録画を開始できません：${cause}。FFmpeg・カメラ・出力先を確認してください。`
      case 'stop':
        return `録画を停止できません：${cause}。録画状態を確認して再試行してください。`
      case 'openFolder':
        return `フォルダを開けませんでした：${cause}。出力パスが有効か確認してください。`
      case 'browseFfmpeg':
        return `FFmpeg の選択に失敗しました：${cause}。ffmpeg.exe のパスを手入力してください。`
      case 'probeFfmpeg':
        return `FFmpeg の検出に失敗しました：${cause}。有効な ffmpeg.exe パスを指定してください。`
    }
  }
  if (lang === 'zh-TW') {
    switch (action) {
      case 'connect':
        return `連線外掛橋接失敗：${cause}。請在 GakuLoader 中重新開啟面板。`
      case 'refresh':
        return `重新整理狀態失敗：${cause}。請檢查外掛連線後重試。`
      case 'config':
        return `儲存設定失敗：${cause}。請檢查參數值後重試。`
      case 'start':
        return `無法開始錄製：${cause}。請確認 FFmpeg、相機與輸出目錄可用。`
      case 'stop':
        return `無法停止錄製：${cause}。請檢查錄製狀態後重試。`
      case 'openFolder':
        return `開啟目錄失敗：${cause}。請確認輸出路徑存在。`
      case 'browseFfmpeg':
        return `選擇 FFmpeg 失敗：${cause}。請手動輸入 ffmpeg.exe 路徑。`
      case 'probeFfmpeg':
        return `探測 FFmpeg 失敗：${cause}。請指定有效的 ffmpeg.exe 路徑。`
    }
  }
  switch (action) {
    case 'connect':
      return `连接插件桥接失败：${cause}。请在 GakuLoader 中重新打开面板。`
    case 'refresh':
      return `刷新状态失败：${cause}。请检查插件连接后重试。`
    case 'config':
      return `保存设置失败：${cause}。请检查参数值后重试。`
    case 'start':
      return `无法开始录制：${cause}。请确认 FFmpeg、相机与输出目录可用。`
    case 'stop':
      return `无法停止录制：${cause}。请检查录制状态后重试。`
    case 'openFolder':
      return `打开目录失败：${cause}。请确认输出路径存在。`
    case 'browseFfmpeg':
      return `选择 FFmpeg 失败：${cause}。请手动输入 ffmpeg.exe 路径。`
    case 'probeFfmpeg':
      return `探测 FFmpeg 失败：${cause}。请指定有效的 ffmpeg.exe 路径。`
  }
}
