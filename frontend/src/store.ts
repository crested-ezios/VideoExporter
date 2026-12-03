import { useSyncExternalStore } from 'react'
import { getVideoExporterBridge, setVideoExporterBridge } from './bridge'
import {
  msgActionFailed,
  msgFfmpegProbeOk,
  msgFfmpegSelected,
  msgFolderOpened,
  normalizeUiLanguage,
  t,
} from './i18n'
import {
  DEFAULT_CONFIG,
  DEFAULT_SERVICES,
  DEFAULT_STATUS,
  type AppearanceInfo,
  type RecorderConfig,
  type RecorderStatus,
  type ServiceStatuses,
  type UiLanguage,
  type VideoExporterBridgeClient,
  type VideoExporterStateSnapshot,
} from './protocol'

export interface StoreState {
  connected: boolean
  connecting: boolean
  bridgeKind: 'webview2' | 'mock' | null
  connectionError: string | null
  actionNotice: string | null
  actionError: string | null
  language: UiLanguage
  config: RecorderConfig
  status: RecorderStatus
  services: ServiceStatuses
  appearance: AppearanceInfo
}

function initialStoreState(): StoreState {
  return {
    connected: false,
    connecting: false,
    bridgeKind: null,
    connectionError: null,
    actionNotice: null,
    actionError: null,
    language: 'zh-CN',
    config: { ...DEFAULT_CONFIG },
    status: { ...DEFAULT_STATUS },
    services: structuredClone(DEFAULT_SERVICES),
    appearance: { theme: 0, uiScale: 1, language: 'zh-CN' },
  }
}

class VideoExporterStore {
  private state: StoreState = initialStoreState()
  private listeners = new Set<() => void>()
  private unsubscribes: Array<() => void> = []
  private activeClient: VideoExporterBridgeClient | null = null
  private bootCounter = 0

  getState = (): StoreState => this.state

  subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener)
    return () => {
      this.listeners.delete(listener)
    }
  }

  private setState(updater: (prev: StoreState) => StoreState): void {
    this.state = updater(this.state)
    for (const listener of this.listeners) {
      listener()
    }
  }

  private applySnapshot(snap: VideoExporterStateSnapshot): void {
    this.setState((prev) => {
      const nextLang = normalizeUiLanguage(snap.language ?? snap.appearance?.language ?? prev.language)
      return {
        ...prev,
        language: nextLang,
        config: snap.config,
        status: snap.status,
        services: snap.services,
        appearance: snap.appearance ?? prev.appearance,
      }
    })
  }

  async connect(): Promise<void> {
    const bootId = ++this.bootCounter
    this.cleanupSubscriptions()
    const client = getVideoExporterBridge()
    if (!client) {
      this.setState((prev) => ({
        ...prev,
        connected: false,
        connecting: false,
        bridgeKind: null,
        connectionError: t(prev.language, 'bridgeUnavailableHelp'),
      }))
      return
    }

    this.activeClient = client
    this.setState((prev) => ({
      ...prev,
      connecting: true,
      connectionError: null,
      bridgeKind: client.kind,
    }))

    try {
      await client.request('bridge.hello', {})
      if (bootId !== this.bootCounter) return

      this.unsubscribes.push(
        client.on('state.changed', (snap) => {
          if (bootId !== this.bootCounter) return
          this.applySnapshot(snap)
        }),
        client.on('appearance.changed', (appearance) => {
          if (bootId !== this.bootCounter) return
          this.setState((prev) => ({
            ...prev,
            appearance,
            language: appearance.language ? normalizeUiLanguage(appearance.language) : prev.language,
          }))
        }),
        client.on('language.changed', ({ language }) => {
          if (bootId !== this.bootCounter) return
          const nextLang = normalizeUiLanguage(language)
          this.setState((prev) =>
            prev.language === nextLang
              ? prev
              : {
                  ...prev,
                  language: nextLang,
                  appearance: { ...prev.appearance, language: nextLang },
                },
          )
        }),
        client.on('ffmpeg.browsed', (res) => {
          if (bootId !== this.bootCounter) return
          if (res.state === 'accepted' && res.path) {
            this.setState((prev) => ({
              ...prev,
              actionNotice: msgFfmpegSelected(prev.language, res.path),
              actionError: null,
            }))
            void this.refreshState()
          } else if (res.state === 'failed') {
            this.setState((prev) => ({
              ...prev,
              actionError: msgActionFailed(prev.language, 'browseFfmpeg', res.notice || ''),
            }))
          }
        }),
        client.on('bridge.closed', () => {
          if (bootId !== this.bootCounter) return
          this.setState((prev) => ({
            ...prev,
            connected: false,
            connectionError: t(prev.language, 'bridgeDisconnected'),
          }))
        }),
      )

      const snapshot = await client.request('state.get', {})
      if (bootId !== this.bootCounter) return

      this.setState((prev) => {
        const nextLang = normalizeUiLanguage(snapshot.language ?? snapshot.appearance?.language ?? prev.language)
        return {
          ...prev,
          connected: true,
          connecting: false,
          connectionError: null,
          language: nextLang,
          config: snapshot.config,
          status: snapshot.status,
          services: snapshot.services,
          appearance: snapshot.appearance ?? prev.appearance,
        }
      })
    } catch (error) {
      if (bootId !== this.bootCounter) return
      this.setState((prev) => ({
        ...prev,
        connected: false,
        connecting: false,
        connectionError: msgActionFailed(
          prev.language,
          'connect',
          error instanceof Error ? error.message : String(error),
        ),
      }))
    }
  }

  disconnect(): void {
    ++this.bootCounter
    this.cleanupSubscriptions()
    this.activeClient = null
  }

  resetForTest(client: VideoExporterBridgeClient | null = null): void {
    this.disconnect()
    setVideoExporterBridge(client)
    this.state = initialStoreState()
    for (const listener of this.listeners) {
      listener()
    }
  }

  async refreshState(): Promise<void> {
    if (!this.activeClient) return
    try {
      const snapshot = await this.activeClient.request('state.get', {})
      this.applySnapshot(snapshot)
    } catch (error) {
      this.setState((prev) => ({
        ...prev,
        actionError: msgActionFailed(
          prev.language,
          'refresh',
          error instanceof Error ? error.message : String(error),
        ),
      }))
    }
  }

  async updateConfig(patch: Partial<RecorderConfig>): Promise<boolean> {
    if (!this.activeClient) return false
    try {
      const res = await this.activeClient.request('config.set', patch)
      this.setState((prev) => ({
        ...prev,
        config: res.config,
        actionError: null,
      }))
      return true
    } catch (error) {
      this.setState((prev) => ({
        ...prev,
        actionError: msgActionFailed(
          prev.language,
          'config',
          error instanceof Error ? error.message : String(error),
        ),
      }))
      return false
    }
  }

  async startRecording(): Promise<boolean> {
    if (!this.activeClient) return false
    try {
      const res = await this.activeClient.request('recording.start', {})
      this.setState((prev) => ({
        ...prev,
        status: res.status,
        actionError: null,
        actionNotice: null,
      }))
      return true
    } catch (error) {
      this.setState((prev) => ({
        ...prev,
        actionError: msgActionFailed(
          prev.language,
          'start',
          error instanceof Error ? error.message : String(error),
        ),
      }))
      return false
    }
  }

  async stopRecording(): Promise<boolean> {
    if (!this.activeClient) return false
    try {
      const res = await this.activeClient.request('recording.stop', {})
      this.setState((prev) => ({
        ...prev,
        status: res.status,
        actionError: null,
      }))
      return true
    } catch (error) {
      this.setState((prev) => ({
        ...prev,
        actionError: msgActionFailed(
          prev.language,
          'stop',
          error instanceof Error ? error.message : String(error),
        ),
      }))
      return false
    }
  }

  async openFolder(selectLastOutput = false): Promise<boolean> {
    if (!this.activeClient) return false
    try {
      const res = await this.activeClient.request('folder.open', {
        path: this.state.config.outputDir,
        selectLastOutput,
      })
      this.setState((prev) => ({
        ...prev,
        actionNotice: msgFolderOpened(prev.language, res.path),
        actionError: null,
      }))
      return true
    } catch (error) {
      this.setState((prev) => ({
        ...prev,
        actionError: msgActionFailed(
          prev.language,
          'openFolder',
          error instanceof Error ? error.message : String(error),
        ),
      }))
      return false
    }
  }

  async browseFfmpeg(): Promise<void> {
    if (!this.activeClient) return
    try {
      const res = await this.activeClient.request('ffmpeg.browse', {})
      if (res.state === 'accepted' && res.path) {
        this.setState((prev) => ({
          ...prev,
          actionNotice: msgFfmpegSelected(prev.language, res.path),
          actionError: null,
        }))
        await this.refreshState()
      } else if (res.state === 'failed') {
        this.setState((prev) => ({
          ...prev,
          actionError: msgActionFailed(prev.language, 'browseFfmpeg', res.notice || ''),
        }))
      }
    } catch (error) {
      this.setState((prev) => ({
        ...prev,
        actionError: msgActionFailed(
          prev.language,
          'browseFfmpeg',
          error instanceof Error ? error.message : String(error),
        ),
      }))
    }
  }

  async probeFfmpeg(path?: string): Promise<void> {
    if (!this.activeClient) return
    try {
      const res = await this.activeClient.request(
        'ffmpeg.probe',
        path !== undefined ? { path } : {},
      )
      this.setState((prev) => ({
        ...prev,
        services: { ...prev.services, ffmpeg: res.ffmpeg },
        actionNotice: res.ffmpeg.available
          ? msgFfmpegProbeOk(prev.language, res.ffmpeg.version || res.ffmpeg.ffmpegPath)
          : null,
        actionError: res.ffmpeg.available
          ? null
          : msgActionFailed(prev.language, 'probeFfmpeg', res.ffmpeg.error || ''),
      }))
    } catch (error) {
      this.setState((prev) => ({
        ...prev,
        actionError: msgActionFailed(
          prev.language,
          'probeFfmpeg',
          error instanceof Error ? error.message : String(error),
        ),
      }))
    }
  }

  clearMessages(): void {
    this.setState((prev) => ({ ...prev, actionNotice: null, actionError: null }))
  }

  private cleanupSubscriptions(): void {
    for (const unsub of this.unsubscribes) {
      unsub()
    }
    this.unsubscribes = []
  }
}

export const videoExporterStore = new VideoExporterStore()

export function useVideoExporterStore<T>(selector: (state: StoreState) => T): T {
  return useSyncExternalStore(
    videoExporterStore.subscribe,
    () => selector(videoExporterStore.getState()),
  )
}
