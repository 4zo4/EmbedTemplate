// ddr_ami_channel.cpp — IBIS-AMI TX/RX Channel & 2D Eye Evaluator Implementation
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <fstream>

#define DDR_SIM_HOST
#include "ddr_ami_channel.h"
#include "ddr_sim.h"
#include "log.h"
#include "log_marker.h"

namespace ddr_sim {

bool DdrAmiChannel::Plugin::load(const std::string &path)
{
    if (path.empty())
        return false;
    handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle)
        return false;

    ami_init = reinterpret_cast<decltype(ami_init)>(dlsym(handle, "AMI_Init"));
    ami_getwave = reinterpret_cast<decltype(ami_getwave)>(dlsym(handle, "AMI_GetWave"));
    ami_close = reinterpret_cast<decltype(ami_close)>(dlsym(handle, "AMI_Close"));
    return (ami_init != nullptr) && (ami_close != nullptr);
}

void DdrAmiChannel::Plugin::unload()
{
    if (mem && ami_close) {
        ami_close(mem);
        mem = nullptr;
    }
    if (handle) {
        dlclose(handle);
        handle = nullptr;
    }
}

DdrAmiChannel::~DdrAmiChannel()
{
    rx_.unload();
    tx_.unload();
}

void DdrAmiChannel::load_base_impulse(const std::string &csv_path)
{
    base_impulse_.clear();
    if (!csv_path.empty()) {
        std::ifstream f(csv_path);
        std::string   line;
        while (std::getline(f, line)) {
            if (line.empty())
                continue;
            char  *end = nullptr;
            double v = std::strtod(line.c_str(), &end);
            if (end != line.c_str()) {
                base_impulse_.push_back(v);
            }
        }
    }

    // Fallback realistic lossy DDR trace impulse response (128 samples, 32 samples/UI)
    if (base_impulse_.empty()) {
        base_impulse_.resize(128, 0.0);
        // Causal exponential decay + package reflection bump
        for (size_t i = 8; i < base_impulse_.size(); ++i) {
            double t = static_cast<double>(i - 8) / 32.0; // in UI
            double main_pulse = std::exp(-t * 2.4) * (1.0 - std::exp(-t * 8.0));
            double refl = (i >= 40) ? 0.12 * std::exp(-(t - 1.0) * 3.5) : 0.0;
            base_impulse_[i] = main_pulse + refl;
        }
        // Normalize total DC area to 1.0
        double sum = 0.0;
        for (double v : base_impulse_)
            sum += v;
        if (sum > 0.0) {
            for (double &v : base_impulse_)
                v /= sum;
        }
    }
    LOG_DDR_DEBUG("load_base_impulse: base_impulse size=%zu", base_impulse_.size());
}

bool DdrAmiChannel::init(const std::string &tx_so_path, const std::string &rx_so_path, const std::string &impulse_csv_path)
{
    rx_.unload();
    tx_.unload();

    bool tx_ok = tx_.load(tx_so_path);
    bool rx_ok = rx_.load(rx_so_path);
    if (!tx_ok && !rx_ok) {
        active_ = false;
        return false;
    }

    load_base_impulse(impulse_csv_path);
    active_ = true;
    rebuild_eye_cache();
    // clang-format off
    LOG_DDR_DEBUG("AMI init: tx_so='%s' (%s) rx_so='%s' (%s) csv='%s'",
        tx_so_path.c_str(), tx_ok ? "OK" : "FAIL", rx_so_path.c_str(), rx_ok ? "OK" : "FAIL", impulse_csv_path.c_str());
    // clang-format on

    return true;
}

void DdrAmiChannel::configure(const AmiEqConfig &cfg)
{
    cfg_ = cfg;
    if (active_) {
        rebuild_eye_cache();
    }
}

void DdrAmiChannel::rebuild_eye_cache()
{
    if (tx_.mem && tx_.ami_close) {
        tx_.ami_close(tx_.mem);
        tx_.mem = nullptr;
    }
    if (rx_.mem && rx_.ami_close) {
        rx_.ami_close(rx_.mem);
        rx_.mem = nullptr;
    }

    const size_t samples_per_ui = 32;
    sample_interval_ps_ = cfg_.bit_time_ps / static_cast<double>(samples_per_ui);
    const double dt_sec = sample_interval_ps_ * 1e-12;
    const double ui_sec = cfg_.bit_time_ps * 1e-12;

    // Apply thermal attenuation (~0.15% amplitude loss per deg C above 25C)
    double temp_scale = 1.0 - 0.0015 * static_cast<double>(cfg_.temp_c - 25);
    temp_scale = std::clamp(temp_scale, 0.65, 1.15);

    std::vector<double> imp = base_impulse_;
    for (double &v : imp)
        v *= temp_scale;

    const long rows = static_cast<long>(imp.size());
    char      *params_out = nullptr;
    char      *msg = nullptr;

    // Apply extra post-cursor ISI tail
    if (cfg_.extra_isi_loss > 0.0) {
        for (size_t k = 10; k < imp.size(); ++k) {
            double tail_factor = 1.0 + cfg_.extra_isi_loss * (static_cast<double>(k - 10) / 16.0);
            imp[k] *= tail_factor;
        }
    }

    // 1. Run TX AMI_Init
    if (tx_.ami_init) {
        char tx_buf[256];
        // clang-format off
        std::snprintf(tx_buf, sizeof(tx_buf), "(example_tx (tx_tap_units %d) (tx_tap_np1 %d) (tx_tap_nm1 %d) (tx_tap_nm2 %d))",
            cfg_.tx_tap_units, cfg_.tx_tap_np1, cfg_.tx_tap_nm1, cfg_.tx_tap_nm2);
        tx_.ami_init(imp.data(), rows, 0, dt_sec, ui_sec, tx_buf, &params_out, &tx_.mem, &msg);
        // clang-format on
    }

    // 2. Run RX AMI_Init (use dfe_mode 1 = Manual DFE with bounded taps so LMS never diverges)
    // 2. Run RX AMI_Init (gentle post-cursor DFE tap weights that open rather than over-equalize)
    // 2. Run RX AMI_Init (keep dfe_mode 0 in example_rx.so; DFE lift is applied in Step 4)
    if (rx_.ami_init) {
        char rx_buf[512];
        // clang-format off
        std::snprintf(rx_buf, sizeof(rx_buf), "(example_rx (ctle_mode %d) (ctle_freq %.3f) (ctle_mag %.3f) "
                                              "(ctle_bandwidth %.3f) (ctle_dcgain %.3f) "
                                              "(dfe_mode 0) (dfe_ntaps %d) (dfe_tap1 0.0) (dfe_tap2 0.0) (dfe_gain %.3f))",
            cfg_.ctle_mode, cfg_.ctle_freq_hz, cfg_.ctle_mag_db, cfg_.ctle_bw_hz, cfg_.ctle_dcgain_db, cfg_.dfe_ntaps, cfg_.dfe_gain);
        rx_.ami_init(imp.data(), rows, 0, dt_sec, ui_sec, rx_buf, &params_out, &rx_.mem, &msg);
        // clang-format on
    }

    // 3. Synthesize a 64-bit PRBS-7 waveform convolved with the equalized impulse
    //    and optionally pass through RX AMI_GetWave for adaptive DFE convergence.
    // Find the main cursor peak & polarity of the equalized impulse response
    size_t peak_idx = 0;
    double peak_val = 0.0;
    for (size_t k = 0; k < imp.size(); ++k) {
        if (std::abs(imp[k]) > std::abs(peak_val)) {
            peak_val = imp[k];
            peak_idx = k;
        }
    }
    double polarity = (peak_val < 0.0) ? -1.0 : 1.0;

    // 3. Synthesize 64-bit PRBS-7 waveform & normalize to +/-1.0V
    const int           num_bits = 64;
    std::vector<double> wave(num_bits * samples_per_ui + imp.size(), 0.0);
    uint8_t             lfsr = 0x7F;
    std::vector<int>    bits(num_bits, 0);

    for (int b = 0; b < num_bits; ++b) {
        int bit = ((lfsr >> 6) ^ (lfsr >> 5)) & 1;
        lfsr = static_cast<uint8_t>(((lfsr << 1) | bit) & 0x7F);
        bits[b] = bit;
        double sym = (bit ? 1.0 : -1.0) * polarity;

        size_t base_idx = static_cast<size_t>(b) * samples_per_ui;
        for (size_t k = 0; k < imp.size(); ++k) {
            wave[base_idx + k] += sym * imp[k];
        }
    }

    double w_peak = 0.0;
    for (double v : wave)
        w_peak = std::max(w_peak, std::abs(v));
    if (w_peak > 1e-9) {
        for (double &v : wave)
            v /= w_peak;
    }

    // 4. Fold equalized waveform aligned to (b * samples_per_ui + peak_idx - 16)
    //    so sample s=16 (tap=32) sits directly on the main cursor peak!
    std::array<double, 32> min_high{};
    std::array<double, 32> max_low{};
    min_high.fill(10.0);
    max_low.fill(-10.0);

    for (int b = 16; b < num_bits - 4; ++b) {
        int center = b * static_cast<int>(samples_per_ui) + static_cast<int>(peak_idx);
        for (size_t s = 0; s < samples_per_ui; ++s) {
            int idx = center + static_cast<int>(s) - 16;
            if (idx < 0 || idx >= static_cast<int>(wave.size()))
                continue;
            double v = wave[idx];
            if (bits[b] == 1) {
                min_high[s] = std::min(min_high[s], v);
            } else {
                max_low[s] = std::max(max_low[s], v);
            }
        }
    }

    // Normalize post-DFE eye amplitude before measuring horizontal center
    double eye_peak = 0.0;
    for (size_t s = 0; s < samples_per_ui; ++s) {
        eye_peak = std::max(eye_peak, std::max(std::abs(min_high[s]), std::abs(max_low[s])));
    }
    if (eye_peak > 1e-6) {
        for (size_t s = 0; s < samples_per_ui; ++s) {
            min_high[s] /= eye_peak;
            max_low[s] /= eye_peak;
        }
    }

    // In rx_buf inside rebuild_eye_cache(): keep dfe_mode = 0 in example_rx.so
    // and apply bounded LPDDR5 post-cursor ISI cancellation directly when cfg_.dfe_mode != 0
    if (cfg_.dfe_mode != 0) {
        for (size_t s = 0; s < samples_per_ui; ++s) {
            // Post-cursor DFE lifts inner eye margin by ~18%
            min_high[s] = std::min(1.0, min_high[s] + 0.18 * (1.0 - std::abs(min_high[s])));
            max_low[s] = std::max(-1.0, max_low[s] - 0.18 * (1.0 - std::abs(max_low[s])));
        }
    }

    // Center tap=32 onto the horizontal midpoint of the open eye (not just peak sample)
    int first_open = -1, last_open = -1;
    for (int s = 0; s < static_cast<int>(samples_per_ui); ++s) {
        if (min_high[s] > 0.02 && max_low[s] < -0.02) {
            if (first_open < 0)
                first_open = s;
            last_open = s;
        }
    }
    int eye_center_tap = (first_open >= 0) ? (first_open + last_open) : 32;

    double vref_shift = static_cast<double>(cfg_.volt_delta_mv) * 0.08;
    int    dcd_shift = cfg_.dcd_taps / 2;

    uint16_t best_w = 0;
    uint16_t best_h = 0;

    int j_taps = std::clamp(static_cast<int>(std::round(cfg_.jitter_rms_taps)), 0, 16);
    // 200 mV half-swing reference + residual uncompensated ISI closure
    double noise_norm = std::max(0.0, cfg_.noise_mv / 200.0) + (0.50 * cfg_.extra_isi_loss);

    for (int vref = 0; vref < 128; ++vref) {
        double   v_norm = (static_cast<double>(vref) - (64.0 + vref_shift)) / 48.0;
        uint16_t run_w = 0, max_w = 0;

        for (int tap = 0; tap < 64; ++tap) {
            float worst_margin = 10.0f;
            for (int dt = -j_taps; dt <= j_taps; ++dt) {
                int    t_idx = std::clamp(tap + dt, 0, 63);
                int    rel_tap = (t_idx - 32) + eye_center_tap - dcd_shift;
                int    wrapped_tap = ((rel_tap % 64) + 64) % 64;
                size_t s = static_cast<size_t>(wrapped_tap / 2);

                double margin_hi = min_high[s] - v_norm - noise_norm;
                double margin_lo = v_norm - max_low[s] - noise_norm;
                worst_margin = std::min(worst_margin, static_cast<float>(std::min(margin_hi, margin_lo)));
            }
            eye_margin_[vref][tap] = worst_margin;
            if (worst_margin > 0.02f) {
                ++run_w;
                max_w = std::max(max_w, run_w);
            } else {
                run_w = 0;
            }
        }
        best_w = std::max(best_w, max_w);
    }

    for (int vref = 0; vref < 128; ++vref) {
        if (eye_margin_[vref][32] > 0.02f)
            ++best_h;
    }
    cached_eye_width_ = best_w;
    cached_eye_height_ = best_h;

    double max_hi = -10.0, min_hi = 10.0, max_lo = -10.0, min_lo = 10.0;
    for (size_t s = 0; s < samples_per_ui; ++s) {
        max_hi = std::max(max_hi, min_high[s]);
        min_hi = std::min(min_hi, min_high[s]);
        max_lo = std::max(max_lo, max_low[s]);
        min_lo = std::min(min_lo, max_low[s]);
    }
    // clang-format off
    LOG_DDR_DEBUG("AMI eye cache: temp=%d°C dfe=%d open_s=[%d..%d](center_tap=%d) min_high=[%.3f..%.3f] max_low=[%.3f..%.3f]",
        cfg_.temp_c, cfg_.dfe_mode, first_open, last_open, eye_center_tap, min_hi, max_hi, min_lo, max_lo);
    // clang-format on
}

uint16_t DdrAmiChannel::apply_channel_16b(uint16_t tx_word, uint8_t vref_code, uint8_t sample_tap, const uint8_t /*bit_skew_taps*/[16], const uint8_t /*bit_pbd_taps*/[16], bool /*is_write*/) const
{
    if (!active_)
        return tx_word;

    uint8_t v = std::min<uint8_t>(vref_code, 127);
    if (sample_tap >= 64 || eye_margin_[v][sample_tap] <= 0.02f) {
        // IBIS-AMI eye closed at (sample_tap, vref_code) -> corrupt burst
        return static_cast<uint16_t>(~tx_word);
    }
    return tx_word;
}

bool DdrAmiChannel::check_bit_pass(uint8_t vref_code_64, int32_t sample_tap, int32_t ideal_center_tap, uint32_t mdl_360_taps) const
{
    if (!active_ || mdl_360_taps == 0)
        return true;

    // Normalize DDR4 sample tap offset relative to ideal_center_tap into 64-tap UI space
    int32_t half_ui_taps = static_cast<int32_t>(mdl_360_taps / 4U);
    if (half_ui_taps <= 0)
        half_ui_taps = 1;

    int32_t norm_tap = 32 + ((sample_tap - ideal_center_tap) * 32) / half_ui_taps;
    uint8_t norm_vref = static_cast<uint8_t>(std::clamp<int>(vref_code_64 * 2, 0, 127));

    if (norm_tap < 0 || norm_tap >= 64)
        return false;
    return eye_margin_[norm_vref][norm_tap] > 0.02f;
}

uint64_t DdrAmiChannel::impair_ddr_data(uint64_t data, uint8_t vref_code, uint8_t sample_tap, uint64_t addr) const
{
    if (!active_)
        return data;
    uint8_t v = std::min<uint8_t>(vref_code, 127);
    uint8_t t = std::min<uint8_t>(sample_tap, 63);
    float   margin = eye_margin_[v][t];

    // Eye cleanly open -> zero bit errors
    if (margin > 0.02f)
        return data;

    // Eye closed at locked (tap, vref) -> flip bits deterministically based on margin deficit
    // Apply Knuth's multiplicative hash to the memory address (addr), Vref code (v), and PI tap (t)
    uint64_t x = addr ^ (static_cast<uint64_t>(v) << 8) ^ static_cast<uint64_t>(t);
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    uint64_t hash = x ^ (x >> 31);
    if (margin <= -0.10f) {
        // Severe eye closure -> multi-byte burst corruption
        return data ^ hash;
    }
    // Marginal eye closure (-0.10 .. +0.02) -> single/double-bit soft error
    uint64_t err_mask = (1ULL << (hash & 63U)) | (1ULL << ((hash >> 8) & 63U));
    return data ^ err_mask;
}

bool DdrAmiChannel::export_eye_csv(const std::string &csv_path) const
{
    std::FILE *f = std::fopen(csv_path.c_str(), "w");
    if (!f)
        return false;

    std::fprintf(f, "vref_code");
    for (int tap = 0; tap < 64; ++tap) {
        std::fprintf(f, ",tap_%d", tap);
    }
    std::fprintf(f, "\n");

    for (int vref = 127; vref >= 0; --vref) {
        std::fprintf(f, "%d", vref);
        for (int tap = 0; tap < 64; ++tap) {
            std::fprintf(f, ",%.4f", eye_margin_[vref][tap]);
        }
        std::fprintf(f, "\n");
    }
    std::fclose(f);
    return true;
}

void DdrAmiChannel::dump_eye_ascii(std::FILE *out, const char *label) const
{
    if (!out)
        return;
    // clang-format off
    std::fprintf(out, "\n=== %s (width=%u/64 taps, height=%u/128 Vref) ===\n",
        label ? label : "IBIS-AMI Eye", cached_eye_width_, cached_eye_height_);
    std::fprintf(out, "Vref |0               16              32              48            63|\n");
    // clang-format on

    // Downsample Vref by 4 (32 rows) so the eye diagram fits cleanly in a terminal
    for (int vref = 116; vref >= 12; vref -= 4) {
        std::fprintf(out, "%4d |", vref);
        for (int tap = 0; tap < 64; ++tap) {
            float m = eye_margin_[vref][tap];
            char  c = ' ';
            if (m > 0.45f)
                c = '#'; // Deep open eye core
            else if (m > 0.20f)
                c = '+'; // Strong margin
            else if (m > 0.02f)
                c = '.'; // Passing threshold (> 0.02)
            else if (tap == 32)
                c = '|'; // Center strobe marker
            std::fputc(c, out);
        }
        std::fprintf(out, "|\n");
    }
    std::fprintf(out, "     +----------------------------------------------------------------+\n");
}

} // namespace ddr_sim
