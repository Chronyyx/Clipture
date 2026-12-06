import { useEffect, useState } from "react";
import type { MicMonitorLevel } from "../../../../shared/types";
import { clipture } from "../../../platform";
import { visualizerLevelFromRms } from "./audioMath";

type GateMeterSample = {
  level: number;
  open: boolean;
  limited: boolean;
};

const meterLength = 36;
const pollIntervalMs = 100;
const emptyGateMeterSamples: GateMeterSample[] = Array.from({ length: meterLength }, () => ({ level: 0, open: false, limited: false }));

function meterSample(level: MicMonitorLevel): GateMeterSample {
  return { level: visualizerLevelFromRms(level.input), open: level.open, limited: level.limited };
}

function meterBarClass(sample: GateMeterSample) {
  if (!sample.open) return "mic-meter-bar cut";
  return sample.limited ? "mic-meter-bar open limited" : "mic-meter-bar open";
}

// The engine plays the processed microphone exactly as clips record it, using
// the saved settings, so every change on this page is heard as it is made.
// Bars show the input against the gate threshold; amber bars are where the
// limiter turned the voice down to stop it clipping.
export function TestMicButton({
  noiseGateEnabled,
  autoNoiseGate,
  noiseGateThreshold
}: {
  noiseGateEnabled: boolean;
  autoNoiseGate: boolean;
  noiseGateThreshold: number;
}) {
  const [testing, setTesting] = useState(false);
  const [meterSamples, setMeterSamples] = useState<GateMeterSample[]>(emptyGateMeterSamples);
  const [status, setStatus] = useState("");

  useEffect(() => {
    if (!testing) {
      setMeterSamples(emptyGateMeterSamples);
      setStatus("");
      return;
    }

    let cancelled = false;
    let timer: ReturnType<typeof setTimeout> | undefined;
    let since = 0;

    const poll = async (action: "start" | "poll") => {
      try {
        const state = await clipture.micMonitor(action, since);
        if (cancelled) return;
        since = state.seq;
        const incoming = state.levels.map(meterSample);
        if (incoming.length) {
          setMeterSamples((samples) => [...samples, ...incoming].slice(-meterLength));
        }
        const micOff = /off|unavailable|no microphone/i.test(state.microphone);
        setStatus(micOff ? state.microphone : state.status === "Listening" ? "" : state.status);
        // The engine ends the test when its lease lapses (for example after a
        // slow poll); start it again while this page still wants it.
        timer = setTimeout(() => void poll(state.active ? "poll" : "start"), pollIntervalMs);
      } catch (error) {
        if (cancelled) return;
        setStatus(error instanceof Error ? error.message : String(error));
        timer = setTimeout(() => void poll("start"), 1000);
      }
    };
    void poll("start");

    return () => {
      cancelled = true;
      if (timer) clearTimeout(timer);
      void clipture.micMonitor("stop").catch(() => undefined);
    };
  }, [testing]);

  const thresholdPercent = noiseGateEnabled
    ? visualizerLevelFromRms(autoNoiseGate ? 0.01 : noiseGateThreshold) * 100
    : 0;

  return (
    <div className="mic-test">
      <div className="mic-visualizer" title="Mic preview: green passes the gate, amber is smoothed by the limiter">
        <div className="mic-threshold-line" style={{ bottom: `${thresholdPercent}%` }} />
        {meterSamples.map((sample, index) => (
          <span
            className={meterBarClass(sample)}
            key={index}
            style={{ height: `${Math.max(4, sample.level * 100)}%` }}
          />
        ))}
      </div>
      <button
        className={testing ? "secondary-button active" : "secondary-button"}
        onClick={() => setTesting(!testing)}
      >
        {testing ? "Stop Testing" : "Test Mic"}
      </button>
      {status && <p className="mic-test-status">{status}</p>}
    </div>
  );
}
