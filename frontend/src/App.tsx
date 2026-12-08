import * as React from 'react'
import {
  RiArrowDownSLine,
  RiArrowRightSLine,
  RiCheckboxCircleFill,
  RiErrorWarningFill,
  RiFolderOpenFill,
  RiLoader4Fill,
  RiPlugFill,
  RiRefreshFill,
  RiSearchLine,
  RiStopFill,
  RiVideoFill,
} from '@remixicon/react'
import { Alert, AlertDescription, AlertTitle } from '@/components/ui/alert'
import { Badge } from '@/components/ui/badge'
import { Button } from '@/components/ui/button'
import { Card, CardContent, CardHeader, CardTitle } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { Progress } from '@/components/ui/progress'
import {
  Select,
  SelectContent,
  SelectItem,
  SelectTrigger,
  SelectValue,
} from '@/components/ui/select'
import { Separator } from '@/components/ui/separator'
import { Slider } from '@/components/ui/slider'
import { Switch } from '@/components/ui/switch'
import { getVideoExporterBridge } from './bridge'
import {
  alphaModeLabel,
  codecLabel,
  phaseLabel,
  postFilterLabel,
  recordingModeLabel,
  resolutionPresetLabel,
  t,
} from './i18n'
import {
  CODEC_OPTIONS,
  FPS_PRESETS,
  POST_FILTER_OPTIONS,
  RESOLUTION_PRESETS,
  isAlphaCodec,
  type AlphaMode,
  type PixelFormat,
  type PostFilterPreset,
  type RecorderPhase,
  type RecordingMode,
  type VideoCodec,
} from './protocol'
import { useVideoExporterStore, videoExporterStore } from './store'

const THEME_NAMES = ['dark', 'sapphire', 'paper', 'apple-light', 'apple-dark'] as const
const DARK_THEMES = new Set([0, 1, 4])

function isEditableTarget(target: EventTarget | null): boolean {
  if (!(target instanceof HTMLElement)) return false
  if (target.tagName === 'TEXTAREA' || target.tagName === 'SELECT') return true
  if (target.tagName === 'INPUT') {
    const inputType = (target as HTMLInputElement).type
    return !['button', 'checkbox', 'radio', 'range', 'submit', 'reset', 'file', 'color'].includes(inputType)
  }
  return target.isContentEditable
}

function phaseBadgeVariant(phase: RecorderPhase): 'default' | 'success' | 'warning' | 'destructive' | 'muted' {
  switch (phase) {
    case 'recording':
      return 'destructive'
    case 'starting':
    case 'post_processing':
      return 'warning'
    case 'completed':
      return 'success'
    case 'error':
      return 'destructive'
    default:
      return 'muted'
  }
}

function formatDuration(sec: number): string {
  if (!Number.isFinite(sec) || sec <= 0) return '0.0s'
  if (sec < 60) return `${sec.toFixed(1)}s`
  const m = Math.floor(sec / 60)
  const s = (sec % 60).toFixed(1).padStart(4, '0')
  return `${m}:${s}`
}

export function App() {
  const connected = useVideoExporterStore((s) => s.connected)
  const connecting = useVideoExporterStore((s) => s.connecting)
  const connectionError = useVideoExporterStore((s) => s.connectionError)
  const bridgeKind = useVideoExporterStore((s) => s.bridgeKind)
  const actionNotice = useVideoExporterStore((s) => s.actionNotice)
  const actionError = useVideoExporterStore((s) => s.actionError)
  const language = useVideoExporterStore((s) => s.language)
  const config = useVideoExporterStore((s) => s.config)
  const status = useVideoExporterStore((s) => s.status)
  const services = useVideoExporterStore((s) => s.services)
  const appearance = useVideoExporterStore((s) => s.appearance)

  const [diagOpen, setDiagOpen] = React.useState(false)
  const [customWidthText, setCustomWidthText] = React.useState(String(config.width))
  const [customHeightText, setCustomHeightText] = React.useState(String(config.height))
  const [rangeStartText, setRangeStartText] = React.useState(String(config.rangeStartSeconds))
  const [rangeEndText, setRangeEndText] = React.useState(String(config.rangeEndSeconds))
  const [customVfText, setCustomVfText] = React.useState(config.customVideoFilter)
  const [extraArgsText, setExtraArgsText] = React.useState(config.extraFfmpegArgs)
  const [ffmpegPathText, setFfmpegPathText] = React.useState(config.ffmpegPathOverride)
  const [outputDirText, setOutputDirText] = React.useState(config.outputDir)

  React.useEffect(() => {
    void videoExporterStore.connect()
    return () => {
      videoExporterStore.disconnect()
    }
  }, [])

  React.useEffect(() => {
    const theme = appearance?.theme ?? 0
    const themeName = THEME_NAMES[theme] ?? 'dark'
    const root = document.documentElement
    root.dataset.theme = themeName
    root.dataset.gakuTheme = themeName
    root.classList.toggle('dark', DARK_THEMES.has(theme))
    root.style.zoom = String(appearance?.uiScale ?? 1)
  }, [appearance])

  React.useEffect(() => {
    document.documentElement.lang = language
  }, [language])

  React.useEffect(() => {
    if (!connected) return
    const client = getVideoExporterBridge()
    if (!client) return
    let active = false
    const report = (focused: boolean) => {
      if (focused === active) return
      active = focused
      void client.request('shell.setTextInputActive', { active: focused }).catch(() => {})
    }
    const onFocusIn = (e: FocusEvent) => report(isEditableTarget(e.target))
    const onFocusOut = (e: FocusEvent) => report(isEditableTarget(e.relatedTarget))
    const onBlur = () => report(false)
    document.addEventListener('focusin', onFocusIn)
    document.addEventListener('focusout', onFocusOut)
    window.addEventListener('blur', onBlur)
    return () => {
      document.removeEventListener('focusin', onFocusIn)
      document.removeEventListener('focusout', onFocusOut)
      window.removeEventListener('blur', onBlur)
      report(false)
    }
  }, [connected])

  React.useEffect(() => {
    if (bridgeKind !== 'mock') return
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key === 'F12' && !e.ctrlKey && !e.altKey && !e.shiftKey) {
        e.preventDefault()
        if (status.recording) void videoExporterStore.stopRecording()
        else if (!status.busy) void videoExporterStore.startRecording()
      }
    }
    window.addEventListener('keydown', onKeyDown)
    return () => window.removeEventListener('keydown', onKeyDown)
  }, [bridgeKind, status.recording, status.busy])

  React.useEffect(() => {
    setCustomWidthText(String(config.width))
    setCustomHeightText(String(config.height))
    setRangeStartText(String(config.rangeStartSeconds))
    setRangeEndText(String(config.rangeEndSeconds))
    setCustomVfText(config.customVideoFilter)
    setExtraArgsText(config.extraFfmpegArgs)
    setFfmpegPathText(config.ffmpegPathOverride)
    setOutputDirText(config.outputDir)
  }, [config])

  const busy = status.busy
  const alphaSelected = isAlphaCodec(config.codec)
  const matchedResolutionPreset = React.useMemo(() => {
    const found = RESOLUTION_PRESETS.find((p) => p.width === config.width && p.height === config.height)
    return found ? found.id : 'custom'
  }, [config.width, config.height])

  const commitCustomResolution = () => {
    const w = Number.parseInt(customWidthText, 10)
    const h = Number.parseInt(customHeightText, 10)
    if (!Number.isFinite(w) || !Number.isFinite(h)) return
    const evenW = Math.max(64, Math.min(4096, w & ~1))
    const evenH = Math.max(64, Math.min(4096, h & ~1))
    void videoExporterStore.updateConfig({ width: evenW, height: evenH })
  }

  const commitRange = () => {
    const s = Number.parseFloat(rangeStartText)
    const e = Number.parseFloat(rangeEndText)
    if (!Number.isFinite(s) || !Number.isFinite(e) || s < 0 || e <= s) return
    void videoExporterStore.updateConfig({ rangeStartSeconds: s, rangeEndSeconds: e })
  }

  const canStartRecording =
    connected &&
    !busy &&
    services.ffmpeg.available &&
    services.screenshot.available &&
    services.screenshot.runtimeReady &&
    services.screenshot.cameraAvailable &&
    (config.recordingMode === 'freerun' ||
      (services.clock.available && services.clock.timelineDurationSeconds > 0))

  if (!connected) {
    return (
      <div className="flex h-full min-h-full w-full flex-col items-center justify-center gap-4 bg-background p-6 text-muted-foreground">
        {connectionError ? (
          <div className="flex max-w-md flex-col items-center gap-3 rounded-md border bg-card p-6 text-center">
            <div className="flex size-10 items-center justify-center rounded-md bg-destructive/15 text-destructive">
              <RiPlugFill className="size-5" />
            </div>
            <div className="space-y-1">
              <p className="text-gaku-md font-medium text-foreground">{t(language, 'bridgeUnavailableTitle')}</p>
              <p className="text-gaku-xs leading-relaxed text-muted-foreground">{connectionError}</p>
            </div>
            <Button type="button" variant="outline" size="sm" onClick={() => void videoExporterStore.connect()}>
              <RiRefreshFill className="size-4" />
              {t(language, 'reconnect')}
            </Button>
          </div>
        ) : (
          <div className="flex flex-col items-center gap-2.5">
            <RiLoader4Fill className="size-7 animate-spin text-primary" />
            <p className="text-gaku-base">{connecting ? t(language, 'connecting') : t(language, 'initializing')}</p>
          </div>
        )}
      </div>
    )
  }

  const progressPct =
    status.targetFrames > 0
      ? Math.min(100, Math.round(status.progress * 100))
      : status.phase === 'completed'
        ? 100
        : 0

  const screenshotReady =
    services.screenshot.available && services.screenshot.runtimeReady && services.screenshot.cameraAvailable

  const encoderNames: string[] = []
  if (services.ffmpeg.encoders.h264_nvenc) {
    encoderNames.push(services.ffmpeg.nvencRuntimeVerified ? 'NVENC*' : 'NVENC')
  }
  if (services.ffmpeg.encoders.libx264) encoderNames.push('x264')
  if (services.ffmpeg.encoders.libx265) encoderNames.push('x265')
  if (services.ffmpeg.encoders.prores_ks) encoderNames.push('ProRes 4444')
  if (services.ffmpeg.encoders['libvpx-vp9']) encoderNames.push('VP9 Alpha')

  const ffmpegVersionShort = services.ffmpeg.available
    ? services.ffmpeg.version.replace(/^ffmpeg version\s+/i, '').slice(0, 32)
    : t(language, 'serviceNotFound')

  return (
    <div className="flex h-full min-h-full w-full flex-col overflow-hidden bg-background text-foreground">
      {/* Header */}
      <header className="flex w-full shrink-0 flex-wrap items-center justify-between gap-3 border-b bg-card px-5 py-3">
        <div className="flex flex-wrap items-center gap-2.5">
          <h1 className="text-gaku-title font-semibold leading-tight tracking-tight">{t(language, 'appTitle')}</h1>
          <Badge variant={phaseBadgeVariant(status.phase)} data-testid="phase-badge">
            {phaseLabel(language, status.phase)}
          </Badge>
        </div>

        <div className="flex flex-wrap items-center gap-2">
          <Button
            type="button"
            variant="outline"
            size="sm"
            disabled={busy}
            onClick={() => void videoExporterStore.refreshState()}
          >
            <RiRefreshFill className="size-4" />
            {t(language, 'refreshState')}
          </Button>
          {status.recording ? (
            <Button
              type="button"
              variant="destructive"
              data-testid="toggle-recording-btn"
              onClick={() => void videoExporterStore.stopRecording()}
            >
              <RiStopFill className="size-4" />
              {t(language, 'stopRecording')}
            </Button>
          ) : (
            <Button
              type="button"
              variant="default"
              disabled={!canStartRecording}
              data-testid="toggle-recording-btn"
              onClick={() => void videoExporterStore.startRecording()}
            >
              <RiVideoFill className="size-4" />
              {t(language, 'startRecording')}
            </Button>
          )}
        </div>
      </header>

      {/* Scrollable Main Workspace */}
      <main className="min-h-0 flex-1 space-y-4 overflow-y-auto px-5 py-4">
        {(actionError || status.lastError) && (
          <Alert variant="destructive" data-testid="error-alert">
            <RiErrorWarningFill className="size-4" />
            <AlertTitle>{t(language, 'errorAlertTitle')}</AlertTitle>
            <AlertDescription className="break-words">{actionError || status.lastError}</AlertDescription>
          </Alert>
        )}
        {status.audioWarning && (
          <Alert variant="warning" data-testid="audio-warning">
            <RiErrorWarningFill className="size-4" aria-hidden="true" />
            <AlertTitle>{t(language, 'audioWarningTitle')}</AlertTitle>
            <AlertDescription className="break-words">
              {status.audioOmitted && status.phase !== 'error' && <p>{t(language, 'audioOmitted')}</p>}
              <p>{status.audioWarning}</p>
            </AlertDescription>
          </Alert>
        )}
        {actionNotice && !actionError && (
          <Alert variant="info">
            <RiCheckboxCircleFill className="size-4" />
            <AlertDescription className="break-words">{actionNotice}</AlertDescription>
          </Alert>
        )}

        {/* Compact Collapsible Service Status & Diagnostic Table */}
        <section className="rounded-md border bg-card" data-testid="service-status">
          <button
            type="button"
            aria-expanded={diagOpen}
            data-testid="service-status-toggle"
            className="flex w-full items-center justify-between gap-3 px-3.5 py-2 text-left text-gaku-xs transition-colors hover:bg-muted/40"
            onClick={() => setDiagOpen((prev) => !prev)}
          >
            <span className="flex flex-wrap items-center gap-x-3 gap-y-1 text-muted-foreground">
              <span className="font-medium text-foreground">{t(language, 'serviceSummaryLabel')}</span>
              <span>
                {t(language, 'serviceScreenshot')}:{' '}
                <span className={screenshotReady ? 'text-success' : 'text-warning'}>
                  {services.screenshot.available
                    ? screenshotReady
                      ? t(language, 'serviceConnected')
                      : t(language, 'serviceWaitingCamera')
                    : t(language, 'serviceDisconnected')}
                </span>
              </span>
              <span>
                {t(language, 'serviceClock')}:{' '}
                <span className={services.clock.available ? 'text-success' : 'text-warning'}>
                  {services.clock.available
                    ? services.clock.timelineDurationSeconds > 0
                      ? formatDuration(services.clock.timelineDurationSeconds)
                      : t(language, 'serviceNoTrack')
                    : t(language, 'serviceDisconnected')}
                </span>
              </span>
              <span>
                {t(language, 'serviceAudio')}:{' '}
                <span className={services.audio.available ? 'text-foreground' : 'text-muted-foreground'}>
                  {services.audio.available ? services.audio.activePresetId || 'off' : t(language, 'serviceDisconnected')}
                </span>
              </span>
              <span>
                {t(language, 'serviceFfmpeg')}:{' '}
                <span className={services.ffmpeg.available ? 'text-success' : 'text-destructive'}>
                  {ffmpegVersionShort}
                </span>
              </span>
            </span>
            {diagOpen ? (
              <RiArrowDownSLine className="size-4 shrink-0 text-muted-foreground" />
            ) : (
              <RiArrowRightSLine className="size-4 shrink-0 text-muted-foreground" />
            )}
          </button>

          {diagOpen && (
            <div className="border-t" data-testid="service-status-table">
              <table className="w-full border-collapse text-gaku-xs">
                <thead>
                  <tr className="border-b bg-muted/30 text-left text-muted-foreground">
                    <th className="px-3.5 py-1.5 font-medium">{t(language, 'serviceNameCol')}</th>
                    <th className="px-3.5 py-1.5 font-medium">{t(language, 'serviceStatusCol')}</th>
                    <th className="px-3.5 py-1.5 font-medium">{t(language, 'serviceDetailCol')}</th>
                  </tr>
                </thead>
                <tbody className="divide-y">
                  <tr>
                    <td className="px-3.5 py-1.5 font-medium">{t(language, 'serviceScreenshot')}</td>
                    <td className="px-3.5 py-1.5">
                      <Badge variant={screenshotReady ? 'success' : services.screenshot.available ? 'warning' : 'destructive'}>
                        {services.screenshot.available
                          ? screenshotReady
                            ? t(language, 'serviceConnected')
                            : t(language, 'serviceWaitingCamera')
                          : t(language, 'serviceDisconnected')}
                      </Badge>
                    </td>
                    <td className="px-3.5 py-1.5 font-mono text-muted-foreground">
                      {services.screenshot.available ? `${services.screenshot.maxDimension}px` : '-'}
                      {services.screenshot.greenScreenDetected ? ` · ${t(language, 'greenScreenTag')}` : ''}
                    </td>
                  </tr>
                  <tr>
                    <td className="px-3.5 py-1.5 font-medium">{t(language, 'serviceClock')}</td>
                    <td className="px-3.5 py-1.5">
                      <Badge variant={services.clock.available ? 'success' : 'warning'}>
                        {services.clock.available
                          ? services.clock.timelineDurationSeconds > 0
                            ? t(language, 'serviceTrackLoaded')
                            : t(language, 'serviceNoTrack')
                          : t(language, 'serviceDisconnected')}
                      </Badge>
                    </td>
                    <td className="px-3.5 py-1.5 text-muted-foreground">
                      {services.clock.available && services.clock.timelineDurationSeconds > 0
                        ? `${services.clock.trackTitle || t(language, 'serviceTrackLoaded')} (${formatDuration(services.clock.timelineDurationSeconds)})`
                        : '-'}
                    </td>
                  </tr>
                  <tr>
                    <td className="px-3.5 py-1.5 font-medium">{t(language, 'serviceAudio')}</td>
                    <td className="px-3.5 py-1.5">
                      <Badge variant={services.audio.available ? 'success' : 'muted'}>
                        {services.audio.available ? t(language, 'serviceConnected') : t(language, 'serviceDisconnected')}
                      </Badge>
                    </td>
                    <td className="px-3.5 py-1.5 font-mono text-muted-foreground">
                      {services.audio.available ? services.audio.activePresetId || 'off' : '-'}
                    </td>
                  </tr>
                  <tr>
                    <td className="px-3.5 py-1.5 font-medium">{t(language, 'serviceFfmpeg')}</td>
                    <td className="px-3.5 py-1.5">
                      <Badge variant={services.ffmpeg.available ? 'success' : 'destructive'}>
                        {ffmpegVersionShort}
                      </Badge>
                    </td>
                    <td className="px-3.5 py-1.5 font-mono text-muted-foreground">
                      {encoderNames.length > 0 ? `${t(language, 'encodersLabel')}: ${encoderNames.join(', ')}` : '-'}
                    </td>
                  </tr>
                </tbody>
              </table>
            </div>
          )}
        </section>

        {/* Live Recording Progress */}
        <Card data-testid="progress-section">
          <CardHeader className="pb-2.5">
            <div className="flex flex-wrap items-center justify-between gap-2">
              <CardTitle className="text-gaku-md">{t(language, 'progressTitle')}</CardTitle>
              <span className="text-gaku-xs text-muted-foreground">
                {status.phaseMessage || phaseLabel(language, status.phase)}
              </span>
            </div>
          </CardHeader>
          <CardContent className="space-y-3">
            <Progress value={progressPct} />
            <div className="grid grid-cols-2 divide-y rounded-md border sm:grid-cols-5 sm:divide-x sm:divide-y-0">
              <div className="px-3 py-2">
                <div className="text-gaku-xs text-muted-foreground">{t(language, 'metricCaptured')}</div>
                <div className="font-mono text-gaku-base font-semibold" data-testid="hud-captured">
                  {status.capturedFrames}
                  {status.targetFrames > 0 ? ` / ${status.targetFrames}` : ''}
                </div>
              </div>
              <div className="px-3 py-2">
                <div className="text-gaku-xs text-muted-foreground">{t(language, 'metricEncoded')}</div>
                <div className="font-mono text-gaku-base font-semibold" data-testid="hud-encoded">
                  {status.encodedFrames}
                </div>
              </div>
              <div className="px-3 py-2">
                <div className="text-gaku-xs text-muted-foreground">{t(language, 'metricFps')}</div>
                <div className="font-mono text-gaku-base font-semibold" data-testid="hud-fps">
                  {status.fps.toFixed(1)} fps
                </div>
              </div>
              <div className="px-3 py-2">
                <div className="text-gaku-xs text-muted-foreground">{t(language, 'metricElapsed')}</div>
                <div className="font-mono text-gaku-base font-semibold" data-testid="hud-elapsed">
                  {formatDuration(status.elapsedSec)}
                </div>
              </div>
              <div className="px-3 py-2">
                <div className="text-gaku-xs text-muted-foreground">{t(language, 'metricPhase')}</div>
                <div className="truncate text-gaku-base font-semibold" data-testid="hud-phase">
                  {phaseLabel(language, status.phase)}
                </div>
              </div>
            </div>

            {status.lastOutputPath && (
              <div className="flex flex-wrap items-center justify-between gap-2.5 rounded-md border bg-muted/40 px-3 py-2 text-gaku-xs">
                <div className="min-w-0 flex-1 break-all font-mono text-foreground" title={status.lastOutputPath} data-testid="hud-output-path">
                  {t(language, 'recentOutputPrefix')}
                  {status.lastOutputPath}
                </div>
                <Button
                  type="button"
                  variant="outline"
                  size="sm"
                  className="shrink-0"
                  onClick={() => void videoExporterStore.openFolder(true)}
                >
                  <RiFolderOpenFill className="size-4" />
                  {t(language, 'locateFile')}
                </Button>
              </div>
            )}
          </CardContent>
        </Card>

        {/* Two-column settings grid */}
        <div className="grid grid-cols-1 gap-4 lg:grid-cols-2">
          {/* Resolution, FPS & Recording Scope */}
          <Card>
            <CardHeader className="pb-3">
              <CardTitle className="text-gaku-md">{t(language, 'sectionVideoScope')}</CardTitle>
            </CardHeader>
            <CardContent className="space-y-3.5">
              <div className="space-y-1.5">
                <Label htmlFor="resolution-preset">{t(language, 'resolutionPresetLabel')}</Label>
                <Select
                  value={matchedResolutionPreset}
                  disabled={busy}
                  onValueChange={(val) => {
                    const preset = RESOLUTION_PRESETS.find((p) => p.id === val)
                    if (preset) {
                      void videoExporterStore.updateConfig({ width: preset.width, height: preset.height })
                    }
                  }}
                >
                  <SelectTrigger id="resolution-preset" aria-label={t(language, 'resolutionPresetLabel')}>
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    {RESOLUTION_PRESETS.map((p) => (
                      <SelectItem key={p.id} value={p.id}>
                        {resolutionPresetLabel(language, p.id, p.label)}
                      </SelectItem>
                    ))}
                    <SelectItem value="custom">
                      {t(language, 'resolutionCustomPrefix')} ({config.width}×{config.height})
                    </SelectItem>
                  </SelectContent>
                </Select>
              </div>

              <div className="grid grid-cols-2 gap-2.5">
                <div className="space-y-1.5">
                  <Label htmlFor="custom-width">{t(language, 'widthLabel')}</Label>
                  <Input
                    id="custom-width"
                    type="number"
                    min={64}
                    max={4096}
                    step={2}
                    disabled={busy}
                    className="font-mono"
                    value={customWidthText}
                    onChange={(e) => setCustomWidthText(e.target.value)}
                    onBlur={commitCustomResolution}
                    onKeyDown={(e) => e.key === 'Enter' && commitCustomResolution()}
                  />
                </div>
                <div className="space-y-1.5">
                  <Label htmlFor="custom-height">{t(language, 'heightLabel')}</Label>
                  <Input
                    id="custom-height"
                    type="number"
                    min={64}
                    max={4096}
                    step={2}
                    disabled={busy}
                    className="font-mono"
                    value={customHeightText}
                    onChange={(e) => setCustomHeightText(e.target.value)}
                    onBlur={commitCustomResolution}
                    onKeyDown={(e) => e.key === 'Enter' && commitCustomResolution()}
                  />
                </div>
              </div>

              <div className="space-y-1.5">
                <Label id="fps-group-label">{t(language, 'fpsLabel')}</Label>
                <div
                  role="group"
                  aria-labelledby="fps-group-label"
                  className="grid grid-cols-2 gap-2 sm:grid-cols-4"
                >
                  {FPS_PRESETS.map((fps) => (
                    <Button
                      key={fps}
                      type="button"
                      size="sm"
                      disabled={busy}
                      variant={config.fps === fps ? 'default' : 'outline'}
                      onClick={() => void videoExporterStore.updateConfig({ fps })}
                    >
                      {fps} FPS
                    </Button>
                  ))}
                </div>
              </div>

              <Separator />

              <div className="space-y-1.5">
                <Label htmlFor="recording-mode">{t(language, 'recordingModeLabel')}</Label>
                <Select
                  value={config.recordingMode}
                  disabled={busy}
                  onValueChange={(val) =>
                    void videoExporterStore.updateConfig({ recordingMode: val as RecordingMode })
                  }
                >
                  <SelectTrigger id="recording-mode" aria-label={t(language, 'recordingModeLabel')}>
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    <SelectItem value="lockstep_full">{recordingModeLabel(language, 'lockstep_full')}</SelectItem>
                    <SelectItem value="lockstep_range">{recordingModeLabel(language, 'lockstep_range')}</SelectItem>
                    <SelectItem value="freerun">{recordingModeLabel(language, 'freerun')}</SelectItem>
                  </SelectContent>
                </Select>
              </div>

              {config.recordingMode === 'lockstep_range' && (
                <div className="grid grid-cols-2 gap-2.5">
                  <div className="space-y-1.5">
                    <Label htmlFor="range-start">{t(language, 'rangeStartLabel')}</Label>
                    <Input
                      id="range-start"
                      type="number"
                      min={0}
                      step={0.1}
                      disabled={busy}
                      className="font-mono"
                      value={rangeStartText}
                      onChange={(e) => setRangeStartText(e.target.value)}
                      onBlur={commitRange}
                      onKeyDown={(e) => e.key === 'Enter' && commitRange()}
                    />
                  </div>
                  <div className="space-y-1.5">
                    <Label htmlFor="range-end">{t(language, 'rangeEndLabel')}</Label>
                    <Input
                      id="range-end"
                      type="number"
                      min={0.1}
                      step={0.1}
                      disabled={busy}
                      className="font-mono"
                      value={rangeEndText}
                      onChange={(e) => setRangeEndText(e.target.value)}
                      onBlur={commitRange}
                      onKeyDown={(e) => e.key === 'Enter' && commitRange()}
                    />
                  </div>
                </div>
              )}
            </CardContent>
          </Card>

          {/* Video Codec, Alpha & Quality */}
          <Card>
            <CardHeader className="pb-3">
              <CardTitle className="text-gaku-md">{t(language, 'sectionCodecAlpha')}</CardTitle>
            </CardHeader>
            <CardContent className="space-y-3.5">
              <div className="space-y-1.5">
                <Label htmlFor="video-codec">{t(language, 'codecLabel')}</Label>
                <Select
                  value={config.codec}
                  disabled={busy}
                  onValueChange={(val) =>
                    void videoExporterStore.updateConfig({ codec: val as VideoCodec })
                  }
                >
                  <SelectTrigger id="video-codec" aria-label={t(language, 'codecLabel')}>
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    {CODEC_OPTIONS.map((opt) => (
                      <SelectItem key={opt.value} value={opt.value}>
                        {codecLabel(language, opt.value)}
                      </SelectItem>
                    ))}
                  </SelectContent>
                </Select>
              </div>

              {alphaSelected ? (
                <div className="space-y-1.5">
                  <Label htmlFor="alpha-mode">{t(language, 'alphaModeLabel')}</Label>
                  <Select
                    value={config.alphaMode}
                    disabled={busy}
                    onValueChange={(val) =>
                      void videoExporterStore.updateConfig({ alphaMode: val as AlphaMode })
                    }
                  >
                    <SelectTrigger id="alpha-mode" aria-label={t(language, 'alphaModeLabel')}>
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      <SelectItem value="auto">{alphaModeLabel(language, 'auto')}</SelectItem>
                      <SelectItem value="force_transparent">{alphaModeLabel(language, 'force_transparent')}</SelectItem>
                      <SelectItem value="opaque">{alphaModeLabel(language, 'opaque')}</SelectItem>
                    </SelectContent>
                  </Select>
                </div>
              ) : (
                <div className="space-y-1.5">
                  <Label htmlFor="pixel-format">{t(language, 'pixelFormatLabel')}</Label>
                  <Select
                    value={config.pixelFormat}
                    disabled={busy}
                    onValueChange={(val) =>
                      void videoExporterStore.updateConfig({ pixelFormat: val as PixelFormat })
                    }
                  >
                    <SelectTrigger id="pixel-format" aria-label={t(language, 'pixelFormatLabel')}>
                      <SelectValue />
                    </SelectTrigger>
                    <SelectContent>
                      <SelectItem value="yuv420p">yuv420p</SelectItem>
                      <SelectItem value="yuv444p">yuv444p</SelectItem>
                    </SelectContent>
                  </Select>
                </div>
              )}

              <div className="space-y-2">
                <div className="flex items-center justify-between">
                  <Label htmlFor="crf-slider">{t(language, 'crfLabel')}</Label>
                  <span className="font-mono text-gaku-sm text-muted-foreground">{config.crf}</span>
                </div>
                <div className="flex h-gaku-control items-center">
                  <Slider
                    id="crf-slider"
                    aria-label={t(language, 'crfLabel')}
                    min={14}
                    max={28}
                    step={1}
                    disabled={busy}
                    value={[config.crf]}
                    onValueCommit={(vals) => {
                      if (vals[0] !== undefined) {
                        void videoExporterStore.updateConfig({ crf: vals[0] })
                      }
                    }}
                  />
                </div>
                <div className="flex justify-between text-gaku-xs text-muted-foreground">
                  <span>14</span>
                  <span>21</span>
                  <span>28</span>
                </div>
              </div>
            </CardContent>
          </Card>
        </div>

        {/* Audio, Post-Processing & Paths */}
        <Card>
          <CardHeader className="pb-3">
            <CardTitle className="text-gaku-md">{t(language, 'sectionPostPaths')}</CardTitle>
          </CardHeader>
          <CardContent className="space-y-3.5">
            <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
              <div className="flex items-center justify-between gap-3 py-1">
                <Label htmlFor="mux-audio-switch" className="cursor-pointer text-gaku-base font-medium">
                  {t(language, 'muxAudioLabel')}
                </Label>
                <Switch
                  id="mux-audio-switch"
                  checked={config.muxAudio}
                  disabled={busy}
                  onCheckedChange={(checked) => void videoExporterStore.updateConfig({ muxAudio: checked })}
                />
              </div>

              <div className="flex items-center justify-between gap-3 py-1">
                <Label htmlFor="bake-audio-switch" className="cursor-pointer text-gaku-base font-medium">
                  {t(language, 'bakeAudioLabel')}
                </Label>
                <Switch
                  id="bake-audio-switch"
                  checked={config.bakeAudioEffects}
                  disabled={busy || !config.muxAudio}
                  onCheckedChange={(checked) =>
                    void videoExporterStore.updateConfig({ bakeAudioEffects: checked })
                  }
                />
              </div>
            </div>

            <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
              <div className="space-y-1.5">
                <Label htmlFor="post-filter-preset">{t(language, 'postFilterLabel')}</Label>
                <Select
                  value={config.postFilterPreset}
                  disabled={busy}
                  onValueChange={(val) =>
                    void videoExporterStore.updateConfig({ postFilterPreset: val as PostFilterPreset })
                  }
                >
                  <SelectTrigger id="post-filter-preset" aria-label={t(language, 'postFilterLabel')}>
                    <SelectValue />
                  </SelectTrigger>
                  <SelectContent>
                    {POST_FILTER_OPTIONS.map((opt) => (
                      <SelectItem key={opt.value} value={opt.value}>
                        {postFilterLabel(language, opt.value)}
                      </SelectItem>
                    ))}
                  </SelectContent>
                </Select>
              </div>

              <div className="space-y-1.5">
                <Label htmlFor="extra-ffmpeg-args">{t(language, 'extraFfmpegArgsLabel')}</Label>
                <Input
                  id="extra-ffmpeg-args"
                  placeholder={t(language, 'extraFfmpegArgsPlaceholder')}
                  disabled={busy}
                  className="font-mono"
                  value={extraArgsText}
                  onChange={(e) => setExtraArgsText(e.target.value)}
                  onBlur={() =>
                    extraArgsText !== config.extraFfmpegArgs &&
                    void videoExporterStore.updateConfig({ extraFfmpegArgs: extraArgsText })
                  }
                  onKeyDown={(e) =>
                    e.key === 'Enter' &&
                    void videoExporterStore.updateConfig({ extraFfmpegArgs: extraArgsText })
                  }
                />
              </div>
            </div>

            {config.postFilterPreset === 'custom' && (
              <div className="space-y-1.5">
                <Label htmlFor="custom-vf">{t(language, 'customVfLabel')}</Label>
                <Input
                  id="custom-vf"
                  placeholder={t(language, 'customVfPlaceholder')}
                  disabled={busy}
                  className="font-mono"
                  value={customVfText}
                  onChange={(e) => setCustomVfText(e.target.value)}
                  onBlur={() =>
                    customVfText !== config.customVideoFilter &&
                    void videoExporterStore.updateConfig({ customVideoFilter: customVfText })
                  }
                  onKeyDown={(e) =>
                    e.key === 'Enter' &&
                    void videoExporterStore.updateConfig({ customVideoFilter: customVfText })
                  }
                />
              </div>
            )}

            <Separator />

            <div className="grid grid-cols-1 gap-3.5 sm:grid-cols-2">
              <div className="space-y-1.5">
                <Label htmlFor="ffmpeg-path">{t(language, 'ffmpegPathLabel')}</Label>
                <div className="flex flex-wrap items-center gap-2">
                  <Input
                    id="ffmpeg-path"
                    placeholder={t(language, 'ffmpegPathPlaceholder')}
                    disabled={busy}
                    className="min-w-[180px] flex-1 font-mono"
                    value={ffmpegPathText}
                    onChange={(e) => setFfmpegPathText(e.target.value)}
                    onBlur={() =>
                      ffmpegPathText !== config.ffmpegPathOverride &&
                      void videoExporterStore.probeFfmpeg(ffmpegPathText)
                    }
                    onKeyDown={(e) =>
                      e.key === 'Enter' && void videoExporterStore.probeFfmpeg(ffmpegPathText)
                    }
                  />
                  <Button
                    type="button"
                    variant="outline"
                    size="sm"
                    className="shrink-0"
                    disabled={busy}
                    onClick={() => void videoExporterStore.browseFfmpeg()}
                  >
                    {t(language, 'browse')}
                  </Button>
                  <Button
                    type="button"
                    variant="outline"
                    size="sm"
                    className="shrink-0"
                    disabled={busy}
                    onClick={() => void videoExporterStore.probeFfmpeg(ffmpegPathText)}
                  >
                    <RiSearchLine className="size-4" />
                    {t(language, 'probe')}
                  </Button>
                </div>
              </div>

              <div className="space-y-1.5">
                <Label htmlFor="output-dir">{t(language, 'outputDirLabel')}</Label>
                <div className="flex flex-wrap items-center gap-2">
                  <Input
                    id="output-dir"
                    disabled={busy}
                    className="min-w-[180px] flex-1 font-mono"
                    value={outputDirText}
                    onChange={(e) => setOutputDirText(e.target.value)}
                    onBlur={() =>
                      outputDirText !== config.outputDir &&
                      void videoExporterStore.updateConfig({ outputDir: outputDirText })
                    }
                    onKeyDown={(e) =>
                      e.key === 'Enter' &&
                      void videoExporterStore.updateConfig({ outputDir: outputDirText })
                    }
                  />
                  <Button
                    type="button"
                    variant="outline"
                    size="sm"
                    className="shrink-0"
                    onClick={() => void videoExporterStore.openFolder(false)}
                  >
                    <RiFolderOpenFill className="size-4" />
                    {t(language, 'openFolder')}
                  </Button>
                </div>
              </div>
            </div>
          </CardContent>
        </Card>
      </main>
    </div>
  )
}

export default App
