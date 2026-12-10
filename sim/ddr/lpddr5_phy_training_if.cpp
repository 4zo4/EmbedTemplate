#include <cstdint>
#include <cstdlib>
#include <string>

#include "verilated.h"             // Core Verilator definitions
#include "verilated_vcd_c.h"       // For .vcd waveform generation
#include "Vlpddr5_phy.h"           // Top-level class for lpddr5_phy.sv
#include "Vlpddr5_phy___024root.h" // Access to root scope (required for public signals)

#define DDR_SIM_HOST
#include "ddr_sim.h"
#include "ddr_sim_lpddr5.h"
#include "ddr_phy_training_if.h"
#include "log.h"
#include "log_marker.h"
#include "lpddr5_phy_training.h"
#include "utils.h"

extern "C" {
#include "generated/csr.h"
#include "generated/sdram_phy.h"
}

#define DDR_TEMP_MIN_C (-50)
#define DDR_TEMP_MAX_C (215)
#define DDR_VOLT_MIN_MV (-50)
#define DDR_VOLT_MAX_MV (50)
#define DDR_DCD_MIN (-15)
#define DDR_DCD_MAX (15)

std::string get_vcd_path(const char *waveform_name = STR(WAVEFORM_NAME));

static Vlpddr5_phy   *top = nullptr; // Pointer to the top-level Verilator (Vlpddr5_phy) simulation module
static VerilatedVcdC *tfp = nullptr;
static vluint64_t     sim_time = 0;

static inline void topEval()
{
    top->eval();
#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    if (tfp)
        tfp->dump(sim_time);
#endif
    sim_time += 5;
}

static void simStepCycles(uint32_t cycles)
{
    for (uint32_t i = 0; i < cycles; i++) {
        top->clk = 0;
        topEval();
        top->clk = 1;
        topEval();
    }
}

static inline int16_t clamp_i16(int32_t val, int32_t lo, int32_t hi)
{
    return static_cast<int16_t>(std::clamp<int32_t>(val, lo, hi));
}

static inline void setNibble64(QData &reg, uint8_t idx, uint8_t val)
{
    uint32_t shift = (idx & 0xFU) * 4U;
    reg = (reg & ~(0xFULL << shift)) | (static_cast<QData>(val & 0xFU) << shift);
}

void init_lpddr5_top()
{
    top = new Vlpddr5_phy;
#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    Verilated::traceEverOn(true);
    tfp = new VerilatedVcdC;
    top->trace(tfp, 99);
    std::string vcd_path = get_vcd_path(STR(PHY_WAVEFORM_NAME));
    tfp->open(vcd_path.c_str());
    top->sim_trace = 1;
#else
    top->sim_trace = 0;
#endif
    top->rst_n = 0;
    top->clk = 0;
    top->dfi_init_start = 0;
    top->trn_done = 0;
    top->ctrl_wr_valid = 0;
    top->ctrl_rd_valid = 0;
    top->trn_mrw_valid = 0;
    top->trn_mrr_valid = 0;
    top->trn_mpc_valid = 0;
    top->trn_wr_fifo_valid = 0;
    top->trn_rd_fifo_valid = 0;
    top->trn_cbt_ca_valid = 0;

    // Default midpoint taps & mild board skew
    top->phy_ca_tap = 32;
    top->phy_wck_tap = 32;
    top->phy_dq_tx_tap = 32;
    top->phy_rdqs_gate_tap = 32;
    top->phy_rdqs_rx_tap = 32;
    top->phy_host_rx_vref = 64;
    for (uint8_t b = 0; b < 16; ++b) {
        setNibble64(top->phy_dq_tx_pbd, b, 8U);
        setNibble64(top->phy_dq_rx_pbd, b, 8U);
        setNibble64(top->chan_wr_skew, b, static_cast<uint8_t>(6U + (b % 5U)));
        setNibble64(top->chan_rd_skew, b, static_cast<uint8_t>(6U + ((b * 3U) % 5U)));
    }

    simStepCycles(8);
    top->rst_n = 1;
    simStepCycles(4);
}

static constexpr uint32_t LPDDR5_DIRTY_TEMP_MASK = BIT(offsetof(DdrMboxLpddr5, config) >> 2);
static constexpr uint32_t LPDDR5_DIRTY_VOLT_MASK = BIT(offsetof(DdrMboxLpddr5, volt_delta_mv) >> 2);
static constexpr uint32_t LPDDR5_DIRTY_DCD_MASK = BIT(offsetof(DdrMboxLpddr5, injected_dcd) >> 2);
static constexpr uint32_t LPDDR5_PVT_DIRTY_MASK = LPDDR5_DIRTY_TEMP_MASK | LPDDR5_DIRTY_VOLT_MASK | LPDDR5_DIRTY_DCD_MASK;

int lpddr5_post_training(DdrMboxLpddr5 &mbox, ddr_sim::Lpddr5TrainingCtrl &pmu, Vlpddr5_phy *top, uint32_t event_notify)
{
    if (event_notify & EVT_DDR_CTRL_UPDATE) {
        if (mbox.ctrl == DDR_CTRL_FIFO_WRITE_TRIG) {
            pmu.WriteFifo(mbox.fifo_wr_data);
            mbox.ctrl = 0U;
            LOG_DDR_INFO("DFI/FIFO write (0x%08x)", mbox.fifo_wr_data);
            return 0;
        }
        if (mbox.ctrl == DDR_CTRL_FIFO_READ_TRIG) {
            mbox.fifo_rd_data = pmu.ReadFifo();
            mbox.ctrl = 0U;
            LOG_DDR_INFO("DFI/FIFO read (0x%08x)", mbox.fifo_rd_data);
            return 0;
        }
    }

    const bool pvt_commit =
        ((event_notify & EVT_DDR_CFG_UPDATE) && mbox.auto_vt_track) ||
        ((event_notify & EVT_DDR_CTRL_UPDATE) && (mbox.ctrl & DDR_CTRL_RUN_PERIODIC_TRACK));

    if (pvt_commit) {
        const uint32_t pvt_dirty = mbox.dirty_bm & LPDDR5_PVT_DIRTY_MASK;
        if (pvt_dirty & LPDDR5_DIRTY_TEMP_MASK) {
            const uint8_t corner = DDR_GET_PROCESS_CORNER(mbox.config);
            const int16_t temp_c = DDR_GET_TEMP(mbox.config);
            top->temp_c = clamp_i16(temp_c, DDR_TEMP_MIN_C, DDR_TEMP_MAX_C);
            const int8_t corner_volt = (corner == DDR_PROCESS_CORNER_FF) ? -10 :
                (corner == DDR_PROCESS_CORNER_SS)                        ? 10 :
                                                                           0;
            top->volt_delta_mv = static_cast<int8_t>(std::clamp<int32_t>(
                mbox.volt_delta_mv + corner_volt, -50, 50
            ));
        }

        if (pvt_dirty & LPDDR5_DIRTY_VOLT_MASK) {
            const uint8_t corner = DDR_GET_PROCESS_CORNER(mbox.config);
            const int8_t  corner_volt = (corner == DDR_PROCESS_CORNER_FF) ? -10 :
                 (corner == DDR_PROCESS_CORNER_SS)                        ? 10 :
                                                                            0;
            top->volt_delta_mv = static_cast<int8_t>(std::clamp<int32_t>(
                mbox.volt_delta_mv + corner_volt, -50, 50
            ));
        }

        if (pvt_dirty & LPDDR5_DIRTY_DCD_MASK) {
            top->injected_dcd = static_cast<int8_t>(std::clamp<int32_t>(
                mbox.injected_dcd, -15, 15
            ));
        }

        if (mbox.ctrl & DDR_CTRL_RUN_PERIODIC_TRACK)
            mbox.ctrl &= ~DDR_CTRL_RUN_PERIODIC_TRACK;

        pmu.RunPeriodicTracking();
        const auto &r = pmu.results();
        mbox.cur_wck2dqi_cnt = static_cast<uint16_t>(top->dbg_wck2dqi_cnt);
        mbox.cur_wck2dqo_cnt = static_cast<uint16_t>(top->dbg_wck2dqo_cnt);
        mbox.track_wr_offset = r.track_wr_offset;
        mbox.track_rd_offset = r.track_rd_offset;
        // clang-format off
        LOG_DDR_INFO("PVT update dirty=0x%02x (temp=%d°C volt=%dmV, dcd=%d)", pvt_dirty,
                     static_cast<int16_t>(top->temp_c),
                     static_cast<int8_t>(top->volt_delta_mv),
                     static_cast<int8_t>(top->injected_dcd));
        // clang-format on
        return 0;
    }

    return -1;
}

int lpddr5_training(DdrMboxLpddr5 &mbox, ddr_sim::Lpddr5TrainingCtrl &pmu, Vlpddr5_phy *top, uint32_t event_notify)
{
    int16_t temp_c = DDR_GET_TEMP(mbox.config);
    uint8_t corner = DDR_GET_PROCESS_CORNER(mbox.config);

    // Apply corner & thermal offsets before running training sweeps
    int8_t corner_volt = (corner == DDR_PROCESS_CORNER_FF) ? -10 :
        (corner == DDR_PROCESS_CORNER_SS)                  ? 10 :
                                                             0;
    top->temp_c = temp_c;
    top->volt_delta_mv = static_cast<int8_t>(std::clamp<int32_t>(
        mbox.volt_delta_mv + corner_volt, -50, 50
    ));
    top->injected_dcd = static_cast<int8_t>(std::clamp<int32_t>(
        mbox.injected_dcd, -15, 15
    ));

    uint32_t mask = (mbox.stage_mask != 0U) ? mbox.stage_mask : DDR_STAGE_ALL;
    LOG_DDR_INFO("Running LPDDR5 6-stage PHY training (corner=0x%02x, temp=%d°C, mask=0x%02x)...", corner, temp_c, mask);

    bool        ok = pmu.RunTraining(mask);
    const auto &r = pmu.results();

    mbox.completed_stages = r.completed_stages;
    mbox.failed_stages = r.failed_stages;

    auto copy_eye = [](ddr_eye_2d_info_t &dst, const ddr_sim::Eye2DResult &src) {
        dst.passed = src.passed ? 1 : 0;
        dst.center_tap = src.center_tap;
        dst.center_vref = src.center_vref;
        dst.eye_width = src.eye_width;
        dst.eye_height = src.eye_height;
    };

    copy_eye(mbox.ca_eye, r.ca_eye);
    copy_eye(mbox.rd_eye, r.rd_eye);
    copy_eye(mbox.wr_eye_byte0, r.wr_eye_byte0);
    copy_eye(mbox.wr_eye_byte1, r.wr_eye_byte1);

    mbox.wck_center_tap = r.wck_center_tap;
    mbox.rdqs_gate_tap = r.rdqs_gate_tap;
    mbox.dca_code_l = r.dca_code_l;
    mbox.dca_code_u = r.dca_code_u;
    mbox.base_wck2dqi_cnt = r.base_wck2dqi_cnt;
    mbox.base_wck2dqo_cnt = r.base_wck2dqo_cnt;
    mbox.cur_wck2dqi_cnt = static_cast<uint16_t>(top->dbg_wck2dqi_cnt);
    mbox.cur_wck2dqo_cnt = static_cast<uint16_t>(top->dbg_wck2dqo_cnt);
    mbox.track_wr_offset = r.track_wr_offset;
    mbox.track_rd_offset = r.track_rd_offset;

    for (int b = 0; b < 16; ++b) {
        mbox.rd_pbd_taps[b] = r.rd_pbd_taps[b];
        mbox.wr_pbd_taps[b] = r.wr_pbd_taps[b];
    }

    // Post-training DFI Mux handover & LiteDRAM controller ready
    if (ok && top->dfi_init_complete) {
        ddrctrl_init_done_write(1);
        simStepCycles(10);

        uint32_t status = DDR_STATUS_TRAIN_DONE;
        if (top->zq_calibrated)
            status |= DDR_STATUS_ZQ_CALIBRATED;
        if (top->rdqs_gate_locked)
            status |= DDR_STATUS_RDQS_GATE_LOCKED;
        mbox.status = status;

        // clang-format off
        LOG_DDR_INFO("LPDDR5 Training PASS: CA=%ux%u RD=%ux%u WR0=%ux%u WR1=%ux%u WCK=%u",
                    r.ca_eye.eye_width, r.ca_eye.eye_height, r.rd_eye.eye_width, r.rd_eye.eye_height,
                    r.wr_eye_byte0.eye_width, r.wr_eye_byte0.eye_height, r.wr_eye_byte1.eye_width,
                    r.wr_eye_byte1.eye_height, r.wck_center_tap);
        // clang-format on
        return 0;
    } else {
        mbox.status = DDR_STATUS_TRAIN_ERR;
        LOG_DDR_ERROR("LPDDR5 Training FAIL: failed_stages=0x%08x, dfi_init_complete=%d", r.failed_stages, (int)top->dfi_init_complete);
        return -1;
    }
}

int lpddr5_ops(DdrMboxLpddr5 &mbox, ddr_sim::Lpddr5TrainingCtrl &pmu, Vlpddr5_phy *top, uint32_t event_notify)
{
    LOG_DDR_DEBUG("%s: event=0x%08x dirty=0x%08x", __func__, event_notify, mbox.dirty_bm);
    if (event_notify & EVT_DDR_START_TRAIN) {
        return lpddr5_training(mbox, pmu, top, event_notify);
    }
    if (mbox.status & DDR_STATUS_TRAIN_DONE) {
        return lpddr5_post_training(mbox, pmu, top, event_notify);
    }
    return 0;
}

namespace {

ddr_sim::PhyPinOps init_lpddr5_PinOps(Vlpddr5_phy *dut)
{
    ddr_sim::PhyPinOps ops{};

    ops.tick = [](uint32_t n) { simStepCycles(n); };

    ops.mrw = [dut](uint8_t addr, uint8_t val) {
        dut->trn_mrw_addr = addr & 0x7FU;
        dut->trn_mrw_data = val;
        dut->trn_mrw_valid = 1;
        simStepCycles(1);
        dut->trn_mrw_valid = 0;
        simStepCycles(1);
    };

    ops.mrr = [dut](uint8_t addr) -> uint8_t {
        dut->trn_mrr_addr = addr & 0x7FU;
        dut->trn_mrr_valid = 1;
        simStepCycles(1);
        dut->trn_mrr_valid = 0;
        for (int wait = 0; wait < 4; ++wait) {
            if (dut->phy_mrr_data_valid) {
                return static_cast<uint8_t>(dut->phy_mrr_data);
            }
            simStepCycles(1);
        }
        return static_cast<uint8_t>(dut->phy_mrr_data);
    };

    ops.mpc = [dut](uint8_t op) {
        dut->trn_mpc_op = op;
        dut->trn_mpc_valid = 1;
        simStepCycles(1);
        dut->trn_mpc_valid = 0;
    };

    ops.wr_fifo = [dut](uint16_t dq, uint8_t dmi) {
        dut->trn_wr_fifo_data = dq;
        dut->trn_wr_fifo_dmi = dmi & 0x3U;
        dut->trn_wr_fifo_valid = 1;
        simStepCycles(1);
        dut->trn_wr_fifo_valid = 0;
        simStepCycles(1);
    };

    ops.rd_fifo = [dut](bool *valid) -> uint16_t {
        dut->trn_rd_fifo_valid = 1;
        simStepCycles(1);
        dut->trn_rd_fifo_valid = 0;
        simStepCycles(1);
        if (valid) {
            *valid = (dut->phy_rd_data_valid != 0);
        }
        return static_cast<uint16_t>(dut->phy_rd_data);
    };

    ops.cbt_pulse = [dut](uint8_t ca_pat) -> uint16_t {
        dut->trn_cbt_ca_in = ca_pat & 0x7FU;
        dut->trn_cbt_ca_valid = 1;
        simStepCycles(1);
        dut->trn_cbt_ca_valid = 0;
        simStepCycles(1);
        return static_cast<uint16_t>(dut->phy_rd_data);
    };

    ops.ctrl_wr_fifo = [dut](uint16_t dq, uint8_t dmi) {
        dut->ctrl_wr_data = dq;
        dut->ctrl_wr_dmi = dmi & 0x03U;
        dut->ctrl_wr_valid = 1;
        simStepCycles(1);
        dut->ctrl_wr_valid = 0;
        simStepCycles(1);
    };

    ops.ctrl_rd_fifo = [dut](uint8_t *dmi_out, bool *valid_out) -> uint16_t {
        dut->ctrl_rd_valid = 1;
        simStepCycles(1);
        dut->ctrl_rd_valid = 0;
        simStepCycles(2); // 1 cycle for DRAM RD_FIFO out + 1 cycle for PHY registered capture

        if (dmi_out) {
            *dmi_out = static_cast<uint8_t>(dut->phy_rd_dmi & 0x03U);
        }
        if (valid_out) {
            *valid_out = (dut->phy_rd_data_valid != 0);
        }
        return static_cast<uint16_t>(dut->phy_rd_data);
    };

    ops.set_ca_tap = [dut](uint8_t t) { dut->phy_ca_tap = t; };
    ops.set_wck_tap = [dut](uint8_t t) { dut->phy_wck_tap = t; };
    ops.set_dq_tx_tap = [dut](uint8_t t) { dut->phy_dq_tx_tap = t; };
    ops.set_rdqs_gate_tap = [dut](uint8_t t) { dut->phy_rdqs_gate_tap = t; };
    ops.set_rdqs_rx_tap = [dut](uint8_t t) { dut->phy_rdqs_rx_tap = t; };
    ops.set_host_rx_vref = [dut](uint8_t v) { dut->phy_host_rx_vref = v; };
    ops.set_tx_pbd = [dut](uint8_t b, uint8_t t) { setNibble64(dut->phy_dq_tx_pbd, b, t); };
    ops.set_rx_pbd = [dut](uint8_t b, uint8_t t) { setNibble64(dut->phy_dq_rx_pbd, b, t); };

    ops.set_dfi_init_start = [dut](bool en) { dut->dfi_init_start = en ? 1 : 0; };
    ops.set_trn_done = [dut](bool dn) { dut->trn_done = dn ? 1 : 0; };
    ops.get_zq_calibrated = [dut]() -> bool { return dut->zq_calibrated != 0; };
    ops.get_phy_rd_data = [dut]() -> uint16_t { return static_cast<uint16_t>(dut->phy_rd_data); };

    return ops;
}

} // namespace

int dispatch_to_lpddr5(int mem_type, DdrMbox &mbox, uint32_t event_notify)
{
    int rc = -1;
    if (mem_type == MEM_TYPE_LPDDR5) {
        static ddr_sim::Lpddr5TrainingCtrl lpddr5_pmu{init_lpddr5_PinOps(top)};
        rc = dispatch_handler<DdrMboxLpddr5>(mbox, [&](DdrMboxLpddr5 &m) {
            return lpddr5_ops(m, lpddr5_pmu, top, event_notify);
        });
    }
    return rc;
}
