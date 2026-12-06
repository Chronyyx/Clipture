//! The settings page's mic test. The engine plays the processed microphone,
//! exactly as it is recorded, and reports meter readings the page polls.
use serde::{Deserialize, Serialize};

#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq)]
#[serde(rename_all = "lowercase")]
pub enum MicMonitorAction {
    Start,
    /// Reads new meter readings and keeps the test playing.
    Poll,
    Stop,
}

/// About 40 ms of the microphone.
#[derive(Clone, Debug, Default, Deserialize, Serialize, PartialEq)]
#[serde(rename_all = "camelCase", default)]
pub struct MicMonitorLevel {
    /// RMS of the input before volume, 0..1 of full scale (noise gate scale).
    pub input: f32,
    /// Peak of what is recorded, after loudness and the limiter, 0..1.
    pub peak: f32,
    pub open: bool,
    /// The limiter turned the voice down in this window.
    pub limited: bool,
}

#[derive(Clone, Debug, Default, Deserialize, Serialize, PartialEq)]
#[serde(rename_all = "camelCase", default)]
pub struct MicMonitorState {
    pub active: bool,
    pub status: String,
    pub microphone: String,
    /// Pass back as `since` to receive only newer readings.
    pub seq: u64,
    pub levels: Vec<MicMonitorLevel>,
}

impl MicMonitorState {
    pub fn unavailable(status: &str) -> Self {
        Self { status: status.to_string(), ..Self::default() }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_the_engine_reply() {
        let state: MicMonitorState = serde_json::from_str(
            r#"{"active":true,"status":"Listening","microphone":"Selected mic: Headset","seq":7,
                "levels":[{"input":0.02,"peak":0.89,"open":true,"limited":true}]}"#,
        )
        .unwrap();
        assert!(state.active);
        assert_eq!(state.seq, 7);
        assert_eq!(state.levels[0], MicMonitorLevel { input: 0.02, peak: 0.89, open: true, limited: true });
    }

    #[test]
    fn rejects_unknown_actions() {
        assert_eq!(serde_json::from_str::<MicMonitorAction>(r#""poll""#).unwrap(), MicMonitorAction::Poll);
        assert!(serde_json::from_str::<MicMonitorAction>(r#""record""#).is_err());
    }
}
