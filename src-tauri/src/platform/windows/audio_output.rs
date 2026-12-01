//! A shared-mode output stream on the default device, for clip audio played
//! by the window's own process. Windows converts its 48 kHz float stereo to
//! the device's format and signals `event()` whenever it wants more.
use windows::{
    core::Result,
    Win32::{
        Foundation::{CloseHandle, HANDLE},
        Media::Audio::{
            eConsole, eRender, IAudioClient, IAudioRenderClient, IMMDeviceEnumerator, MMDeviceEnumerator,
            AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, WAVEFORMATEX,
        },
        System::{
            Com::{CoCreateInstance, CLSCTX_ALL},
            Threading::CreateEventW,
        },
    },
};

/// 48 kHz, so it matches the host's chunks with no resampling of our own.
pub const OUTPUT_RATE: u32 = 48_000;
/// 40 ms buffered: short enough to keep the picture in sync, long enough
/// that a busy moment on the machine does not starve the device.
/// `WAVE_FORMAT_IEEE_FLOAT`, which lives in the multimedia bindings.
const WAVE_FORMAT_IEEE_FLOAT: u16 = 3;
const BUFFER_100NS: i64 = 400_000;

pub struct AudioOutput {
    client: IAudioClient,
    render: IAudioRenderClient,
    event: HANDLE,
    buffer_frames: u32,
}

// The interfaces are created and used on one thread; the struct only moves
// to it once, before use (COM is initialized multithreaded there).
unsafe impl Send for AudioOutput {}

impl AudioOutput {
    /// The calling thread must have COM initialized (multithreaded).
    pub fn open() -> Result<Self> {
        unsafe {
            let devices: IMMDeviceEnumerator = CoCreateInstance(&MMDeviceEnumerator, None, CLSCTX_ALL)?;
            let device = devices.GetDefaultAudioEndpoint(eRender, eConsole)?;
            let client: IAudioClient = device.Activate(CLSCTX_ALL, None)?;
            let format = WAVEFORMATEX {
                wFormatTag: WAVE_FORMAT_IEEE_FLOAT,
                nChannels: 2,
                nSamplesPerSec: OUTPUT_RATE,
                nAvgBytesPerSec: OUTPUT_RATE * 8,
                nBlockAlign: 8,
                wBitsPerSample: 32,
                cbSize: 0,
            };
            client.Initialize(
                AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_EVENTCALLBACK
                    | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
                    | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                BUFFER_100NS,
                0,
                &format,
                None,
            )?;
            let event = CreateEventW(None, false, false, None)?;
            let output = Self {
                render: client.GetService()?,
                buffer_frames: client.GetBufferSize()?,
                client,
                event,
            };
            output.client.SetEventHandle(output.event)?;
            Ok(output)
        }
    }

    pub fn event(&self) -> HANDLE {
        self.event
    }

    /// Frames queued but not yet heard.
    pub fn queued(&self) -> Result<u32> {
        unsafe { self.client.GetCurrentPadding() }
    }

    /// Hands the free part of the buffer (interleaved stereo) to `fill`.
    pub fn write(&self, fill: impl FnOnce(&mut [f32])) -> Result<()> {
        let free = self.buffer_frames.saturating_sub(self.queued()?);
        if free == 0 {
            return Ok(());
        }
        unsafe {
            let data = self.render.GetBuffer(free)?;
            fill(std::slice::from_raw_parts_mut(data.cast::<f32>(), free as usize * 2));
            self.render.ReleaseBuffer(free, 0)
        }
    }

    pub fn start(&self) -> Result<()> {
        unsafe { self.client.Start() }
    }

    /// Drops everything queued, for a jump to another moment.
    pub fn flush(&self) -> Result<()> {
        unsafe {
            self.client.Stop()?;
            self.client.Reset()?;
            self.client.Start()
        }
    }
}

impl Drop for AudioOutput {
    fn drop(&mut self) {
        unsafe {
            let _ = self.client.Stop();
            let _ = CloseHandle(self.event);
        }
    }
}
