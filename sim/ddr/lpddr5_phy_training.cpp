#include <algorithm>
#include <functional>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ddr_sim.h"
#include "ddr_sim_lpddr5.h"
#include "log.h"
#include "log_marker.h"
#include "lpddr5_phy_training.h"

namespace ddr_sim {

namespace {

// LPDDR5 Mode Register Addresses (matches lpddr5_mr_pkg.sv)
constexpr uint8_t MR_ADDR_MR12 = 0x0C; // VREF(CA)
constexpr uint8_t MR_ADDR_MR13 = 0x0D; // CBT Mode / Thermal Offset
constexpr uint8_t MR_ADDR_MR14 = 0x0E; // VREF(DQ[7:0])
constexpr uint8_t MR_ADDR_MR15 = 0x0F; // VREF(DQ[15:8])
constexpr uint8_t MR_ADDR_MR16 = 0x10; // FSP-OP / FSP-WR / CBT
constexpr uint8_t MR_ADDR_MR18 = 0x12; // WCK2CK Leveling / WCK ON
constexpr uint8_t MR_ADDR_MR24 = 0x18; // DFE Quantity
constexpr uint8_t MR_ADDR_MR26 = 0x1A; // DCM Start/Stop & Status
constexpr uint8_t MR_ADDR_MR28 = 0x1C; //
constexpr uint8_t MR_ADDR_MR30 = 0x1E; // WCK DCA
constexpr uint8_t MR_ADDR_MR31 = 0x1F; // Lower-Byte DQ Cal Ctrl
constexpr uint8_t MR_ADDR_MR32 = 0x20; // Upper-Byte DQ Cal Ctrl
constexpr uint8_t MR_ADDR_MR33 = 0x21; // DQ Cal Pattern A
constexpr uint8_t MR_ADDR_MR34 = 0x22; // DQ Cal Pattern B
constexpr uint8_t MR_ADDR_MR35 = 0x23; // WCK2DQI Osc LSB
constexpr uint8_t MR_ADDR_MR36 = 0x24; // WCK2DQI Osc MSB
constexpr uint8_t MR_ADDR_MR37 = 0x25; // WCK2DQI Timer Runtime
constexpr uint8_t MR_ADDR_MR38 = 0x26; // WCK2DQO Osc LSB
constexpr uint8_t MR_ADDR_MR39 = 0x27; // WCK2DQO Osc MSB
constexpr uint8_t MR_ADDR_MR40 = 0x28; // WCK2DQO Timer Runtime

// MPC Opcodes (matches lpddr5_dram_model.sv)
constexpr uint8_t MPC_RD_DQ_CAL = 0x01;
constexpr uint8_t MPC_WCK2DQI_START = 0x04;
constexpr uint8_t MPC_WCK2DQI_STOP = 0x05;
constexpr uint8_t MPC_WCK2DQO_START = 0x06;
constexpr uint8_t MPC_WCK2DQO_STOP = 0x07;
constexpr uint8_t MPC_ZQCAL_START = 0x08;
constexpr uint8_t MPC_ZQCAL_LATCH = 0x09;

constexpr uint8_t NUM_TAPS = 64;
constexpr uint8_t VREF_STEPS = 128;

} // namespace

Lpddr5TrainingCtrl::Lpddr5TrainingCtrl(PhyPinOps ops)
    : ops_(std::move(ops))
{
    // Initialize per-bit deskew taps to midpoint (8)
    for (int b = 0; b < 16; ++b) {
        results_.rd_pbd_taps[b] = 8;
        results_.wr_pbd_taps[b] = 8;
    }
}

bool Lpddr5TrainingCtrl::RunTraining(TrainStageMask stage_mask)
{
    results_.completed_stages = 0;
    results_.failed_stages = 0;

    ops_.set_trn_done(false);
    ops_.set_dfi_init_start(true);
    ops_.tick(4);

    auto run_step = [&](uint32_t bit, auto fn, const char *name) -> bool {
        if ((stage_mask & bit) == 0)
            return true;
        LOG_DDR_INFO("Starting LPDDR5 PHY Training %s...", name);
        if (fn()) {
            results_.completed_stages |= bit;
            return true;
        }
        results_.failed_stages |= bit;
        LOG_DDR_ERROR("LPDDR5 PHY Training: %s failed!", name);
        return false;
    };

    bool ok = true;
    ok = ok && run_step(STAGE_ZQ_CAL, [&] { return Stage1_ZqCalibration(); }, "Stage 1: ZQ Calibration");
    ok = ok && run_step(STAGE_CBT, [&] { return Stage2_CommandBusTraining(); }, "Stage 2: Command Bus Training (CBT)");
    ok = ok && run_step(STAGE_WCK2CK, [&] { return Stage3_Wck2CkLeveling(); }, "Stage 3: WCK2CK Leveling");
    ok = ok && run_step(STAGE_READ_EYE, [&] { return Stage4_ReadTraining(); }, "Stage 4: Read Gate & 2D Read Eye");
    ok = ok && run_step(STAGE_WRITE_EYE, [&] { return Stage5_WriteTraining(); }, "Stage 5: Write Deskew & 2D Write Eye");
    ok = ok && run_step(STAGE_DCA_TRACKING, [&] { return Stage6_DcaAndOscInit(); }, "Stage 6: DCA & Periodic Osc Init");

    ops_.set_dfi_init_start(false);
    ops_.set_trn_done(ok);
    ops_.tick(4);

    return ok;
}

// Stage 1: ZQ Calibration (MPC Start -> tZQCAL -> MPC Latch)
bool Lpddr5TrainingCtrl::Stage1_ZqCalibration()
{
    ops_.mrw(MR_ADDR_MR28, 0x20); // Select Command-Based ZQ mode (MR28 OP[5]=1)

    ops_.mpc(MPC_ZQCAL_START);
    ops_.tick(16);
    ops_.mpc(MPC_ZQCAL_LATCH);
    ops_.tick(4);

    results_.zq_ok = ops_.get_zq_calibrated();
    if (results_.zq_ok) {
        // Restore JEDEC default MR28: Background mode (OP[5]=0), 64ms interval (OP[3:2]=01B)
        ops_.mrw(MR_ADDR_MR28, 0x04);
    }
    LOG_DDR_INFO("ZQ Calibrated = %s", results_.zq_ok ? "PASS" : "FAIL");
    return results_.zq_ok;
}

// Stage 2: Command Bus Training (2D Sweep: CA Delay Tap x MR12 VREF(CA))
bool Lpddr5TrainingCtrl::Stage2_CommandBusTraining()
{
    uint8_t pass_grid[128][64] = {};

    // Enter CBT mode via MR16.cbt[5:4] = 2'b01 and MR13.cbt_mode[6] = 1'b1
    ops_.mrw(MR_ADDR_MR13, 0x40);
    ops_.mrw(MR_ADDR_MR16, 0x10);

    for (uint8_t vref = 16; vref < 112; vref += 2) {
        ops_.mrw(MR_ADDR_MR12, vref & 0x7F);
        for (uint8_t tap = 0; tap < NUM_TAPS; ++tap) {
            ops_.set_ca_tap(tap);
            uint16_t fb1 = ops_.cbt_pulse(0x55);
            uint16_t fb2 = ops_.cbt_pulse(0x2A);
            bool     pass = ((fb1 & 0x7F) == 0x55) && ((fb2 & 0x7F) == 0x2A);
            pass_grid[vref][tap] = pass ? 1 : 0;
            pass_grid[vref + 1][tap] = pass ? 1 : 0;
        }
    }

    // Exit CBT mode
    ops_.mrw(MR_ADDR_MR16, 0x00);
    ops_.mrw(MR_ADDR_MR13, 0x00);

    results_.ca_eye = Analyze2DEye(pass_grid, 16, 111, 0, NUM_TAPS - 1);
    if (results_.ca_eye.passed) {
        ops_.set_ca_tap(results_.ca_eye.center_tap);
        ops_.mrw(MR_ADDR_MR12, results_.ca_eye.center_vref & 0x7F);
    }
    // clang-format off
    LOG_DDR_INFO("Command Bus Training %s CA 2D Eye: center=(tap=%u, vref=%u) width=%u height=%u",
        results_.ca_eye.passed ? "PASS" : "FAIL", results_.ca_eye.center_tap,
        results_.ca_eye.center_vref, results_.ca_eye.eye_width, results_.ca_eye.eye_height);
    // clang-format on
    return results_.ca_eye.passed;
}

// Stage 3: WCK2CK Leveling (Sweep WCK Tap to find 0 -> 1 Transition)
bool Lpddr5TrainingCtrl::Stage3_Wck2CkLeveling()
{
    // Enable WCK_ON (bit 4) + WCK2CK_LEVELING (bit 6) in MR18
    ops_.mrw(MR_ADDR_MR18, 0x50);

    int      transition_tap = -1;
    uint16_t prev_dq = 0xFFFF;

    for (uint8_t tap = 0; tap < NUM_TAPS; ++tap) {
        ops_.set_wck_tap(tap);
        ops_.tick(2);
        uint16_t dq = ops_.get_phy_rd_data();
        if (prev_dq == 0x0000 && dq == 0xFFFF) {
            transition_tap = tap;
            break;
        }
        prev_dq = dq;
    }

    // Disable WCK2CK leveling, keep WCK_ON enabled
    ops_.mrw(MR_ADDR_MR18, 0x10);

    if (transition_tap >= 0) {
        results_.wck2ck_ok = true;
        results_.wck_center_tap = static_cast<uint8_t>(transition_tap);
        ops_.set_wck_tap(results_.wck_center_tap);
    }

    // clang-format off
    LOG_DDR_INFO("WCK2CK Leveling Training %s: (locked tap=%u)",
        results_.wck2ck_ok ? "PASS" : "FAIL", results_.wck_center_tap);
    // clang-format on
    return results_.wck2ck_ok;
}

// Stage 4: Read Training (RDQS Gate -> Per-Bit Deskew -> 2D Read Eye)
bool Lpddr5TrainingCtrl::Stage4_ReadTraining()
{
    // Program deterministic Read DQ Calibration patterns
    ops_.mrw(MR_ADDR_MR31, 0x00);
    ops_.mrw(MR_ADDR_MR32, 0x00);
    ops_.mrw(MR_ADDR_MR33, 0x55);
    ops_.mrw(MR_ADDR_MR34, 0xAA);

    // 4A. Sweep RDQS Gate Enable Tap
    ops_.set_rdqs_rx_tap(32);
    ops_.set_host_rx_vref(64);

    int first_gate = -1, last_gate = -1;
    for (uint8_t gtap = 0; gtap < NUM_TAPS; ++gtap) {
        ops_.set_rdqs_gate_tap(gtap);
        ops_.mpc(MPC_RD_DQ_CAL);
        ops_.tick(2);
        uint16_t sample = ops_.get_phy_rd_data();
        if (sample != 0xDEAD) {
            if (first_gate < 0)
                first_gate = gtap;
            last_gate = gtap;
        }
        ops_.tick(16); // Drain remaining burst beats
    }

    if (first_gate < 0) {
        LOG_DDR_ERROR("RDQS Gate sweep found no valid window!");
        return false;
    }
    results_.rd_gate_ok = true;
    results_.rdqs_gate_tap = static_cast<uint8_t>((first_gate + last_gate) / 2);
    ops_.set_rdqs_gate_tap(results_.rdqs_gate_tap);

    // 4B. Per-Bit Read Deskew (center each DQ[0:15] bit across RX taps)
    for (uint8_t b = 0; b < 16; ++b) {
        int b_first = -1, b_last = -1;
        for (uint8_t rtap = 8; rtap < 56; ++rtap) {
            ops_.set_rdqs_rx_tap(rtap);
            ops_.mpc(MPC_RD_DQ_CAL);
            ops_.tick(2);
            uint16_t beat0 = ops_.get_phy_rd_data(); // MR33[0] = 1 -> expected 0xFFFF
            ops_.tick(16);
            if ((beat0 >> b) & 1u) {
                if (b_first < 0)
                    b_first = rtap;
                b_last = rtap;
            }
        }
        if (b_first >= 0) {
            int bit_center = (b_first + b_last) / 2;
            int pbd = std::clamp(8 + (bit_center - 32), 0, 15);
            results_.rd_pbd_taps[b] = static_cast<uint8_t>(pbd);
            ops_.set_rx_pbd(b, results_.rd_pbd_taps[b]);
        }
    }

    // 4C. 2D Read Eye Sweep (RDQS RX Tap x Host Receiver VREF)
    uint8_t pass_grid[128][64] = {};
    for (uint8_t vref = 16; vref < 112; vref += 2) {
        ops_.set_host_rx_vref(vref);
        for (uint8_t rtap = 0; rtap < NUM_TAPS; ++rtap) {
            ops_.set_rdqs_rx_tap(rtap);
            ops_.mpc(MPC_RD_DQ_CAL);
            ops_.tick(2);
            uint16_t beat0 = ops_.get_phy_rd_data();
            ops_.tick(16);
            bool pass = (beat0 == 0xFFFF);
            pass_grid[vref][rtap] = pass ? 1 : 0;
            pass_grid[vref + 1][rtap] = pass ? 1 : 0;
        }
    }

    results_.rd_eye = Analyze2DEye(pass_grid, 16, 111, 0, NUM_TAPS - 1);
    if (results_.rd_eye.passed) {
        ops_.set_rdqs_rx_tap(results_.rd_eye.center_tap);
        ops_.set_host_rx_vref(results_.rd_eye.center_vref);
    }

    // clang-format off
    LOG_DDR_INFO("Read Training %s RD Gate tap=%u | RD 2D Eye: center=(tap=%u, vref=%u) width=%u height=%u", results_.rd_eye.passed ? "PASS" : "FAIL",
        results_.rdqs_gate_tap, results_.rd_eye.center_tap, results_.rd_eye.center_vref, results_.rd_eye.eye_width, results_.rd_eye.eye_height);
    // clang-format off
    return results_.rd_eye.passed;
}

// Stage 5: Write Training (Per-Bit TX Deskew + 2D Write Eye via WR/RD FIFO)
bool Lpddr5TrainingCtrl::Stage5_WriteTraining()
{
    // Enable DFE on DRAM (MR24: dfes=1, dfequ=2, dfeql=2 -> 0xA2)
    ops_.mrw(MR_ADDR_MR24, 0xA2);
    ops_.mrw(MR_ADDR_MR14, 64);
    ops_.mrw(MR_ADDR_MR15, 64);

    // 5A. Per-Bit Write Deskew using WR_FIFO / RD_FIFO
    for (uint8_t b = 0; b < 16; ++b) {
        int b_first = -1, b_last = -1;
        for (uint8_t wtap = 8; wtap < 56; ++wtap) {
            ops_.set_dq_tx_tap(wtap);
            ops_.wr_fifo(0xA55A, 0x0);
            bool     valid = false;
            uint16_t rd = ops_.rd_fifo(&valid);
            if (valid && (((rd ^ 0xA55A) >> b) & 1u) == 0) {
                if (b_first < 0)
                    b_first = wtap;
                b_last = wtap;
            }
        }
        if (b_first >= 0) {
            int bit_center = (b_first + b_last) / 2;
            int pbd = std::clamp(8 - (bit_center - 32), 0, 15);
            results_.wr_pbd_taps[b] = static_cast<uint8_t>(pbd);
            ops_.set_tx_pbd(b, results_.wr_pbd_taps[b]);
        }
    }

    // 5B. 2D Write Eye Sweep (PHY DQ TX Tap x DRAM MR14/MR15 VREF(DQ))
    uint8_t pass_b0[128][64] = {};
    uint8_t pass_b1[128][64] = {};

    for (uint8_t vref = 16; vref < 112; vref += 2) {
        ops_.mrw(MR_ADDR_MR14, vref & 0x7F);
        ops_.mrw(MR_ADDR_MR15, vref & 0x7F);
        for (uint8_t wtap = 0; wtap < NUM_TAPS; ++wtap) {
            ops_.set_dq_tx_tap(wtap);
            ops_.wr_fifo(0x5AA5, 0x1);
            bool     valid = false;
            uint16_t rd = ops_.rd_fifo(&valid);
            bool     ok0 = valid && ((rd & 0x00FF) == 0x00A5);
            bool     ok1 = valid && ((rd & 0xFF00) == 0x5A00);
            pass_b0[vref][wtap] = ok0 ? 1 : 0;
            pass_b0[vref + 1][wtap] = ok0 ? 1 : 0;
            pass_b1[vref][wtap] = ok1 ? 1 : 0;
            pass_b1[vref + 1][wtap] = ok1 ? 1 : 0;
        }
    }

    results_.wr_eye_byte0 = Analyze2DEye(pass_b0, 16, 111, 0, NUM_TAPS - 1);
    results_.wr_eye_byte1 = Analyze2DEye(pass_b1, 16, 111, 0, NUM_TAPS - 1);

    if (results_.wr_eye_byte0.passed && results_.wr_eye_byte1.passed) {
        uint8_t avg_tap = static_cast<uint8_t>(
            (results_.wr_eye_byte0.center_tap + results_.wr_eye_byte1.center_tap) / 2
        );
        ops_.set_dq_tx_tap(avg_tap);
        ops_.mrw(MR_ADDR_MR14, results_.wr_eye_byte0.center_vref & 0x7F);
        ops_.mrw(MR_ADDR_MR15, results_.wr_eye_byte1.center_vref & 0x7F);
    }

    bool ok = results_.wr_eye_byte0.passed && results_.wr_eye_byte1.passed;
    // clang-format off
    LOG_DDR_INFO("Write Training %s 2D Eye B0: center=(tap=%u, vref=%u) w=%u h=%u | B1: center=(tap=%u, vref=%u) w=%u h=%u", ok ? "PASS" : "FAIL",
         results_.wr_eye_byte0.center_tap, results_.wr_eye_byte0.center_vref, results_.wr_eye_byte0.eye_width, results_.wr_eye_byte0.eye_height,
         results_.wr_eye_byte1.center_tap, results_.wr_eye_byte1.center_vref, results_.wr_eye_byte1.eye_width, results_.wr_eye_byte1.eye_height);
    // clang-format off
    return ok;
}

// Stage 6: Duty Cycle Adjuster (DCA) & Interval Oscillator Baseline Capture
bool Lpddr5TrainingCtrl::Stage6_DcaAndOscInit()
{
    // Start Duty Cycle Monitor (MR26[0] = 1)
    ops_.mrw(MR_ADDR_MR26, 0x01);

    uint8_t dca_l = 8;
    uint8_t dca_u = 8;
    for (int iter = 0; iter < 8; ++iter) {
        ops_.mrw(MR_ADDR_MR30, static_cast<uint8_t>((dca_u << 4) | (dca_l & 0x0F)));
        ops_.tick(2);
        uint8_t mr26_val = ops_.mrr(MR_ADDR_MR26);
        uint8_t dcml = (mr26_val >> 2) & 0x03;
        uint8_t dcmu = (mr26_val >> 4) & 0x03;

        if (dcml == 0x01 && dca_l < 15)
            ++dca_l;
        else if (dcml == 0x02 && dca_l > 0)
            --dca_l;

        if (dcmu == 0x01 && dca_u < 15)
            ++dca_u;
        else if (dcmu == 0x02 && dca_u > 0)
            --dca_u;

        if (dcml == 0x03 && dcmu == 0x03)
            break;
    }
    ops_.mrw(MR_ADDR_MR26, 0x00); // Stop DCM
    results_.dca_code_l = dca_l;
    results_.dca_code_u = dca_u;

    // Program Interval Oscillator Timer Runtimes (MR37, MR40) and capture baseline
    ops_.mrw(MR_ADDR_MR37, 0x10);
    ops_.mrw(MR_ADDR_MR40, 0x10);

    ops_.mpc(MPC_WCK2DQI_START);
    ops_.tick(16);
    ops_.mpc(MPC_WCK2DQI_STOP);

    ops_.mpc(MPC_WCK2DQO_START);
    ops_.tick(16);
    ops_.mpc(MPC_WCK2DQO_STOP);

    results_.base_wck2dqi_cnt =
        (static_cast<uint16_t>(ops_.mrr(MR_ADDR_MR36)) << 8) | ops_.mrr(MR_ADDR_MR35);
    results_.base_wck2dqo_cnt =
        (static_cast<uint16_t>(ops_.mrr(MR_ADDR_MR39)) << 8) | ops_.mrr(MR_ADDR_MR38);

    bool ok = (results_.base_wck2dqi_cnt > 0) && (results_.base_wck2dqo_cnt > 0);
    // clang-format off
    LOG_DDR_INFO("DCA & OSC Training %s DCA=(L:%u, U:%u) | Baseline Osc WCK2DQI=%u, WCK2DQO=%u",
        ok ? "PASS" : "FAIL", dca_l, dca_u, results_.base_wck2dqi_cnt, results_.base_wck2dqo_cnt);
    // clang-format on
    return ok;
}

// Runtime Periodic VT Drift Compensation (via WCK2DQI / WCK2DQO Oscillators)
void Lpddr5TrainingCtrl::RunPeriodicTracking()
{
    ops_.mpc(MPC_WCK2DQI_START);
    ops_.tick(16);
    ops_.mpc(MPC_WCK2DQI_STOP);

    ops_.mpc(MPC_WCK2DQO_START);
    ops_.tick(16);
    ops_.mpc(MPC_WCK2DQO_STOP);

    uint16_t cur_dqi =
        (static_cast<uint16_t>(ops_.mrr(MR_ADDR_MR36)) << 8) | ops_.mrr(MR_ADDR_MR35);
    uint16_t cur_dqo =
        (static_cast<uint16_t>(ops_.mrr(MR_ADDR_MR39)) << 8) | ops_.mrr(MR_ADDR_MR38);

    // Convert oscillator count delta into tap adjustment
    int32_t dqi_delta = static_cast<int32_t>(results_.base_wck2dqi_cnt) - cur_dqi;
    int32_t dqo_delta = static_cast<int32_t>(results_.base_wck2dqo_cnt) - cur_dqo;

    results_.track_wr_offset = static_cast<int8_t>(std::clamp(dqi_delta / 32, -8, 8));
    results_.track_rd_offset = static_cast<int8_t>(std::clamp(dqo_delta / 32, -8, 8));

    uint8_t base_wr = static_cast<uint8_t>(
        (results_.wr_eye_byte0.center_tap + results_.wr_eye_byte1.center_tap) / 2
    );
    uint8_t adj_wr = static_cast<uint8_t>(
        std::clamp<int>(base_wr + results_.track_wr_offset, 0, NUM_TAPS - 1)
    );
    uint8_t adj_rd = static_cast<uint8_t>(
        std::clamp<int>(results_.rd_eye.center_tap - results_.track_rd_offset, 0, NUM_TAPS - 1)
    );

    ops_.set_dq_tx_tap(adj_wr);
    ops_.set_rdqs_rx_tap(adj_rd);
}

// 2D Eye Analysis: Selects VREF row with widest horizontal opening, then centers
Eye2DResult Lpddr5TrainingCtrl::Analyze2DEye(const uint8_t pass_grid[128][64], uint8_t vref_min, uint8_t vref_max, uint8_t tap_min, uint8_t tap_max)
{
    Eye2DResult res{};
    uint8_t     best_width = 0;
    uint8_t     best_vref = (vref_min + vref_max) / 2;
    uint8_t     best_tap = (tap_min + tap_max) / 2;

    for (uint8_t v = vref_min; v <= vref_max; ++v) {
        uint8_t cur_run = 0;
        uint8_t max_run = 0;
        uint8_t run_end = 0;

        for (uint8_t t = tap_min; t <= tap_max; ++t) {
            if (pass_grid[v][t]) {
                ++cur_run;
                if (cur_run > max_run) {
                    max_run = cur_run;
                    run_end = t;
                }
            } else {
                cur_run = 0;
            }
        }

        if (max_run > best_width) {
            best_width = max_run;
            best_vref = v;
            best_tap = static_cast<uint8_t>(run_end - (max_run / 2));
        }
    }

    // Measure vertical height along the chosen optimal tap column
    uint8_t height = 0;
    for (uint8_t v = vref_min; v <= vref_max; ++v) {
        if (pass_grid[v][best_tap])
            ++height;
    }

    res.passed = (best_width >= 6) && (height >= 8);
    res.center_tap = best_tap;
    res.center_vref = best_vref;
    res.eye_width = best_width;
    res.eye_height = height;
    return res;
}

void Lpddr5TrainingCtrl::WriteFifo(uint32_t wr_word)
{
    uint16_t dq = static_cast<uint16_t>(wr_word & 0xFFFFU);
    uint8_t  dmi = static_cast<uint8_t>((wr_word >> 16) & 0x03U);

    if (ops_.ctrl_wr_fifo) {
        ops_.ctrl_wr_fifo(dq, dmi);
    } else if (ops_.wr_fifo) {
        ops_.wr_fifo(dq, dmi);
    }
}

uint32_t Lpddr5TrainingCtrl::ReadFifo()
{
    uint8_t  dmi = 0U;
    bool     valid = false;
    uint16_t dq = 0U;

    if (ops_.ctrl_rd_fifo) {
        dq = ops_.ctrl_rd_fifo(&dmi, &valid);
    } else if (ops_.rd_fifo) {
        dq = ops_.rd_fifo(&valid);
    }

    uint32_t rd_word = static_cast<uint32_t>(dq);
    rd_word |= (static_cast<uint32_t>(dmi & 0x03U) << 16);
    if (valid) {
        rd_word |= (1U << 31);
    }
    return rd_word;
}

} // namespace ddr_sim
