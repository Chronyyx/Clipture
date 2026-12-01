use super::{PcmChunk, SAMPLE_RATE};

/// The player's volume and, for chunks that hold each track apart (one
/// stereo pair per track, in order), each track's level.
#[derive(Clone, Debug, PartialEq)]
pub struct Levels {
    pub volume: f32,
    pub gains: Option<Vec<f32>>,
}

impl Default for Levels {
    fn default() -> Self {
        Self { volume: 1.0, gains: None }
    }
}

/// Each track's loudest sample since the meters last read them, after its
/// level, where 1 is full scale. Empty unless the tracks play apart.
pub type RenderedPeaks = Vec<f32>;

/// Fills `out` (interleaved stereo) with the clip from `position` seconds,
/// advancing `rate` clip seconds per second, and returns the position after
/// it. Where no chunk covers a moment it is silent: playback keeps time with
/// the video and the audio joins when its chunk arrives.
///
/// Tracks apart are summed at 1/N each, as loud as the host's mixed chunks,
/// matching the page's former Web Audio mixer.
pub fn render(
    chunks: &[&PcmChunk],
    position: f64,
    rate: f64,
    levels: &Levels,
    out: &mut [f32],
    peaks: &mut RenderedPeaks,
) -> f64 {
    let step = rate / f64::from(SAMPLE_RATE);
    let mut time = position;
    let mut current: Option<&PcmChunk> = None;
    for frame in out.chunks_exact_mut(2) {
        if !current.is_some_and(|chunk| time >= chunk.start && time < chunk.end()) {
            current = chunks.iter().copied().find(|chunk| time >= chunk.start && time < chunk.end());
        }
        let (left, right) = match current {
            Some(chunk) => mix_frame(chunk, time, levels, peaks),
            None => (0.0, 0.0),
        };
        frame[0] = left * levels.volume;
        frame[1] = right * levels.volume;
        time += step;
    }
    time
}

fn mix_frame(chunk: &PcmChunk, time: f64, levels: &Levels, peaks: &mut RenderedPeaks) -> (f32, f32) {
    let exact = (time - chunk.start) * f64::from(SAMPLE_RATE);
    let index = exact.floor() as usize;
    let next = (index + 1).min(chunk.frames().saturating_sub(1));
    let blend = (exact - index as f64) as f32;
    let channels = chunk.channels;
    let sample = |channel: usize| -> f32 {
        let a = f32::from(chunk.samples[index * channels + channel]);
        let b = f32::from(chunk.samples[next * channels + channel]);
        (a + (b - a) * blend) / 32_768.0
    };
    match &levels.gains {
        Some(gains) => {
            let pairs = (channels / 2).max(1);
            if peaks.len() != pairs {
                peaks.resize(pairs, 0.0);
            }
            let (mut left, mut right) = (0.0, 0.0);
            for pair in 0..pairs {
                let gain = gains.get(pair).copied().unwrap_or(1.0);
                let l = sample((pair * 2).min(channels - 1)) * gain;
                let r = sample((pair * 2 + 1).min(channels - 1)) * gain;
                peaks[pair] = peaks[pair].max(l.abs()).max(r.abs());
                left += l;
                right += r;
            }
            (left / pairs as f32, right / pairs as f32)
        }
        None => (sample(0), sample(1.min(channels - 1))),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn chunk(start: f64, channels: usize, frames: usize, value: impl Fn(usize, usize) -> i16) -> PcmChunk {
        let mut samples = Vec::new();
        for frame in 0..frames {
            for channel in 0..channels {
                samples.push(value(frame, channel));
            }
        }
        PcmChunk { start, channels, samples }
    }

    #[test]
    fn plays_a_stereo_chunk_at_volume_and_crosses_into_the_next() {
        let first = chunk(0.0, 2, 2, |_, channel| if channel == 0 { 16_384 } else { -16_384 });
        let second = chunk(2.0 / 48_000.0, 2, 2, |_, _| 8_192);
        let mut out = [0.0; 8];
        let mut peaks = Vec::new();
        let levels = Levels { volume: 0.5, gains: None };
        let end = render(&[&first, &second], 0.0, 1.0, &levels, &mut out, &mut peaks);
        assert_eq!(out, [0.25, -0.25, 0.25, -0.25, 0.125, 0.125, 0.125, 0.125]);
        assert!((end - 4.0 / 48_000.0).abs() < 1e-12);
        assert!(peaks.is_empty());
    }

    #[test]
    fn is_silent_where_no_chunk_has_arrived_and_still_keeps_time() {
        let later = chunk(1.0, 2, 10, |_, _| 32_767);
        let mut out = [1.0; 4];
        let end = render(&[&later], 0.0, 1.0, &Levels::default(), &mut out, &mut Vec::new());
        assert_eq!(out, [0.0; 4]);
        assert!((end - 2.0 / 48_000.0).abs() < 1e-12);
    }

    #[test]
    fn mixes_tracks_apart_at_their_levels_and_meters_each() {
        // Track 0 at half scale, track 1 at quarter scale.
        let apart = chunk(0.0, 4, 1, |_, channel| if channel < 2 { 16_384 } else { 8_192 });
        let levels = Levels { volume: 1.0, gains: Some(vec![1.0, 2.0]) };
        let mut out = [0.0; 2];
        let mut peaks = Vec::new();
        render(&[&apart], 0.0, 1.0, &levels, &mut out, &mut peaks);
        assert_eq!(out, [0.5, 0.5]); // (0.5 + 0.25 * 2) / 2
        assert_eq!(peaks, vec![0.5, 0.5]);
    }

    #[test]
    fn one_track_apart_still_takes_its_level() {
        let single = chunk(0.0, 2, 1, |_, _| 16_384);
        let levels = Levels { volume: 1.0, gains: Some(vec![0.5]) };
        let mut out = [0.0; 2];
        render(&[&single], 0.0, 1.0, &levels, &mut out, &mut Vec::new());
        assert_eq!(out, [0.25, 0.25]);
    }

    #[test]
    fn faster_playback_reads_ahead_between_samples() {
        let ramp = chunk(0.0, 2, 8, |frame, _| (frame * 1_000) as i16);
        let mut out = [0.0; 6];
        let end = render(&[&ramp], 0.0, 1.5, &Levels::default(), &mut out, &mut Vec::new());
        let left: Vec<f32> = out.iter().step_by(2).map(|v| (v * 32_768.0).round()).collect();
        assert_eq!(left, vec![0.0, 1_500.0, 3_000.0]);
        assert!((end - 4.5 / 48_000.0).abs() < 1e-12);
    }
}
