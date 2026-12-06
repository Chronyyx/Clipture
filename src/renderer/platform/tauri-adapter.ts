import { convertFileSrc, invoke } from '@tauri-apps/api/core';
import type {
  ActiveProcess,
  AudioInputDevice,
  MicMonitorState,
  ClipRecord,
  ClipRepairStatus,
  ClipMixResult,
  ClipTrimResult,
  ClipSettings,
  ClipSoundOption,
  ClipAudioApi,
  CliptureApi,
  DisplayDevice,
  EngineDiagnostics,
  OldInstallation,
  OldInstallationRemoval,
  AdminGameHotkey,
  AdminGameHotkeyChange,
  SaveClipResult,
  SaveIoAnalyzerState,
  ThemeFontId,
  UpdateState
} from '../../shared/types';
import { mergeDiagnostics } from './diagnostics';
import { HostCapabilityError } from './hostError';
import { preserveSaveResult } from './save-result';
import { normalizeSaveSettings } from './save-settings';
import { subscribeToTauriEvent } from './tauri-events';

const commands = {
  getDiagnostics: 'get_diagnostics',
  exportDiagnostics: 'export_diagnostics',
  getSaveIoAnalyzerState: 'get_save_io_analyzer_state',
  setSaveIoAnalyzerArmed: 'set_save_io_analyzer_armed',
  getSettings: 'get_settings',
  saveSettings: 'save_settings',
  saveClip: 'save_clip',
  listClips: 'list_clips',
  deleteClips: 'delete_clips',
  importVideoFolders: 'import_video_folders',
  clipUrl: 'clip_url',
  clipIconUrl: 'clip_icon_url',
  processIconUrl: 'process_icon_url',
  clipThumbnailUrl: 'clip_thumbnail_url',
  clipPlaybackUrl: 'clip_playback_url',
  releasePlaybackCache: 'release_playback_cache',
  getClipRepairStatus: 'get_clip_repair_status',
  checkClipLayouts: 'check_clip_layouts',
  fixClipLayouts: 'fix_clip_layouts',
  listActiveProcesses: 'list_active_processes',
  listAudioInputDevices: 'list_audio_input_devices',
  micMonitor: 'mic_monitor',
  listDisplayDevices: 'list_display_devices',
  listClipSounds: 'list_clip_sounds',
  importClipSound: 'import_clip_sound',
  revealSoundsFolder: 'reveal_sounds_folder',
  revealClip: 'reveal_clip',
  renameClip: 'rename_clip',
  trimClip: 'trim_clip',
  mixClipAudio: 'mix_clip_audio',
  getUpdateState: 'get_update_state',
  checkForUpdates: 'check_for_updates',
  downloadUpdate: 'download_update',
  installUpdate: 'install_update',
  getOldInstallation: 'get_old_installation',
  removeOldInstallation: 'remove_old_installation',
  getAdminGameHotkey: 'get_admin_game_hotkey',
  allowAdminGameHotkey: 'allow_admin_game_hotkey',
  disableAdminGameHotkey: 'disable_admin_game_hotkey',
  removeAdminGameHotkey: 'remove_admin_game_hotkey',
  dismissAdminGameHotkey: 'dismiss_admin_game_hotkey',
  openThemeFontDownload: 'open_theme_font_download',
  hideNotification: 'hide_notification',
  selectFolder: 'select_folder'
} as const;

type CommandName = keyof typeof commands;

function call<T>(capability: CommandName, args?: Record<string, unknown>): Promise<T> {
  const command = commands[capability];
  return invoke<T>(command, args).catch((error) => {
    throw new HostCapabilityError('tauri', capability, error, command);
  });
}

function isUrl(value: string) {
  return /^(?:asset|blob|clipture-media|data|file|https?|tauri):/i.test(value);
}

/** Answered by the window's own process, never forwarded to the host. */
function createClipAudio(): ClipAudioApi {
  const send = <T>(action: string, args?: Record<string, unknown>) =>
    invoke<T>('clip_audio_' + action, args).catch((error) => {
      throw new HostCapabilityError('tauri', 'clipAudio', error, 'clip_audio_' + action);
    });
  return {
    prepare: (source, time) => send<boolean>('prepare', { ...source, time }),
    play: (source, time, rate) => send<void>('play', { ...source, time, rate }),
    sync: (time, rate) => send<void>('sync', { time, rate }),
    pause: () => send<void>('pause'),
    levels: (volume, gains) => send<void>('levels', { volume, gains: gains ?? null }),
    peaks: () => send<number[]>('peaks'),
    close: () => send<void>('close')
  };
}

function resourceUrl(value: string): string {
  return !value || isUrl(value) ? value : convertFileSrc(value);
}

function soundUrls(sounds: ClipSoundOption[]) {
  return sounds.map((sound) => sound.url ? { ...sound, url: resourceUrl(sound.url) } : sound);
}

export function hasTauriRuntime(): boolean {
  return '__TAURI_INTERNALS__' in window;
}

export function createTauriAdapter(): CliptureApi {
  return {
    getDiagnostics: async () => mergeDiagnostics(await call<Partial<EngineDiagnostics>>('getDiagnostics')),
    exportDiagnostics: () => call<string | undefined>('exportDiagnostics'),
    getSaveIoAnalyzerState: () => call<SaveIoAnalyzerState>('getSaveIoAnalyzerState'),
    setSaveIoAnalyzerArmed: (armed) => call<SaveIoAnalyzerState>('setSaveIoAnalyzerArmed', { armed }),
    getSettings: async () => normalizeSaveSettings(await call<ClipSettings>('getSettings')),
    saveSettings: async settings => normalizeSaveSettings(await call<ClipSettings>('saveSettings', { settings: normalizeSaveSettings(settings) })),
    saveClip: async (durationSeconds) => preserveSaveResult(await call<SaveClipResult>('saveClip', { durationSeconds })),
    listClips: () => call<ClipRecord[]>('listClips'),
    deleteClips: (ids) => call<boolean>('deleteClips', { ids }),
    importVideoFolders: () => call<boolean>('importVideoFolders'),
    clipUrl: async (filePath) => resourceUrl(await call<string>('clipUrl', { filePath })),
    clipIconUrl: async (clip, preferredLabels) => resourceUrl(await call<string>('clipIconUrl', { clip, preferredLabels })),
    processIconUrl: async (processName, executablePath) => resourceUrl(await call<string>('processIconUrl', { processName, executablePath })),
    clipThumbnailUrl: async (filePath) => resourceUrl(await call<string>('clipThumbnailUrl', { filePath })),
    clipPlaybackUrl: async (filePath, audioTracks) => {
      const result = await call<Awaited<ReturnType<CliptureApi['clipPlaybackUrl']>>>('clipPlaybackUrl', { filePath, audioTracks });
      return {
        ...result,
        url: resourceUrl(result.url),
        audioChunkUrl: result.audioChunkUrl ? resourceUrl(result.audioChunkUrl) : undefined,
        waveformUrl: result.waveformUrl ? resourceUrl(result.waveformUrl) : undefined
      };
    },
    releasePlaybackCache: () => call<boolean>('releasePlaybackCache'),
    clipAudio: createClipAudio(),
    getClipRepairStatus: () => call<ClipRepairStatus>('getClipRepairStatus'),
    checkClipLayouts: () => call<ClipRepairStatus>('checkClipLayouts'),
    fixClipLayouts: () => call<ClipRepairStatus>('fixClipLayouts'),
    listActiveProcesses: () => call<ActiveProcess[]>('listActiveProcesses'),
    listAudioInputDevices: () => call<AudioInputDevice[]>('listAudioInputDevices'),
    micMonitor: (action, since = 0) => call<MicMonitorState>('micMonitor', { action, since }),
    listDisplayDevices: () => call<DisplayDevice[]>('listDisplayDevices'),
    listClipSounds: async () => soundUrls(await call<ClipSoundOption[]>('listClipSounds')),
    importClipSound: async () => {
      const sound = await call<ClipSoundOption | undefined>('importClipSound');
      return sound?.url ? { ...sound, url: resourceUrl(sound.url) } : sound;
    },
    revealSoundsFolder: () => call<void>('revealSoundsFolder'),
    revealClip: (filePath) => call<void>('revealClip', { filePath }),
    renameClip: (id, newTitle) => call<boolean>('renameClip', { id, newTitle }),
    trimClip: (id, startSeconds, endSeconds) => call<ClipTrimResult>('trimClip', { id, startSeconds, endSeconds }),
    mixClipAudio: (id, gains) => call<ClipMixResult>('mixClipAudio', { id, gains }),
    getUpdateState: () => call<UpdateState>('getUpdateState'),
    checkForUpdates: () => call<UpdateState>('checkForUpdates'),
    downloadUpdate: () => call<void>('downloadUpdate'),
    installUpdate: () => call<void>('installUpdate'),
    getOldInstallation: () => call<OldInstallation | null>('getOldInstallation'),
    removeOldInstallation: () => call<OldInstallationRemoval>('removeOldInstallation'),
    getAdminGameHotkey: () => call<AdminGameHotkey>('getAdminGameHotkey'),
    allowAdminGameHotkey: () => call<AdminGameHotkeyChange>('allowAdminGameHotkey'),
    disableAdminGameHotkey: () => call<AdminGameHotkeyChange>('disableAdminGameHotkey'),
    removeAdminGameHotkey: () => call<AdminGameHotkeyChange>('removeAdminGameHotkey'),
    dismissAdminGameHotkey: () => call<void>('dismissAdminGameHotkey'),
    openThemeFontDownload: (theme: ThemeFontId) => call<void>('openThemeFontDownload', { theme }),
    onLibraryChanged: (callback) => subscribeToTauriEvent<ClipRecord | null>('library://changed', (clip) => callback(clip ?? undefined)),
    onUpdateStateChanged: (callback) => subscribeToTauriEvent<UpdateState>('updates://state-changed', callback),
    onPlaySound: (callback) => subscribeToTauriEvent<string>('sounds://play', callback),
    onShowNotification: (callback) => subscribeToTauriEvent<{ thumbnailUrl: string; position: string; message?: string }>(
      'notifications://show',
      ({ thumbnailUrl, position, message }) => callback(resourceUrl(thumbnailUrl), position, message)
    ),
    hideNotification: () => {
      void call<void>('hideNotification').catch((error) => console.error(error));
    },
    selectFolder: (currentPath) => call<string | undefined>('selectFolder', { currentPath })
  };
}
