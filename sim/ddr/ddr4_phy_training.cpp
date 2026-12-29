#include <cstdint>
#include <cstdio>
#include <cstring>

#define DDR_SIM_HOST
#include "ddr_sim.h"
#include "ddr_ami_channel.h"
#include "ddr4_phy_training.h"
#include "log.h"
#include "log_marker.h"
#include "system.h" // From LiteDRAM for cdelay()
#include "utils.h"

typedef struct Ddr4ChAmi {
    bool                    initialized;
    ddr_sim::DdrAmiChannel *top;
    ddr_sim::AmiEqConfig    cfg;
} Ddr4ChAmi_t;

// Behavioral Channel State (Models silicon PVT + PCB trace skew in Verilator)
static struct {
    ddr_process_corner_t corner;
    uint32_t             true_mdl_360_taps;
    uint8_t              true_zq_pu;
    uint8_t              true_zq_pd;
    int8_t               pcb_dq_skew_taps[8]; /* Static per-pin PCB trace skew (-3 .. +4 taps) */
    uint8_t              true_eye_center_vref;
    uint8_t              half_eye_width_taps;
    uint8_t              half_eye_height_vref;
    uint8_t              locked_vref;
    uint32_t             locked_dqs_tap;
    uint32_t             last_vt_mdl_taps;
    Ddr4ChAmi_t         *ami;
} ddr_phy_env;

void setup_log_file(const char *file_path_str, int max_backups = 2);

void config_ddr4_impairments(uint32_t config)
{
    ddr_sim::config_ddr_impairments(&ddr_phy_env.ami->cfg, config);
    ddr_phy_env.ami->top->configure(ddr_phy_env.ami->cfg);
}

static inline int16_t corner_base_temp(ddr_process_corner_t corner)
{
    switch (corner) {
    case DDR_CORNER_FF:
        return 0;
    case DDR_CORNER_SS:
        return 95;
    case DDR_CORNER_SF:
    case DDR_CORNER_FS:
    case DDR_CORNER_TT:
    default:
        return 25;
    }
}

static void init_ami(uint32_t config)
{
    if (!ddr_phy_env.ami)
        ddr_phy_env.ami = new Ddr4ChAmi_t{};

    if (!ddr_phy_env.ami->initialized) {
        ddr_phy_env.ami->top = new ddr_sim::DdrAmiChannel();
        std::string base = STR(IBISAMI_DIR);
        std::string impulse_csv = std::string(STR(DDRSIM_DIR)) + "/ddr4_channel_impulse.csv";

        ddr_phy_env.ami->top->init(base + "/example_tx.so", base + "/example_rx.so", impulse_csv);
        ddr_phy_env.ami->initialized = true;
    }

    ddr_phy_env.ami->cfg = ddr_sim::AmiEqConfig{};
    ddr_phy_env.ami->cfg.dfe_mode = 0;        // DDR4 has no RX DFE
    ddr_phy_env.ami->cfg.bit_time_ps = 312.5; // DDR4-3200 UI
    ddr_phy_env.ami->cfg.temp_c = corner_base_temp(ddr_phy_env.corner);
    ddr_phy_env.ami->cfg.volt_delta_mv = corner_volt_offset(ddr_phy_env.corner);

    config_ddr4_impairments(config);
}

void init_ddr4_phy_training(uint32_t config)
{
    Ddr4ChAmi_t *prev_ami = ddr_phy_env.ami; // preserve previous ami for retraining
    std::memset(&ddr_phy_env, 0, sizeof(ddr_phy_env));
    ddr_phy_env.ami = prev_ami;
    ddr_phy_env.corner = static_cast<ddr_process_corner_t>(DDR_GET_PROCESS_CORNER(config));
    init_ami(config);

    // Configure simulated silicon characteristics based on Process Corner
    switch (ddr_phy_env.corner) {
    case DDR_CORNER_FF:
        ddr_phy_env.true_mdl_360_taps = 64; /* Fast gates = fewer taps per T_CLK */
        ddr_phy_env.true_zq_pu = 28;        /* Stronger PMOS = fewer legs for 240R */
        ddr_phy_env.true_zq_pd = 31;
        break;
    case DDR_CORNER_SS:
        ddr_phy_env.true_mdl_360_taps = 158; /* Slow gates = more taps per T_CLK */
        ddr_phy_env.true_zq_pu = 54;         /* Weaker PMOS = more legs for 240R */
        ddr_phy_env.true_zq_pd = 59;
        break;
    case DDR_CORNER_SF:
        ddr_phy_env.true_mdl_360_taps = 112; /* Balanced NMOS/PMOS gate delay (~TT) */
        ddr_phy_env.true_zq_pu = 28;         /* Fast PMOS = fewer legs for 240R */
        ddr_phy_env.true_zq_pd = 59;         /* Slow NMOS = more legs for 240R */
        break;
    case DDR_CORNER_FS:
        ddr_phy_env.true_mdl_360_taps = 112; /* Balanced NMOS/PMOS gate delay (~TT) */
        ddr_phy_env.true_zq_pu = 54;         /* Slow PMOS = more legs for 240R */
        ddr_phy_env.true_zq_pd = 31;         /* Fast NMOS = fewer legs for 240R */
        break;
    case DDR_CORNER_TT:
    default:
        ddr_phy_env.true_mdl_360_taps = 112;
        ddr_phy_env.true_zq_pu = 40;
        ddr_phy_env.true_zq_pd = 43;
        break;
    }

    // Inject realistic PCB trace length mismatches across Byte Lane 0 (DQ0..DQ7)
    const int8_t default_skew[8] = {-2, 0, +3, -1, +4, +1, -3, +2};
    std::memcpy(ddr_phy_env.pcb_dq_skew_taps, default_skew, sizeof(default_skew));

    // Nominal eye dimensions around Vref code 32 (~67% VDDQ)
    ddr_phy_env.true_eye_center_vref = 32;
    ddr_phy_env.half_eye_width_taps = static_cast<uint8_t>(ddr_phy_env.true_mdl_360_taps / 8U);
    ddr_phy_env.half_eye_height_vref = 8;
}

void close_ddr4_phy()
{
    if (ddr_phy_env.ami) {
        if (ddr_phy_env.ami->top) {
            delete ddr_phy_env.ami->top;
            ddr_phy_env.ami->top = nullptr;
        }
        ddr_phy_env.ami->initialized = false;
        delete ddr_phy_env.ami;
        ddr_phy_env.ami = nullptr;
    }
}

uint64_t impair_ddr4_channel(uint64_t addr, uint64_t data)
{
    if (!ddr_phy_env.ami || !ddr_phy_env.ami->top || !ddr_phy_env.ami->top->is_active())
        return data;
    if (ddr_phy_env.true_mdl_360_taps == 0)
        return data;

    // Convert DDR4 sample tap (centered at 90 deg) and Vref (0..63) into 64x128 AMI space
    int32_t ideal_90deg = static_cast<int32_t>((ddr_phy_env.true_mdl_360_taps + 2U) / 4U);
    int32_t half_ui_taps = static_cast<int32_t>(ddr_phy_env.true_mdl_360_taps / 4U);
    if (half_ui_taps <= 0)
        half_ui_taps = 1;

    int32_t norm_tap = 32 + ((static_cast<int32_t>(ddr_phy_env.locked_dqs_tap) - ideal_90deg) * 32) / half_ui_taps;
    uint8_t clamped_tap = static_cast<uint8_t>(norm_tap < 0 ? 0 : (norm_tap > 63 ? 63 : norm_tap));
    uint8_t clamped_vref = static_cast<uint8_t>(ddr_phy_env.locked_vref > 63 ? 127 : ddr_phy_env.locked_vref * 2U);

    return ddr_phy_env.ami->top->impair_ddr_data(data, clamped_vref, clamped_tap, addr);
}

// Evaluate whether a single DQ bit passes at (vref, dqs_tap, pbd_offset)
static bool eval_channel_bit_pass(uint8_t bit, uint8_t vref, int32_t dqs_tap, uint8_t pbd_tap)
{
    int32_t ideal_90deg = static_cast<int32_t>((ddr_phy_env.true_mdl_360_taps + 2U) / 4U);
    int32_t bit_center = ideal_90deg + ddr_phy_env.pcb_dq_skew_taps[bit] - static_cast<int32_t>(pbd_tap);

    if (ddr_phy_env.ami && ddr_phy_env.ami->top && ddr_phy_env.ami->top->is_active()) {
        return ddr_phy_env.ami->top->check_bit_pass(
            vref, dqs_tap, bit_center, ddr_phy_env.true_mdl_360_taps
        );
    }

    int32_t dt = dqs_tap - bit_center;
    int32_t dv = static_cast<int32_t>(vref) - static_cast<int32_t>(ddr_phy_env.true_eye_center_vref);
    int64_t w2 = static_cast<int64_t>(ddr_phy_env.half_eye_width_taps) * ddr_phy_env.half_eye_width_taps;
    int64_t h2 = static_cast<int64_t>(ddr_phy_env.half_eye_height_vref) * ddr_phy_env.half_eye_height_vref;
    if (w2 == 0 || h2 == 0)
        return false;

    return ((static_cast<int64_t>(dt) * dt * h2) + (static_cast<int64_t>(dv) * dv * w2)) <= (w2 * h2);
}

int32_t start_ddr4_phy_training(ddr_phy_telemetry_t *out_telem)
{
    if (!out_telem)
        return -1;

    std::memset(out_telem, 0, sizeof(*out_telem));
    int ch = get_active_ddr4_channel();

    // Stage 1: Master Delay Line (MDL) 360-deg Tap Sweep
    uint32_t detected_mdl = 0;
    for (uint32_t tap = 1; tap < 256; tap++) {
        cdelay(1);
        if (tap >= ddr_phy_env.true_mdl_360_taps) {
            detected_mdl = tap;
            break;
        }
    }
    if (detected_mdl < 16 || detected_mdl > 240)
        return -2;

    // Stage 2: ZQ Calibration (7-bit SAR Binary Search against 240-ohm R_ZQ)
    uint8_t pu_code = 0, pd_code = 0;
    for (int bit = 6; bit >= 0; bit--) {
        uint8_t trial = pu_code | static_cast<uint8_t>(1U << bit);
        cdelay(2);
        if (trial <= ddr_phy_env.true_zq_pu)
            pu_code = trial;
    }
    for (int bit = 6; bit >= 0; bit--) {
        uint8_t trial = pd_code | static_cast<uint8_t>(1U << bit);
        cdelay(2);
        if (trial <= ddr_phy_env.true_zq_pd)
            pd_code = trial;
    }

    // Stage 3: Initial 90-Degree (Quarter-Cycle) DQS Shift
    uint32_t dqs_90deg = (detected_mdl + 2U) / 4U;

    // Stage 4: Per-Bit Deskew (PBD) across DQ0..DQ7
    uint8_t bit_centers[8] = {0};
    uint8_t latest_center = 0;
    for (uint8_t b = 0; b < 8; b++) {
        uint8_t left = 255, right = 0;
        for (uint8_t pbd = 0; pbd < 16; pbd++) {
            cdelay(1);
            if (eval_channel_bit_pass(b, ddr_phy_env.true_eye_center_vref, static_cast<int32_t>(dqs_90deg), pbd)) {
                if (left == 255)
                    left = pbd;
                right = pbd;
            }
        }
        if (left == 255) {
            // clang-format off
            LOG_DDR_ERROR("DDR4 channel %d Stage 4 PBD fail on bit=%u: corner %s mdl=%u dqs_90=%u skew=%d vref=%u ami_active=%d",
                ch, b, corner_name(ddr_phy_env.corner, true), detected_mdl, dqs_90deg, ddr_phy_env.pcb_dq_skew_taps[b],
                ddr_phy_env.true_eye_center_vref, (ddr_phy_env.ami && ddr_phy_env.ami->top) ? ddr_phy_env.ami->top->is_active() : 0);
            // clang-format on
            return -3;
        }

        bit_centers[b] = static_cast<uint8_t>((left + right) / 2U);
        if (bit_centers[b] > latest_center)
            latest_center = bit_centers[b];
    }

    uint8_t applied_pbd[8] = {0};
    for (uint8_t b = 0; b < 8; b++) {
        applied_pbd[b] = latest_center - bit_centers[b];
        out_telem->pbd_lane0_offsets[b] = applied_pbd[b];
    }

    // Stage 5: 2D Eye Training (Outer Loop = Vref DAC, Inner Loop = DQS Delay Tap)
    uint32_t best_width = 0;
    uint8_t  best_vref = ddr_phy_env.true_eye_center_vref;
    uint8_t  best_tap = static_cast<uint8_t>(dqs_90deg);
    uint32_t passing_rows = 0;

    for (uint8_t vref = 16; vref <= 48; vref += 2) {
        uint32_t run_w = 0, max_w = 0;
        int32_t  end_t = 0;

        int32_t t_min = static_cast<int32_t>(dqs_90deg) - 24;
        int32_t t_max = static_cast<int32_t>(dqs_90deg) + 24;
        if (t_min < 0)
            t_min = 0;

        for (int32_t tap = t_min; tap <= t_max; tap++) {
            cdelay(1);
            bool all_bits_pass = true;
            for (uint8_t b = 0; b < 8; b++) {
                if (!eval_channel_bit_pass(b, vref, tap, applied_pbd[b])) {
                    all_bits_pass = false;
                    break;
                }
            }
            if (all_bits_pass) {
                run_w++;
                if (run_w > max_w) {
                    max_w = run_w;
                    end_t = tap;
                }
            } else {
                run_w = 0;
            }
        }

        if (max_w > 0) {
            passing_rows++;
            if (max_w > best_width) {
                best_width = max_w;
                best_vref = vref;
                best_tap = static_cast<uint8_t>(end_t - static_cast<int32_t>(max_w / 2U));
            }
        }
    }

    if (best_width < 4)
        return -4;

    // Commit telemetry & VT tracking baseline
    out_telem->mdl_baseline_taps = detected_mdl;
    out_telem->dqs_90deg_taps = dqs_90deg;
    out_telem->zq_pu_code = pu_code;
    out_telem->zq_pd_code = pd_code;
    out_telem->optimal_vref_code = best_vref;
    out_telem->optimal_dqs_tap = best_tap;
    out_telem->eye_width_taps = static_cast<uint16_t>(best_width);
    out_telem->eye_height_steps = static_cast<uint16_t>(passing_rows);
    ddr_phy_env.last_vt_mdl_taps = detected_mdl;

    if (ddr_phy_env.ami && ddr_phy_env.ami->top && ddr_phy_env.ami->top->is_active()) {
        if (ch == EYE_DDR4_CH && ddr_phy_env.corner == EYE_DDR4_CORNER) {
            const char *corner_str = corner_name(ddr_phy_env.corner, false);
            // clang-format off
            std::string csv_path = std::string(STR(LOG_DIR)) + "/ddr4_ch" +
                                   std::to_string(ch) + "_" + corner_str + "_eye_heatmap.csv";
            // clang-format on
            setup_log_file(csv_path.c_str());
            ddr_phy_env.ami->top->export_eye_csv(csv_path);

            corner_str = corner_name(ddr_phy_env.corner, true);
            std::string title = "DDR4-3200 Ch" + std::to_string(ch) + " " + corner_str + " Write Eye (DFE Off)";
            ddr_phy_env.ami->top->dump_eye_ascii(stdout, title.c_str());
        }
    }

    ddr_phy_env.locked_vref = best_vref;
    ddr_phy_env.locked_dqs_tap = best_tap;
    return 0;
}

int32_t run_ddr4_phy_vt_tracking_tick(int32_t temp_delta_c)
{
    // Higher temperature slows gates -> fewer taps fit inside 1 T_CLK (~1 tap per 4C)
    int32_t live_mdl = static_cast<int32_t>(ddr_phy_env.true_mdl_360_taps) - (temp_delta_c / 4);
    if (live_mdl < 16)
        live_mdl = 16;

    int32_t drift = live_mdl - static_cast<int32_t>(ddr_phy_env.last_vt_mdl_taps);
    if (drift > -2 && drift < 2)
        return 0;

    if (ddr_phy_env.ami && ddr_phy_env.ami->top && ddr_phy_env.ami->top->is_active()) {
        int32_t base_temp = corner_base_temp(ddr_phy_env.corner);
        int16_t new_temp = static_cast<int16_t>(base_temp + temp_delta_c);
        if (ddr_phy_env.ami->cfg.temp_c != new_temp) {
            ddr_phy_env.ami->cfg.temp_c = new_temp;
            ddr_phy_env.ami->top->configure(ddr_phy_env.ami->cfg);
        }
    }

    ddr_phy_env.last_vt_mdl_taps = static_cast<uint32_t>(live_mdl);
    cdelay(4); /* Simulate DFI PHYUPD pause + shadow latch */
    return 1;  /* Updated */
}
