#!/usr/bin/env python3
"""Generate 32-samples/UI channel impulse responses for DDR4 and LPDDR5 IBIS-AMI."""
import math

def write_impulse_csv(filename, samples_per_ui=32, num_samples=128,
                      delay_samples=6, decay_rate=2.4, rise_rate=9.0,
                      refl_delay_ui=1.15, refl_amp=0.10, refl_decay=3.5):
    imp = [0.0] * num_samples
    refl_idx = delay_samples + int(round(refl_delay_ui * samples_per_ui))

    for i in range(delay_samples, num_samples):
        t_ui = (i - delay_samples) / float(samples_per_ui)
        main = math.exp(-t_ui * decay_rate) * (1.0 - math.exp(-t_ui * rise_rate))
        refl = 0.0
        if i >= refl_idx:
            t_refl = (i - refl_idx) / float(samples_per_ui)
            refl = refl_amp * math.exp(-t_refl * refl_decay) * (1.0 - math.exp(-t_refl * 10.0))
        imp[i] = main + refl

    # Normalize DC gain (area under impulse) to 1.0
    total = sum(imp)
    if total > 0.0:
        imp = [v / total for v in imp]

    with open(filename, "w", encoding="utf-8") as f:
        for v in imp:
            f.write(f"{v:.10f}\n")
    print(f"Wrote {filename} ({num_samples} samples, peak={max(imp):.6f})")

if __name__ == "__main__":
    # DDR4-3200: 312.5 ps UI -> 9.765625 ps/sample (moderate PCB trace loss, wide eye)
    write_impulse_csv(
        "ddr4_channel_impulse.csv",
        samples_per_ui=32,
        num_samples=128,
        delay_samples=6,
        decay_rate=3.2,
        rise_rate=11.0,
        refl_delay_ui=1.1,
        refl_amp=0.08,
        refl_decay=4.0,
    )

    # LPDDR5-6400: 156.25 ps UI -> 4.8828125 ps/sample (balanced ISI + DFE recovery)
    write_impulse_csv(
        "lpddr5_channel_impulse.csv",
        samples_per_ui=32,
        num_samples=128,
        delay_samples=6,
        decay_rate=3.0,
        rise_rate=10.5,
        refl_delay_ui=1.15,
        refl_amp=0.09,
        refl_decay=3.8,
    )
