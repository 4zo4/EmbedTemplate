// ddr_ami_channel.h — IBIS-AMI TX/RX Channel & 2D Eye Evaluator for DDR4/LPDDR5
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ddr_sim {

struct AmiEqConfig {
    // TX 3-tap FIR (matches example_tx.ami)
    int tx_tap_units = 27;
    int tx_tap_np1 = 2; // Pre-tap
    int tx_tap_nm1 = 4; // Post-tap 1
    int tx_tap_nm2 = 0; // Post-tap 2

    // RX CTLE (matches example_rx.ami: ctle_mode 0=Off, 1=Manual)
    int    ctle_mode = 1;
    double ctle_freq_hz = 3.2e9;
    double ctle_mag_db = 6.0;
    double ctle_bw_hz = 12.0e9;
    double ctle_dcgain_db = 0.0;

    // RX DFE (matches example_rx.ami: dfe_mode 0=Off, 1=Manual, 2=Adaptive)
    int    dfe_mode = 0;
    int    dfe_ntaps = 2;
    double dfe_gain = 0.1;

    // PVT & Channel Impairment Controls (driven from DdrMboxLpddr5 / corner)
    int16_t temp_c = 25;
    int8_t  volt_delta_mv = 0;
    int8_t  dcd_taps = 0;
    double  bit_time_ps = 156.25; // 6400 MT/s default

    double jitter_rms_taps = 0.0; // Horizontal eye closure from RJ/SJ (in 1/64 UI taps)
    double noise_mv = 0.0;        // Vertical eye closure from crosstalk/supply noise (mV)
    double extra_isi_loss = 0.0;  // Extra post-cursor ISI tail multiplier (0.0 .. 1.0)
};

class DdrAmiChannel {
  public:
    DdrAmiChannel() = default;
    ~DdrAmiChannel();

    DdrAmiChannel(const DdrAmiChannel &) = delete;
    DdrAmiChannel &operator=(const DdrAmiChannel &) = delete;

    // Loads TX/RX .so libraries and optional Channel_Impulse.csv.
    // Returns true if .so models loaded; false enables safe pass-through fallback.
    bool init(const std::string &tx_so_path, const std::string &rx_so_path, const std::string &impulse_csv_path = "");

    bool is_active() const
    {
        return active_;
    }

    // Recomputes equalized impulse + 2D (Vref[0..127] x Tap[0..63]) eye margin cache
    void configure(const AmiEqConfig &cfg);

    // Evaluates a 16-bit burst at (tap 0..63, vref 0..127) with per-bit skew & PBD.
    // Corrupts bits that fall outside the IBIS-AMI equalized eye.
    uint16_t apply_channel_16b(uint16_t tx_word, uint8_t vref_code, uint8_t sample_tap, const uint8_t bit_skew_taps[16], const uint8_t bit_pbd_taps[16], bool is_write) const;

    // Single-bit check for ddr4_phy_training.cpp (vref 0..63, tap 0..true_mdl_360_taps)
    bool check_bit_pass(uint8_t vref_code_64, int32_t sample_tap, int32_t ideal_center_tap, uint32_t mdl_360_taps) const;

    uint16_t eye_width_taps() const
    {
        return cached_eye_width_;
    }
    uint16_t eye_height_steps() const
    {
        return cached_eye_height_;
    }

    // Applies deterministic/pseudo-random bit flips to a 64-bit DRAM R/W word
    // when the trained (sample_tap, vref_code) falls near or outside the impaired eye.
    uint64_t impair_ddr_data(uint64_t data, uint8_t vref_code, uint8_t sample_tap, uint64_t addr) const;

    // Exports the 128x64 (Vref x Tap) normalized eye margin matrix to a CSV file
    bool export_eye_csv(const std::string &csv_path) const;

    // Prints a compact ASCII 2D eye diagram (Vref vs. Tap) to stdout or a file
    void dump_eye_ascii(std::FILE *out = stdout, const char *label = "IBIS-AMI Eye") const;

  private:
    struct Plugin {
        void *handle = nullptr;
        void *mem = nullptr;
        long (*ami_init)(double *, long, long, double, double, char *, char **, void **, char **) = nullptr;
        long (*ami_getwave)(double *, long, double *, char **, void *) = nullptr;
        long (*ami_close)(void *) = nullptr;

        bool load(const std::string &path);
        void unload();
    };

    void load_base_impulse(const std::string &csv_path);
    void rebuild_eye_cache();

    bool                active_ = false;
    Plugin              tx_;
    Plugin              rx_;
    AmiEqConfig         cfg_{};
    std::vector<double> base_impulse_;
    double              sample_interval_ps_ = 4.8828125; // 32 samples per UI at 6400 MT/s

    // Cached 2D eye margin: [vref 0..127][tap 0..63] -> normalized eye margin
    std::array<std::array<float, 64>, 128> eye_margin_{};
    uint16_t                               cached_eye_width_ = 0;
    uint16_t                               cached_eye_height_ = 0;
};

#ifdef DDR_CONFIG_REG // for ddr_sim.h
static inline void config_ddr_impairments(ddr_sim::AmiEqConfig *cfg, uint32_t config)
{
    cfg->jitter_rms_taps = static_cast<double>(DDR_GET_JITTER_HALF_TAPS(config)) * 0.5;
    cfg->noise_mv = static_cast<double>(DDR_GET_NOISE_4MV(config)) * 4.0;
    cfg->extra_isi_loss = static_cast<double>(DDR_GET_ISI_3PCT(config)) * 0.03;
}
#endif // DDR_CONFIG_REG

} // namespace ddr_sim

#ifdef DDR_CONFIG_REG // for ddr_sim.h
static inline int8_t corner_volt_offset(ddr_process_corner_t corner)
{
    switch (corner) {
    case DDR_CORNER_FF:
        return -10;
    case DDR_CORNER_SS:
        return +10;
    case DDR_CORNER_SF:
    case DDR_CORNER_FS:
    case DDR_CORNER_TT:
    default:
        return 0;
    }
}

static inline int8_t corner_dcd_offset(ddr_process_corner_t corner)
{
    switch (corner) {
    case DDR_CORNER_SF:
        return +3; // Slow NMOS / Fast PMOS WCK duty-cycle skew
    case DDR_CORNER_FS:
        return -3; // Fast NMOS / Slow PMOS WCK duty-cycle skew
    default:
        return 0;
    }
}
#endif // DDR_CONFIG_REG
