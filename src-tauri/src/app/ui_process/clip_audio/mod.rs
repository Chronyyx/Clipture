//! The page's `clip_audio_*` commands, answered in the UI process itself
//! rather than forwarded to the host: the window's process must be the one
//! that plays the sound (ADR 0036).
mod player;

use crate::media::clip_audio::Levels;
use player::Source;
pub use player::Player;
use serde::Deserialize;
use serde_json::{json, Value};
use std::sync::Arc;

pub const PREFIX: &str = "clip_audio_";

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct SourceArgs {
    url: String,
    chunk_seconds: f64,
    duration: f64,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct PositionArgs {
    #[serde(flatten)]
    source: Option<SourceArgs>,
    time: f64,
    #[serde(default = "one")]
    rate: f64,
}

#[derive(Deserialize)]
struct LevelArgs {
    volume: f64,
    gains: Option<Vec<f64>>,
}

fn one() -> f64 {
    1.0
}

fn source(args: SourceArgs) -> Result<Source, String> {
    // Only the host's own media URLs; the host checks the session and owner.
    let trusted = ["clipture-media://localhost/", "http://clipture-media.localhost/", "https://clipture-media.localhost/"]
        .iter()
        .any(|prefix| args.url.starts_with(prefix));
    if !trusted || args.url.len() > 900 || args.url.contains('#') {
        return Err("Invalid clip audio URL".into());
    }
    if !(1.0..=20.0).contains(&args.chunk_seconds) || !args.duration.is_finite() || args.duration < 0.0 {
        return Err("Invalid clip audio chunking".into());
    }
    Ok(Source { url: args.url, chunk_seconds: args.chunk_seconds, duration: args.duration })
}

fn position(args: &PositionArgs) -> Result<(f64, f64), String> {
    if !args.time.is_finite() || args.time < 0.0 || !(0.0625..=16.0).contains(&args.rate) {
        return Err("Invalid clip audio position".into());
    }
    Ok((args.time, args.rate))
}

fn parse<T: for<'de> Deserialize<'de>>(args: Value) -> Result<T, String> {
    serde_json::from_value(args).map_err(|error| format!("Invalid clip audio arguments: {error}"))
}

pub async fn invoke(player: &Arc<Player>, command: &str, args: Value) -> Result<Value, String> {
    match command {
        "prepare" => {
            let args: PositionArgs = parse(args)?;
            let (time, _) = position(&args)?;
            let source = source(args.source.ok_or("Missing clip audio source")?)?;
            Ok(json!(player.prepare(source, time).await))
        }
        "play" => {
            let args: PositionArgs = parse(args)?;
            let (time, rate) = position(&args)?;
            player.play(source(args.source.ok_or("Missing clip audio source")?)?, time, rate);
            Ok(Value::Null)
        }
        "sync" => {
            let args: PositionArgs = parse(args)?;
            let (time, rate) = position(&args)?;
            player.sync(time, rate);
            Ok(Value::Null)
        }
        "pause" => {
            player.pause();
            Ok(Value::Null)
        }
        "levels" => {
            let args: LevelArgs = parse(args)?;
            let valid = |value: f64| value.is_finite() && (0.0..=8.0).contains(&value);
            let gains = args.gains.unwrap_or_default();
            if !valid(args.volume) || gains.len() > 16 || !gains.iter().copied().all(valid) {
                return Err("Invalid clip audio levels".into());
            }
            player.set_levels(Levels {
                volume: args.volume as f32,
                gains: (!gains.is_empty()).then(|| gains.iter().map(|&gain| gain as f32).collect()),
            });
            Ok(Value::Null)
        }
        "peaks" => Ok(json!(player.take_peaks())),
        "close" => {
            player.close();
            Ok(Value::Null)
        }
        _ => Err("Unknown clip audio command".into()),
    }
}
