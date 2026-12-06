mod clip_repair;
mod engine;
mod mic_monitor;
mod settings;

pub use clip_repair::{ClipRepairPhase, ClipRepairStatus};

pub use engine::{
    AudioInputDevice, CapturePressure, ClipRecord, DisplayDevice, EngineConfigure,
    EngineDiagnostics, EngineStatusEvent, HostInfo, HotkeyEvent, HotkeyStatus, SaveClipResult, ClipContentCheck,
    SaveLifecycleEvent, SavePhase, SaveSource,
};
pub use mic_monitor::{MicMonitorAction, MicMonitorState};
pub use settings::{AudioSourceKind, ClipSettings, NotificationPosition, UiTheme};
// Audio sources are built only by tests now; settings normalization owns them.
#[cfg(test)]
pub use settings::AudioSourceRule;
