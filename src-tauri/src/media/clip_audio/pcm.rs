/// Every chunk the host serves is resampled to this rate.
pub const SAMPLE_RATE: u32 = 48_000;

/// One decoded audio chunk: interleaved 16-bit samples that start `start`
/// seconds into the clip.
#[derive(Debug)]
pub struct PcmChunk {
    pub start: f64,
    pub channels: usize,
    pub samples: Vec<i16>,
}

impl PcmChunk {
    pub fn frames(&self) -> usize {
        self.samples.len() / self.channels.max(1)
    }

    pub fn end(&self) -> f64 {
        self.start + self.frames() as f64 / f64::from(SAMPLE_RATE)
    }
}

/// Reads the host's chunk WAV: 16-bit PCM at 48 kHz, plain or extensible.
/// FFmpeg writing to a pipe cannot fill in the data size, so the data runs to
/// the end of the bytes whatever the header says.
pub fn parse_wav(bytes: &[u8], start: f64) -> Result<PcmChunk, &'static str> {
    if bytes.len() < 12 || &bytes[0..4] != b"RIFF" || &bytes[8..12] != b"WAVE" {
        return Err("not a WAV file");
    }
    let mut offset = 12;
    let mut channels = None;
    while offset + 8 <= bytes.len() {
        let id = &bytes[offset..offset + 4];
        let size = u32::from_le_bytes(bytes[offset + 4..offset + 8].try_into().unwrap()) as usize;
        let body = offset + 8;
        if id == b"fmt " {
            let fmt = bytes.get(body..body + 16).ok_or("short fmt chunk")?;
            let tag = u16::from_le_bytes([fmt[0], fmt[1]]);
            let count = u16::from_le_bytes([fmt[2], fmt[3]]) as usize;
            let rate = u32::from_le_bytes(fmt[4..8].try_into().unwrap());
            let bits = u16::from_le_bytes([fmt[14], fmt[15]]);
            if !matches!(tag, 1 | 0xFFFE) || bits != 16 || rate != SAMPLE_RATE || count == 0 || count > 32 {
                return Err("unsupported WAV format");
            }
            channels = Some(count);
        } else if id == b"data" {
            let channels = channels.ok_or("WAV data before format")?;
            let data = &bytes[body..];
            let usable = data.len() / (2 * channels) * channels;
            let samples = data[..usable * 2]
                .chunks_exact(2)
                .map(|pair| i16::from_le_bytes([pair[0], pair[1]]))
                .collect();
            return Ok(PcmChunk { start, channels, samples });
        }
        offset = body.saturating_add(size + (size & 1));
    }
    Err("WAV has no data")
}

#[cfg(test)]
pub(crate) fn wav_bytes(channels: u16, samples: &[i16], unknown_size: bool) -> Vec<u8> {
    let data_size = if unknown_size { u32::MAX } else { (samples.len() * 2) as u32 };
    let mut out = Vec::new();
    out.extend_from_slice(b"RIFF");
    out.extend_from_slice(&u32::MAX.to_le_bytes());
    out.extend_from_slice(b"WAVEfmt ");
    out.extend_from_slice(&16u32.to_le_bytes());
    out.extend_from_slice(&1u16.to_le_bytes());
    out.extend_from_slice(&channels.to_le_bytes());
    out.extend_from_slice(&SAMPLE_RATE.to_le_bytes());
    out.extend_from_slice(&(SAMPLE_RATE * u32::from(channels) * 2).to_le_bytes());
    out.extend_from_slice(&(channels * 2).to_le_bytes());
    out.extend_from_slice(&16u16.to_le_bytes());
    out.extend_from_slice(b"LIST");
    out.extend_from_slice(&3u32.to_le_bytes());
    out.extend_from_slice(b"abc\0");
    out.extend_from_slice(b"data");
    out.extend_from_slice(&data_size.to_le_bytes());
    for sample in samples {
        out.extend_from_slice(&sample.to_le_bytes());
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_a_piped_wav_with_an_unknown_data_size_and_an_odd_chunk() {
        let chunk = parse_wav(&wav_bytes(4, &[1, 2, 3, 4, 5, 6, 7, 8, 9], true), 8.0).unwrap();
        assert_eq!(chunk.channels, 4);
        // The ninth sample is half a frame and is dropped.
        assert_eq!(chunk.samples, vec![1, 2, 3, 4, 5, 6, 7, 8]);
        assert_eq!(chunk.frames(), 2);
        assert!((chunk.end() - (8.0 + 2.0 / 48_000.0)).abs() < 1e-9);
    }

    #[test]
    fn refuses_what_the_host_never_sends() {
        assert!(parse_wav(b"nope", 0.0).is_err());
        let mut float = wav_bytes(2, &[0, 0], false);
        float[20] = 3; // IEEE float tag
        assert!(parse_wav(&float, 0.0).is_err());
    }
}
