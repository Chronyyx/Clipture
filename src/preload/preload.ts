import { contextBridge, ipcRenderer } from "electron";
import type { ClipRecord, ClipSettings, CliptureApi, MicMonitorAction, ThemeFontId } from "../shared/types";

const api: CliptureApi = {
  getDiagnostics: () => ipcRenderer.invoke("engine:getDiagnostics"),
  exportDiagnostics: () => ipcRenderer.invoke("engine:exportDiagnostics"),
  getSaveIoAnalyzerState: () => ipcRenderer.invoke("engine:getSaveIoAnalyzerState"),
  setSaveIoAnalyzerArmed: (armed: boolean) => ipcRenderer.invoke("engine:setSaveIoAnalyzerArmed", armed),
  getSettings: () => ipcRenderer.invoke("settings:get"),
  saveSettings: (settings: ClipSettings) => ipcRenderer.invoke("settings:save", settings),
  saveClip: (durationSeconds: number) => ipcRenderer.invoke("engine:saveClip", durationSeconds),
  listClips: () => ipcRenderer.invoke("library:list"),
  deleteClips: (ids) => ipcRenderer.invoke("library:delete", ids),
  importVideoFolders: () => ipcRenderer.invoke("library:importVideoFolders"),
  clipUrl: (filePath: string) => ipcRenderer.invoke("library:clipUrl", filePath),
  clipIconUrl: (clip, preferredLabels) => ipcRenderer.invoke("library:clipIconUrl", clip, preferredLabels),
  processIconUrl: (processName, executablePath) => ipcRenderer.invoke("processes:iconUrl", processName, executablePath),
  clipThumbnailUrl: (filePath: string) => ipcRenderer.invoke("library:clipThumbnailUrl", filePath),
  clipPlaybackUrl: (filePath: string, audioTracks: string[]) => ipcRenderer.invoke("library:clipPlaybackUrl", filePath, audioTracks),
  releasePlaybackCache: () => ipcRenderer.invoke("library:releasePlaybackCache"),
  getClipRepairStatus: () => ipcRenderer.invoke("library:getClipRepairStatus"),
  checkClipLayouts: () => ipcRenderer.invoke("library:checkClipLayouts"),
  fixClipLayouts: () => ipcRenderer.invoke("library:fixClipLayouts"),
  listActiveProcesses: () => ipcRenderer.invoke("processes:list"),
  listAudioInputDevices: () => ipcRenderer.invoke("audio:listInputDevices"),
  micMonitor: (action: MicMonitorAction, since?: number) => ipcRenderer.invoke("audio:micMonitor", action, since),
  listDisplayDevices: () => ipcRenderer.invoke("displays:list"),
  listClipSounds: () => ipcRenderer.invoke("sounds:list"),
  importClipSound: () => ipcRenderer.invoke("sounds:import"),
  revealSoundsFolder: () => ipcRenderer.invoke("sounds:reveal"),
  revealClip: (filePath: string) => ipcRenderer.invoke("library:reveal", filePath),
  renameClip: (id: string, newTitle: string) => ipcRenderer.invoke("library:rename", id, newTitle),
  trimClip: (id: string, startSeconds: number, endSeconds: number) => ipcRenderer.invoke("library:trim", id, startSeconds, endSeconds),
  mixClipAudio: (id: string, gains: number[]) => ipcRenderer.invoke("library:mixAudio", id, gains),
  getUpdateState: () => ipcRenderer.invoke("updates:getState"),
  checkForUpdates: () => ipcRenderer.invoke("updates:check"),
  downloadUpdate: () => ipcRenderer.invoke("updates:download"),
  installUpdate: () => ipcRenderer.invoke("updates:install"),
  getOldInstallation: () => ipcRenderer.invoke("updates:getOldInstallation"),
  removeOldInstallation: () => ipcRenderer.invoke("updates:removeOldInstallation"),
  getAdminGameHotkey: () => ipcRenderer.invoke("hotkeys:getAdminGameHotkey"),
  allowAdminGameHotkey: () => ipcRenderer.invoke("hotkeys:allowAdminGameHotkey"),
  disableAdminGameHotkey: () => ipcRenderer.invoke("hotkeys:disableAdminGameHotkey"),
  removeAdminGameHotkey: () => ipcRenderer.invoke("hotkeys:removeAdminGameHotkey"),
  dismissAdminGameHotkey: () => ipcRenderer.invoke("hotkeys:dismissAdminGameHotkey"),
  openThemeFontDownload: (theme: ThemeFontId) => ipcRenderer.invoke("theme:openFontDownload", theme),
  onLibraryChanged: (callback: (addedClip?: ClipRecord) => void) => {
    const listener = (_event: Electron.IpcRendererEvent, addedClip?: ClipRecord) => callback(addedClip);
    ipcRenderer.on("library:changed", listener);
    return () => ipcRenderer.removeListener("library:changed", listener);
  },
  onUpdateStateChanged: (callback) => {
    const listener = (_event: any, state: any) => callback(state);
    ipcRenderer.on("updates:stateChanged", listener);
    return () => ipcRenderer.removeListener("updates:stateChanged", listener);
  },
  onPlaySound: (callback: (sound: string) => void) => {
    const listener = (_event: any, sound: string) => callback(sound);
    ipcRenderer.on("play-sound", listener);
    return () => ipcRenderer.removeListener("play-sound", listener);
  },
  onShowNotification: (callback: (thumbnailUrl: string, position: string, message?: string) => void) => {
    const listener = (_event: any, thumbnailUrl: string, position: string, message?: string) => callback(thumbnailUrl, position, message);
    ipcRenderer.on("show-notification", listener);
    return () => ipcRenderer.removeListener("show-notification", listener);
  },
  hideNotification: () => ipcRenderer.send("hide-notification"),
  selectFolder: (currentPath: string) => ipcRenderer.invoke("dialog:selectFolder", currentPath)
};

contextBridge.exposeInMainWorld("clipture", api);
