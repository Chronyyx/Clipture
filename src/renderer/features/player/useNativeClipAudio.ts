import { useEffect, useRef } from 'react';
import type { ClipAudioApi, ClipAudioSource } from '../../../shared/types';
import type { MixedAudioOptions, MixedAudioPlayback } from './useMixedAudioPlayback';

const wait = (ms: number) => new Promise((resolve) => window.setTimeout(resolve, ms));

/** Mixed audio played by the host in the window's own process (so a screen
 * share of the window carries it), following the video: this page only says
 * play, pause and where the video is. Same controls as the Web Audio mixer. */
export function useNativeClipAudio(api: ClipAudioApi | undefined, {
  videoRef,
  enabled,
  chunkUrl,
  chunkSeconds,
  duration,
  volume,
  playbackRequestedRef,
  onPlayingChange,
  trackGains
}: MixedAudioOptions): MixedAudioPlayback {
  const active = Boolean(api && enabled && chunkUrl);
  const sourceRef = useRef<ClipAudioSource>({ url: '', chunkSeconds: 8, duration: 0 });
  sourceRef.current = { url: chunkUrl, chunkSeconds: Math.max(1, chunkSeconds || 8), duration: Math.max(0, duration || 0) };
  const startedRef = useRef(false);
  const playRequestRef = useRef(0);
  const primingPlayRef = useRef(false);
  const peaksRef = useRef<number[]>([]);

  const warn = (what: string) => (error: unknown) => console.warn('Clip audio ' + what + ' failed:', error);

  function stop() {
    if (!api || !startedRef.current) return;
    startedRef.current = false;
    void api.pause().catch(warn('pause'));
  }

  /** Starts the audio with the playing video, or tells it where the video is. */
  function ensureBuffered() {
    const video = videoRef.current;
    if (!api || !active || !video || video.paused || video.seeking || document.hidden) return;
    const rate = Math.max(0.0625, Math.abs(video.playbackRate || 1));
    if (!startedRef.current) {
      startedRef.current = true;
      void api.play(sourceRef.current, video.currentTime, rate).catch(warn('play'));
    } else {
      void api.sync(video.currentTime, rate).catch(warn('sync'));
    }
  }

  async function restart() {
    stop();
    ensureBuffered();
  }

  function cancelPlayRequest() {
    playRequestRef.current += 1;
    primingPlayRef.current = false;
  }

  async function playWhenReady() {
    const video = videoRef.current;
    if (!video || !playbackRequestedRef.current) return;
    const requestId = ++playRequestRef.current;
    primingPlayRef.current = true;
    try {
      // Usually already loaded (the first chunk is asked for as the clip
      // opens). If not, the picture waits for the sound instead of running
      // ahead silent, as after a seek into audio not yet loaded.
      if (api && active) {
        const ready = api.prepare(sourceRef.current, video.currentTime).catch(warn('prepare'));
        const loaded = await Promise.race([ready.then(() => true), wait(40).then(() => false)]);
        if (!loaded) {
          if (!video.paused) video.pause();
          await ready;
        }
      }
      if (requestId !== playRequestRef.current || !playbackRequestedRef.current) return;
      await video.play();
      if (requestId === playRequestRef.current) ensureBuffered();
    } catch (error) {
      console.warn('Video play failed:', error);
      if (requestId === playRequestRef.current) onPlayingChange(false);
    } finally {
      if (requestId === playRequestRef.current) primingPlayRef.current = false;
    }
  }

  // The video element never plays sound itself while the host does.
  useEffect(() => {
    const video = videoRef.current;
    if (!video || !active) return;
    video.muted = true;
    video.volume = 0;
  }, [active, chunkUrl]);

  // Load the opening audio with the video, not after it.
  useEffect(() => {
    if (!api || !active) return;
    void api.prepare(sourceRef.current, videoRef.current?.currentTime ?? 0).catch(warn('prepare'));
  }, [active, chunkUrl, chunkSeconds]);

  const gainsKey = trackGains?.join(',') ?? '';
  useEffect(() => {
    if (api && active) void api.levels(volume, trackGains).catch(warn('levels'));
  }, [active, volume, gainsKey]);

  // Meters read the latest peaks every frame; ask the host for them only while
  // the tracks play apart and the video plays.
  useEffect(() => {
    const video = videoRef.current;
    if (!api || !active || !trackGains || !video) return;
    let timer: number | undefined;
    const poll = () => { void api.peaks().then((peaks: number[]) => { peaksRef.current = peaks; }).catch(() => {}); };
    const start = () => { if (timer === undefined && !video.paused) timer = window.setInterval(poll, 50); };
    const halt = () => {
      if (timer !== undefined) window.clearInterval(timer);
      timer = undefined;
      peaksRef.current = [];
    };
    video.addEventListener('play', start);
    video.addEventListener('pause', halt);
    start();
    return () => {
      video.removeEventListener('play', start);
      video.removeEventListener('pause', halt);
      halt();
    };
  }, [active, gainsKey !== '', chunkUrl]);

  // A new clip or chunking: the old audio is freed.
  useEffect(() => () => {
    startedRef.current = false;
    if (api && active) void api.close().catch(warn('close'));
  }, [active, chunkUrl, chunkSeconds]);

  return {
    trackPeaks: () => peaksRef.current,
    cancelPlayRequest,
    clear: stop,
    ensureBuffered,
    // Asking costs one round trip; playWhenReady answers at once when loaded.
    hasChunk: () => false,
    indexForTime: (time: number) => Math.max(0, Math.floor(Math.max(0, time) / sourceRef.current.chunkSeconds)),
    playWhenReady,
    primingPlayRef,
    resetTimeline: stop,
    restart,
    stop
  };
}
