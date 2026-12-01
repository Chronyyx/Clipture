//! Plays a clip's audio chunks in this (the window's) process. The page keeps
//! the video as the clock: it says play, pause and where the video is, and the
//! player follows. Chunks are fetched from the host like the page fetched
//! them; only the chunk being heard and the next two stay in memory.
use super::super::{client::Client, wire::Message};
use crate::media::clip_audio::{parse_wav, render, Levels, PcmChunk, RenderedPeaks, SAMPLE_RATE};
use crate::platform::windows::AudioOutput;
use std::{
    collections::{BTreeMap, BTreeSet, HashMap, HashSet},
    sync::{Arc, Mutex, MutexGuard},
    time::{Duration, Instant},
};
use windows::Win32::{
    Foundation::{CloseHandle, HANDLE, WAIT_OBJECT_0},
    System::{
        Com::{CoInitializeEx, COINIT_MULTITHREADED},
        Threading::{CreateEventW, SetEvent, WaitForMultipleObjects, WaitForSingleObject, INFINITE},
    },
};

/// Chunks kept ahead of the one being heard.
const AHEAD: u32 = 2;
/// The audio jumps to the video when they drift further apart than this.
const DRIFT_SECONDS: f64 = 0.06;
/// A chunk that failed is asked for again after this.
const RETRY_AFTER: Duration = Duration::from_secs(1);
/// The host serves two audio chunks at a time and turns more away; such a
/// chunk is asked for again soon.
const BUSY_RETRY_AFTER: Duration = Duration::from_millis(100);
const HOST_AUDIO_SLOTS: usize = 2;

#[derive(Clone, Debug, PartialEq)]
pub struct Source {
    pub url: String,
    pub chunk_seconds: f64,
    pub duration: f64,
}

impl Source {
    fn index(&self, time: f64) -> u32 {
        (time.max(0.0) / self.chunk_seconds).floor() as u32
    }
}

#[derive(Default)]
struct State {
    source: Option<Source>,
    generation: u64,
    chunks: BTreeMap<u32, Arc<PcmChunk>>,
    /// Chunks to fetch, nearest first; `focus` is the one needed now.
    wanted: BTreeSet<u32>,
    focus: u32,
    fetching: HashSet<u32>,
    /// Failed chunks and when they may be asked for again.
    failed: HashMap<u32, Instant>,
    playing: bool,
    /// The clip time of the next sample written to the device.
    position: f64,
    rate: f64,
    /// Queued on the device, in clip seconds: heard = position - queued.
    queued_seconds: f64,
    flush: bool,
    levels: Levels,
    peaks: RenderedPeaks,
}

struct Wake(HANDLE);
// An event handle is usable from any thread.
unsafe impl Send for Wake {}
unsafe impl Sync for Wake {}
impl Drop for Wake {
    fn drop(&mut self) {
        unsafe {
            let _ = CloseHandle(self.0);
        }
    }
}

pub struct Player {
    client: Arc<Client>,
    state: Mutex<State>,
    wake: Wake,
    arrived: tokio::sync::Notify,
    thread: std::sync::Once,
}

impl Player {
    pub fn new(client: Arc<Client>) -> Arc<Self> {
        let wake = unsafe { CreateEventW(None, false, false, None) }.expect("clip audio wake event");
        Arc::new(Self {
            client,
            state: Mutex::new(State { rate: 1.0, ..State::default() }),
            wake: Wake(wake),
            arrived: tokio::sync::Notify::new(),
            thread: std::sync::Once::new(),
        })
    }

    fn lock(&self) -> MutexGuard<'_, State> {
        self.state.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
    }

    fn wake(&self) {
        unsafe {
            let _ = SetEvent(self.wake.0);
        }
    }

    /// Loads the chunk under `time` (and the one after); true once it is
    /// in memory, false if the host could not make it.
    pub async fn prepare(self: &Arc<Self>, source: Source, time: f64) -> bool {
        let index = {
            let mut state = self.lock();
            self.use_source(&mut state, source);
            if !state.playing {
                state.position = time;
            }
            let index = state.source.as_ref().expect("source just set").index(time);
            self.focus(&mut state, index);
            index
        };
        let deadline = tokio::time::Instant::now() + Duration::from_secs(30);
        loop {
            let arrived = self.arrived.notified();
            {
                let state = self.lock();
                if state.chunks.contains_key(&index) {
                    return true;
                }
                if !state.fetching.contains(&index) && !state.wanted.contains(&index) {
                    return false;
                }
            }
            if tokio::time::timeout_at(deadline, arrived).await.is_err() {
                return false;
            }
        }
    }

    pub fn play(self: &Arc<Self>, source: Source, time: f64, rate: f64) {
        {
            let mut state = self.lock();
            self.use_source(&mut state, source);
            state.position = time;
            state.rate = rate;
            state.queued_seconds = 0.0;
            state.flush = true;
            state.playing = true;
            let index = state.source.as_ref().expect("source just set").index(time);
            self.focus(&mut state, index);
        }
        let player = self.clone();
        self.thread.call_once(move || {
            let _ = std::thread::Builder::new()
                .name("clipture-clip-audio".into())
                .spawn(move || player.run());
        });
        self.wake();
    }

    /// Where the video is now; the audio jumps there if it drifted.
    pub fn sync(&self, time: f64, rate: f64) {
        let mut state = self.lock();
        if !state.playing {
            return;
        }
        let heard = state.position - state.queued_seconds;
        if (time - heard).abs() > DRIFT_SECONDS || (rate - state.rate).abs() > 1e-6 {
            state.position = time;
            state.rate = rate;
            state.queued_seconds = 0.0;
            state.flush = true;
            drop(state);
            self.wake();
        }
    }

    pub fn pause(&self) {
        self.lock().playing = false;
        self.wake();
    }

    pub fn set_levels(&self, levels: Levels) {
        self.lock().levels = levels;
    }

    /// Each track's peak since the last call.
    pub fn take_peaks(&self) -> RenderedPeaks {
        let mut state = self.lock();
        let peaks = state.peaks.clone();
        state.peaks.iter_mut().for_each(|peak| *peak = 0.0);
        peaks
    }

    /// Forgets the clip: playback stops and its chunks are freed.
    pub fn close(&self) {
        {
            let mut state = self.lock();
            state.playing = false;
            state.source = None;
            state.generation += 1;
            state.chunks.clear();
            state.wanted.clear();
            state.fetching.clear();
            state.failed.clear();
            state.peaks.clear();
        }
        self.wake();
        self.arrived.notify_waiters();
    }

    fn use_source(&self, state: &mut State, source: Source) {
        if state.source.as_ref() != Some(&source) {
            state.source = Some(source);
            state.generation += 1;
            state.chunks.clear();
            state.wanted.clear();
            state.fetching.clear();
            state.failed.clear();
            state.peaks.clear();
        }
    }

    /// Points loading at chunk `index`: it and the next ones are wanted, and
    /// whatever was queued for another moment (before a seek) is dropped.
    fn focus(self: &Arc<Self>, state: &mut State, index: u32) {
        let Some(source) = state.source.clone() else { return };
        state.focus = index;
        state.wanted.retain(|&wanted| wanted >= index && wanted <= index + AHEAD);
        let now = Instant::now();
        for wanted in index..=index + AHEAD {
            if source.duration > 0.0 && f64::from(wanted) * source.chunk_seconds > source.duration + 0.25 {
                break;
            }
            if !state.chunks.contains_key(&wanted)
                && !state.fetching.contains(&wanted)
                && !state.failed.get(&wanted).is_some_and(|retry| now < *retry)
            {
                state.wanted.insert(wanted);
            }
        }
        self.pump(state);
    }

    /// Starts fetches within the host's two audio slots: the chunk in focus
    /// first, and a prefetch only when nothing else is loading. So after a
    /// seek, the chunk to play never waits behind more than one stale fetch.
    fn pump(self: &Arc<Self>, state: &mut State) {
        let focus = state.focus;
        if state.fetching.len() < HOST_AUDIO_SLOTS && state.wanted.remove(&focus) {
            self.start_fetch(state, focus);
        }
        if state.fetching.is_empty() {
            if let Some(next) = state.wanted.pop_first() {
                self.start_fetch(state, next);
            }
        }
    }

    fn start_fetch(self: &Arc<Self>, state: &mut State, index: u32) {
        let Some(source) = state.source.clone() else { return };
        let start = f64::from(index) * source.chunk_seconds;
        state.fetching.insert(index);
        let length = if source.duration > 0.0 {
            source.chunk_seconds.min((source.duration - start).max(0.25))
        } else {
            source.chunk_seconds
        };
        let separator = if source.url.contains('?') { '&' } else { '?' };
        let uri = format!("{}{separator}start={start:.3}&duration={length:.3}", source.url);
        let generation = state.generation;
        let player = self.clone();
        tauri::async_runtime::spawn(async move {
            let chunk = player.fetch(uri, start).await;
            let busy = matches!(&chunk, Err(error) if error.ends_with("503"));
            {
                let mut state = player.lock();
                if state.generation != generation {
                    return;
                }
                state.fetching.remove(&index);
                match chunk {
                    Ok(chunk) => {
                        state.failed.remove(&index);
                        state.chunks.insert(index, Arc::new(chunk));
                        evict(&mut state);
                    }
                    Err(error) => {
                        if !busy {
                            tracing::warn!(%error, index, "clip audio chunk failed");
                        }
                        let wait = if busy { BUSY_RETRY_AFTER } else { RETRY_AFTER };
                        state.failed.insert(index, Instant::now() + wait);
                    }
                }
                let focus = state.focus;
                player.focus(&mut state, focus);
            }
            player.arrived.notify_waiters();
            if busy {
                tokio::time::sleep(BUSY_RETRY_AFTER).await;
                let mut state = player.lock();
                if state.generation == generation {
                    let focus = state.focus;
                    player.focus(&mut state, focus);
                }
                drop(state);
                player.arrived.notify_waiters();
            }
        });
    }

    async fn fetch(&self, uri: String, start: f64) -> Result<PcmChunk, String> {
        let frame = self
            .client
            .request(
                |id| Message::Media { id, method: "GET".into(), uri, range: None, origin: None },
                Duration::from_secs(30),
            )
            .await?;
        match frame.message {
            Message::MediaReply { status: 200, .. } => parse_wav(&frame.binary, start).map_err(str::to_owned),
            Message::MediaReply { status, .. } => Err(format!("host answered {status}")),
            _ => Err("unexpected media reply".into()),
        }
    }

    /// The device thread: asleep unless a clip is playing, then woken only
    /// by the device asking for more and by commands.
    fn run(self: Arc<Self>) {
        unsafe {
            let _ = CoInitializeEx(None, COINIT_MULTITHREADED);
        }
        let mut output: Option<AudioOutput> = None;
        loop {
            if !self.lock().playing {
                // Releasing the stream: a paused player costs nothing.
                output = None;
                unsafe { WaitForSingleObject(self.wake.0, INFINITE) };
                continue;
            }
            if output.is_none() {
                match AudioOutput::open().and_then(|opened| opened.start().map(|()| opened)) {
                    Ok(opened) => output = Some(opened),
                    Err(error) => {
                        tracing::warn!(%error, "clip audio output unavailable");
                        self.lock().playing = false;
                        continue;
                    }
                }
            }
            let device = output.as_ref().expect("opened above");
            if let Err(error) = self.fill(device) {
                // The device went away (unplugged, format change): reopen
                // the default one on the next pass.
                tracing::warn!(%error, "clip audio output lost");
                output = None;
                continue;
            }
            let events = [device.event(), self.wake.0];
            let woke = unsafe { WaitForMultipleObjects(&events, false, 2_000) };
            if woke.0 > WAIT_OBJECT_0.0 + 1 && woke.0 != 0x102 {
                output = None;
            }
        }
    }

    fn fill(self: &Arc<Self>, device: &AudioOutput) -> windows::core::Result<()> {
        let mut state = self.lock();
        if std::mem::take(&mut state.flush) {
            device.flush()?;
        }
        let State { chunks, position, rate, levels, peaks, .. } = &mut *state;
        let heard: Vec<&PcmChunk> = chunks.values().map(Arc::as_ref).collect();
        device.write(|buffer| *position = render(&heard, *position, *rate, levels, buffer, peaks))?;
        let queued = f64::from(device.queued()?) / f64::from(SAMPLE_RATE);
        state.queued_seconds = queued * state.rate;
        if let Some(source) = state.source.clone() {
            let index = source.index(state.position - state.queued_seconds);
            if index != state.focus || !state.wanted.is_empty() {
                self.focus(&mut state, index);
            }
            evict(&mut state);
        }
        Ok(())
    }
}

/// Keeps the chunk being heard and the next ones; drops the rest.
fn evict(state: &mut State) {
    let Some(source) = state.source.as_ref() else { return };
    let heard = source.index(state.position - state.queued_seconds);
    state.chunks.retain(|&index, _| index + 1 >= heard && index <= heard + AHEAD);
}
