import { clipture } from '../../platform';
import { useMixedAudioPlayback, type MixedAudioOptions, type MixedAudioPlayback } from './useMixedAudioPlayback';
import { useNativeClipAudio } from './useNativeClipAudio';

/** The player's audio: played by the host when it can (a screen share of the
 * window then carries it), else mixed by this page with Web Audio. */
export function useClipAudioPlayback(options: MixedAudioOptions): MixedAudioPlayback {
  const api = clipture.clipAudio;
  const native = Boolean(api) && options.enabled && Boolean(options.chunkUrl);
  // Both hooks always run (hook order); the idle one does nothing.
  const page = useMixedAudioPlayback({ ...options, chunkUrl: native ? '' : options.chunkUrl });
  const host = useNativeClipAudio(api, options);
  return native ? host : page;
}
