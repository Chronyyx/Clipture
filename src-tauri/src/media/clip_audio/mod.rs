//! Clip audio played natively by the window's own process, so a screen share
//! of the Clipture window carries it (ADR 0036). The host's audio chunks
//! (16-bit WAV, 48 kHz) are read and mixed here; the platform plays them.
mod mixer;
mod pcm;

pub use mixer::{render, Levels, RenderedPeaks};
pub use pcm::{parse_wav, PcmChunk, SAMPLE_RATE};
