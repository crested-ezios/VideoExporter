import { act, fireEvent, render, screen, waitFor } from '@testing-library/react'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { App } from '../App'
import { MockVideoExporterBridgeClient, setDisableAutoMockForTest } from '../bridge'
import { cn } from '../lib/utils'
import { videoExporterStore } from '../store'

async function renderConnectedApp() {
  await act(async () => {
    render(<App />)
  })
  await waitFor(() => {
    expect(screen.getByTestId('service-status')).toBeInTheDocument()
  })
}

describe('VideoExporter UI & Store', () => {
  let mockClient: MockVideoExporterBridgeClient

  beforeEach(() => {
    setDisableAutoMockForTest(false)
    mockClient = new MockVideoExporterBridgeClient()
    videoExporterStore.resetForTest(mockClient)
  })

  afterEach(() => {
    mockClient.close()
    videoExporterStore.resetForTest(null)
    setDisableAutoMockForTest(false)
    vi.useRealTimers()
  })

  it('connects and renders compact service summary and expandable diagnostic table', async () => {
    await renderConnectedApp()

    expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('视频导出')

    const serviceStatus = screen.getByTestId('service-status')
    expect(serviceStatus).toHaveTextContent('ScreenshotManager: 就绪')
    expect(serviceStatus).toHaveTextContent('录制时钟: 2:12.5')
    expect(serviceStatus).toHaveTextContent('GakuAudio: concert_hall')
    expect(serviceStatus).toHaveTextContent('FFmpeg: n7.1.1-preview')
    expect(screen.queryByTestId('service-status-table')).not.toBeInTheDocument()

    await act(async () => {
      fireEvent.click(screen.getByTestId('service-status-toggle'))
    })
    const table = screen.getByTestId('service-status-table')
    expect(table).toHaveTextContent('4096px')
    expect(table).toHaveTextContent('绿幕透明')
    expect(table).toHaveTextContent('Campus Mode!! (Preview)')
    expect(table).toHaveTextContent('NVENC*')
    expect(table).toHaveTextContent('ProRes 4444')
    expect(table).toHaveTextContent('VP9 Alpha')
  })

  it('updates FPS, custom resolution, and recording scope range inputs', async () => {
    await renderConnectedApp()

    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: '120 FPS' }))
    })
    await waitFor(() => {
      expect(videoExporterStore.getState().config.fps).toBe(120)
    })

    const widthInput = screen.getByLabelText('宽度 (px)') as HTMLInputElement
    const heightInput = screen.getByLabelText('高度 (px)') as HTMLInputElement
    await act(async () => {
      fireEvent.change(widthInput, { target: { value: '3840' } })
      fireEvent.change(heightInput, { target: { value: '2160' } })
      fireEvent.blur(heightInput)
    })
    await waitFor(() => {
      expect(videoExporterStore.getState().config.width).toBe(3840)
      expect(videoExporterStore.getState().config.height).toBe(2160)
    })

    await act(async () => {
      await videoExporterStore.updateConfig({ recordingMode: 'lockstep_range' })
    })
    expect(screen.getByLabelText('开始时间 (秒)')).toBeInTheDocument()
    expect(screen.getByLabelText('结束时间 (秒)')).toBeInTheDocument()
  })

  it('shows alpha capture controls for ProRes 4444 and VP9 and custom -vf for custom preset', async () => {
    await renderConnectedApp()

    expect(screen.queryByLabelText('透明通道')).not.toBeInTheDocument()
    await act(async () => {
      await videoExporterStore.updateConfig({ codec: 'prores_ks' })
    })
    expect(screen.getByLabelText('透明通道')).toBeInTheDocument()

    await act(async () => {
      await videoExporterStore.updateConfig({ postFilterPreset: 'custom' })
    })
    const vfInput = screen.getByLabelText('自定义 -vf 滤镜')
    expect(vfInput).toBeInTheDocument()
    await act(async () => {
      fireEvent.change(vfInput, { target: { value: 'unsharp=5:5:1.0:5:5:0.0' } })
      fireEvent.blur(vfInput)
    })
    await waitFor(() => {
      expect(videoExporterStore.getState().config.customVideoFilter).toBe('unsharp=5:5:1.0:5:5:0.0')
    })
  })

  it('starts and stops recording and updates live progress metrics', async () => {
    await renderConnectedApp()

    const reqSpy = vi.spyOn(mockClient, 'request')
    await act(async () => {
      fireEvent.click(screen.getByTestId('toggle-recording-btn'))
    })

    await waitFor(() => {
      expect(videoExporterStore.getState().status.recording).toBe(true)
    })
    expect(reqSpy).toHaveBeenCalledWith('recording.start', {})
    expect(screen.getByTestId('phase-badge')).toHaveTextContent('录制中')

    act(() => {
      const snap = structuredClone(videoExporterStore.getState())
      mockClient.emit('state.changed', {
        config: snap.config,
        services: snap.services,
        appearance: snap.appearance,
        language: snap.language,
        status: {
          ...snap.status,
          phase: 'recording',
          recording: true,
          busy: true,
          capturedFrames: 48,
          encodedFrames: 44,
          targetFrames: 120,
          fps: 59.4,
          elapsedSec: 0.8,
          progress: 0.4,
          phaseMessage: '正在锁步录制',
        },
      })
    })

    expect(screen.getByTestId('hud-captured')).toHaveTextContent('48 / 120')
    expect(screen.getByTestId('hud-encoded')).toHaveTextContent('44')
    expect(screen.getByTestId('hud-fps')).toHaveTextContent('59.4 fps')

    await act(async () => {
      fireEvent.click(screen.getByTestId('toggle-recording-btn'))
    })
    await waitFor(() => {
      expect(videoExporterStore.getState().status.phase).toBe('completed')
    })
    expect(screen.getByTestId('hud-output-path')).toHaveTextContent('Campus_Mode_1920x1080_60fps.mp4')
  })

  it.each([
    'The GakuAudio Live music source service is missing.',
    'vgmstream could not decode the Live FSB5.',
    'Could not mux Native Live audio. FFmpeg exited with code 1.',
  ])('keeps an audio export warning visible on completion (%s)', async (audioWarning) => {
    await renderConnectedApp()
    expect(screen.queryByTestId('audio-warning')).not.toBeInTheDocument()

    act(() => {
      const { config, services, appearance, language, status } = videoExporterStore.getState()
      mockClient.emit('state.changed', {
        config: { ...config, muxAudio: true },
        services,
        appearance,
        language,
        status: { ...status, phase: 'completed', audioWarning, audioOmitted: true },
      })
    })

    const warning = screen.getByRole('alert')
    expect(warning).toHaveTextContent('音频导出警告')
    expect(warning).toHaveTextContent('仅导出视频。')
    expect(warning).toHaveTextContent(audioWarning)

    act(() => {
      const { config, services, appearance, language, status } = videoExporterStore.getState()
      mockClient.emit('state.changed', {
        config: { ...config, muxAudio: false },
        services,
        appearance,
        language,
        status: { ...status, audioWarning: '', audioOmitted: false },
      })
    })

    expect(screen.queryByTestId('audio-warning')).not.toBeInTheDocument()
  })

  it('reports dry BGM without saying the export is video-only', async () => {
    await renderConnectedApp()

    const audioWarning = 'Could not bake Native Live audio effects. Using dry BGM.'
    act(() => {
      const { config, services, appearance, language, status } = videoExporterStore.getState()
      mockClient.emit('state.changed', {
        config,
        services,
        appearance,
        language,
        status: { ...status, phase: 'completed', audioWarning, audioOmitted: false },
      })
    })

    const warning = screen.getByTestId('audio-warning')
    expect(warning).toHaveTextContent(audioWarning)
    expect(warning).not.toHaveTextContent('仅导出视频。')
  })

  it('invokes ffmpeg.browse, ffmpeg.probe, folder.open and syncs host theme', async () => {
    await renderConnectedApp()
    const reqSpy = vi.spyOn(mockClient, 'request')

    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: '浏览…' }))
    })
    await waitFor(() => {
      expect(reqSpy).toHaveBeenCalledWith('ffmpeg.browse', {})
    })

    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: '探测' }))
    })
    await waitFor(() => {
      expect(reqSpy).toHaveBeenCalledWith('ffmpeg.probe', {
        path: 'C:\\Tools\\ffmpeg\\bin\\ffmpeg.exe',
      })
    })

    await act(async () => {
      fireEvent.click(screen.getByRole('button', { name: '打开目录' }))
    })
    await waitFor(() => {
      expect(reqSpy).toHaveBeenCalledWith(
        'folder.open',
        expect.objectContaining({ selectLastOutput: false }),
      )
    })

    act(() => {
      mockClient.setAppearance(3, 1.25)
    })
    await waitFor(() => {
      expect(document.documentElement.dataset.theme).toBe('apple-light')
      expect(document.documentElement.dataset.gakuTheme).toBe('apple-light')
      expect(document.documentElement.classList.contains('dark')).toBe(false)
      expect(document.documentElement.style.zoom).toBe('1.25')
    })
  })

  it('syncs 4 host languages via language.changed and updates documentElement.lang', async () => {
    await renderConnectedApp()
    expect(document.documentElement.lang).toBe('zh-CN')

    act(() => {
      mockClient.setLanguage('en')
    })
    await waitFor(() => {
      expect(document.documentElement.lang).toBe('en')
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('Video export')
      expect(screen.getByTestId('phase-badge')).toHaveTextContent('Idle')
    })

    act(() => {
      mockClient.setLanguage('zh-TW')
    })
    await waitFor(() => {
      expect(document.documentElement.lang).toBe('zh-TW')
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('影片匯出')
    })

    act(() => {
      mockClient.setLanguage('ja')
    })
    await waitFor(() => {
      expect(document.documentElement.lang).toBe('ja')
      expect(screen.getByRole('heading', { level: 1 })).toHaveTextContent('動画書き出し')
    })
  })

  it('shows unavailable screen when no bridge is present', async () => {
    setDisableAutoMockForTest(true)
    videoExporterStore.resetForTest(null)
    await act(async () => {
      render(<App />)
    })

    await waitFor(() => {
      expect(screen.getByText('无法连接插件桥接')).toBeInTheDocument()
    })
  })

  it('preserves foreground text colors when merging custom text-gaku-* font-size tokens', async () => {
    const merged = cn('bg-primary text-primary-foreground', 'text-gaku-base').split(/\s+/)
    expect(merged).toContain('bg-primary')
    expect(merged).toContain('text-primary-foreground')
    expect(merged).toContain('text-gaku-base')

    const overriddenSize = cn('text-gaku-base text-primary-foreground', 'text-gaku-sm').split(/\s+/)
    expect(overriddenSize).toContain('text-primary-foreground')
    expect(overriddenSize).toContain('text-gaku-sm')
    expect(overriddenSize).not.toContain('text-gaku-base')

    setDisableAutoMockForTest(false)
    videoExporterStore.resetForTest(mockClient)
    await renderConnectedApp()

    const startBtn = screen.getByTestId('toggle-recording-btn')
    expect(startBtn.className.split(/\s+/)).toContain('text-primary-foreground')
    expect(startBtn.className.split(/\s+/)).toContain('text-gaku-base')

    const activeFpsBtn = screen.getByRole('button', { name: '60 FPS' })
    expect(activeFpsBtn.className.split(/\s+/)).toContain('text-primary-foreground')
    expect(activeFpsBtn.className.split(/\s+/)).toContain('text-gaku-sm')
  })
})
