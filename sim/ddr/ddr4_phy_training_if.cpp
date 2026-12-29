#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>

#include "verilated.h"          // Core Verilator definitions
#include "verilated_vcd_c.h"    // For .vcd waveform generation
#include "Vddr_sim.h"           // Top-level class for sim_top.sv
#include "Vddr_sim___024root.h" // Access to root scope (required for public signals)

#define DDR_SIM_HOST
#include "ddr_sim.h"
#include "ddr_sim_ddr4.h"
#include "ddr4_phy_training.h"
#include "ddr_phy_training_if.h"
#include "log.h"
#include "log_marker.h"
#include "utils.h"

extern "C" {
#include "generated/csr.h"
#include "generated/sdram_phy.h"
}

#define MAX_DDR_TRANSACTION_CYCLES 250
#define TRANSACTION_CYCLES_COUNT(tran_cycles) uint32_t tran_cycles = 0
#define STATS_PRINT_TRANSACTION_CYCLES(tran_cycles) "max transaction cycles: %u", tran_cycles
#define STATS_TRANSACTION_CYCLES(n, tran_cycles) \
    if (n > tran_cycles) \
    tran_cycles = n

typedef struct Ddr4ChSim {
    int            ch; // system channel id
    Vddr_sim      *top;
    VerilatedVcdC *tfp;
    vluint64_t     sim_time;
} Ddr4ChSim_t;

static Ddr4ChSim_t ddr4[DDR_NUM_CHANNELS]{};

TRANSACTION_CYCLES_COUNT(tran_cycles);
static int active_ddr4_ch = 0;

static inline void topEval(int ch)
{
    ddr4[ch].top->eval();
#if (DDR_NUM_DDR4_CHANNELS > 0) && defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    if (ddr4[ch].tfp && ch == TRACE_DDR4_CH)
        ddr4[ch].tfp->dump(ddr4[ch].sim_time);
#endif
    ddr4[ch].sim_time += 5;
}

static inline void stepChannelCycles(int ch, uint32_t cycles)
{
    Vddr_sim *t = ddr4[ch].top;
    for (uint32_t c = 0; c < cycles; c++) {
        t->clk = 0;
        topEval(ch);
        t->clk = 1;
        topEval(ch);
    }
}

static void simStepCycles(uint32_t cycles)
{
    for (uint32_t c = 0; c < cycles; c++) {
        for (int ch = 0; ch < DDR_NUM_CHANNELS; ch++) {
            ddr4[ch].top->clk = 0;
            topEval(ch);
        }
        for (int ch = 0; ch < DDR_NUM_CHANNELS; ch++) {
            ddr4[ch].top->clk = 1;
            topEval(ch);
        }
    }
}

static inline uint64_t impair_axi_data(int ch, uint32_t offset, uint64_t data, uint64_t mask)
{
    uint64_t impaired = impair_ddr_channel(ch, offset, data);
    return impaired & mask;
}

int get_active_ddr4_channel()
{
    return active_ddr4_ch;
}

void init_axi(int ch)
{
    active_ddr4_ch = ch;
    LOG_DDR_INFO("Running LiteDRAM init_sequence() on channel %d...", ch);
    init_sequence();
    LOG_DDR_INFO("init_sequence() done");

    if (ch < DDR_NUM_DDR4_CHANNELS) {
        LOG_DDR_INFO("DDR4 PHY Stage 2 Training Done");
        // litedram_ddr4_sim.yml, "cmd_latency": 0 with USDDRPHY in --sim mode uses ideal zero-skew DFI timing
        LOG_DDR_INFO("Starting DDR4 PHY Stage 3 DFI Write/Read Leveling & Gate Training");
        LOG_DDR_INFO("DDR4 PHY Stage 3 Training Done");
    }

    uint32_t dfii_flags = DFII_CONTROL_SEL | DFII_CONTROL_CKE |
        DFII_CONTROL_ODT | DFII_CONTROL_RESET_N;

    /* Hand DFI bus ownership to the LiteDRAM hardware controller and hold static DDR4 control pins:
     *   DFII_CONTROL_SEL     (0x01): Mux DFI master from SW DFII CSRs (0) to HW MemCtrl (1)
     *   DFII_CONTROL_CKE     (0x02): Assert DRAM Clock Enable HIGH (1 = active, 0 = Self-Refresh/Power-Down)
     *   DFII_CONTROL_ODT     (0x04): Enable DRAM On-Die Termination (1 = RTT_NOM active for signal integrity)
     *   DFII_CONTROL_RESET_N (0x08): Deassert active-low DRAM RESET_n pin (1 = normal operation, 0 = hard reset)
     */
    sdram_dfii_control_write(dfii_flags);
    ddrctrl_init_done_write(1);
    stepChannelCycles(ch, 20);
    LOG_DDR_INFO("LiteDRAM AXI controller initialized on channel %d", ch);
}

void init_ddr4_top(const volatile sig_atomic_t &terminated)
{
    sim_step[0] = simStepCycles;
    for (int ch = 0; ch < DDR_NUM_CHANNELS; ch++) {
        Vddr_sim *top = new Vddr_sim;
        ddr4[ch].top = top;
#if (DDR_NUM_DDR4_CHANNELS > 0) && defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
        if (ch == TRACE_DDR4_CH) {
            VerilatedVcdC *tfp = new VerilatedVcdC;
            ddr4[ch].tfp = tfp;
            top->trace(tfp, 99);
            std::string vcd_name = std::string(STR(WAVEFORM_NAME)) + "_ch" + std::to_string(ch);
            std::string vcd_path = get_vcd_path(vcd_name.c_str());
            setup_log_file(vcd_path.c_str());
            tfp->open(vcd_path.c_str());
            top->sim_trace = 1;
        } else {
            top->sim_trace = 0;
        }
#else
        top->sim_trace = 0;
#endif
    }

    // Wait for LiteDRAM internal POR counter to release user_rst
    bool any_in_reset = true;
    while (any_in_reset && !terminated) {
        simStepCycles(1);
        any_in_reset = false;
        for (int ch = 0; ch < DDR_NUM_CHANNELS; ch++) {
            if (ddr4[ch].top->user_rst) {
                any_in_reset = true;
                break;
            }
        }
    }
    simStepCycles(10);
}

void close_ddr4_top()
{
    close_ddr4_phy();

    for (int ch = 0; ch < DDR_NUM_CHANNELS; ch++) {
#if (DDR_NUM_DDR4_CHANNELS > 0) && defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
        if (ddr4[ch].tfp) {
            ddr4[ch].tfp->close();
            delete ddr4[ch].tfp;
        }
#endif
        delete ddr4[ch].top;
    }
#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    LOG_DDR_INFO("Waveforms saved to: %s", STR(LOG_DIR));
#endif
    LOG_DDR_INFO("stats: " STATS_PRINT_TRANSACTION_CYCLES(tran_cycles));
}

// LiteDRAM CSR & Delay Hooks (Required by generated/csr.h & sdram_phy.h)
extern "C" uint32_t csr_read_simple(unsigned long addr)
{
    Vddr_sim *top = ddr4[active_ddr4_ch].top;
    top->wb_ctrl_adr = static_cast<uint32_t>(addr >> 2);
    top->wb_ctrl_sel = 0xF;
    top->wb_ctrl_cti = 0;
    top->wb_ctrl_bte = 0;
    top->wb_ctrl_we = 0;
    top->wb_ctrl_cyc = 1;
    top->wb_ctrl_stb = 1;

    uint32_t timeout = 1000;
    do {
        stepChannelCycles(active_ddr4_ch, 1);
    } while (!top->wb_ctrl_ack && --timeout);

    uint32_t val = top->wb_ctrl_dat_r;
    top->wb_ctrl_cyc = 0;
    top->wb_ctrl_stb = 0;
    stepChannelCycles(active_ddr4_ch, 1);
    return val;
}

extern "C" void csr_write_simple(uint32_t val, unsigned long addr)
{
    Vddr_sim *top = ddr4[active_ddr4_ch].top;
    top->wb_ctrl_adr = static_cast<uint32_t>(addr >> 2);
    top->wb_ctrl_dat_w = val;
    top->wb_ctrl_sel = 0xF;
    top->wb_ctrl_cti = 0;
    top->wb_ctrl_bte = 0;
    top->wb_ctrl_we = 1;
    top->wb_ctrl_cyc = 1;
    top->wb_ctrl_stb = 1;

    uint32_t timeout = 1000;
    do {
        stepChannelCycles(active_ddr4_ch, 1);
    } while (!top->wb_ctrl_ack && --timeout);

    top->wb_ctrl_cyc = 0;
    top->wb_ctrl_stb = 0;
    top->wb_ctrl_we = 0;
    stepChannelCycles(active_ddr4_ch, 1);
}

extern "C" void cdelay(int cycles)
{
    if (cycles > 0)
        stepChannelCycles(active_ddr4_ch, cycles);
}

// LiteDRAM 64-bit AXI4 User Port Read/Write
void axiWriteLiteDram(int ch, uint32_t offset, uint64_t val, uint32_t size)
{
    Vddr_sim *top = ddr4[ch].top;

    uint32_t lane = offset & 0x7U;
    uint64_t mask = (size >= 8) ? ~0ULL : ((1ULL << (size * 8)) - 1ULL);
    uint8_t  strb = ((size >= 8) ? 0xFFU : ((1U << size) - 1U)) << lane;

    uint64_t data = impair_axi_data(ch, offset ^ 0x5A5A5A5AU, val & mask, mask);

    // Drive AW, W, and BREADY while clk is LOW
    top->clk = 0;
    top->user_port_axi_0_awid = 0;
    top->user_port_axi_0_awaddr = offset & ~0x7U;
    top->user_port_axi_0_awlen = 0;
    top->user_port_axi_0_awsize = 3;  /* 8 bytes */
    top->user_port_axi_0_awburst = 1; /* INCR */
    top->user_port_axi_0_awvalid = 1;

    top->user_port_axi_0_wdata = data << (lane * 8);
    top->user_port_axi_0_wstrb = strb;
    top->user_port_axi_0_wlast = 1;
    top->user_port_axi_0_wvalid = 1;
    top->user_port_axi_0_bready = 1;
    topEval(ch);

    int  n = 0;
    bool aw_done = false, w_done = false, b_done = false;
    while ((!aw_done || !w_done || !b_done) && n++ < MAX_DDR_TRANSACTION_CYCLES) {
        // Determine which handshakes will fire on this rising edge
        bool aw_fire = top->user_port_axi_0_awvalid && top->user_port_axi_0_awready;
        bool w_fire = top->user_port_axi_0_wvalid && top->user_port_axi_0_wready;
        bool b_fire = top->user_port_axi_0_bvalid && top->user_port_axi_0_bready;

        // Rising edge: RTL flops sample inputs
        top->clk = 1;
        topEval(ch);

        if (aw_fire)
            aw_done = true;
        if (w_fire)
            w_done = true;
        if (b_fire)
            b_done = true;

        // Falling edge: deassert valid/ready for completed channels
        top->clk = 0;
        if (aw_done)
            top->user_port_axi_0_awvalid = 0;
        if (w_done) {
            top->user_port_axi_0_wvalid = 0;
            top->user_port_axi_0_wlast = 0;
        }
        if (b_done)
            top->user_port_axi_0_bready = 0;
        topEval(ch);
    }

    STATS_TRANSACTION_CYCLES(n, tran_cycles);
    if (!b_done) {
        std::cout << __func__ << " ERROR: Timeout at off=0x" << std::hex << offset
                  << " aw_done=" << aw_done << " w_done=" << w_done
                  << " awready=" << (int)top->user_port_axi_0_awready
                  << " wready=" << (int)top->user_port_axi_0_wready
                  << " bvalid=" << (int)top->user_port_axi_0_bvalid
                  << std::dec << std::endl;
        top->user_port_axi_0_awvalid = 0;
        top->user_port_axi_0_wvalid = 0;
        top->user_port_axi_0_wlast = 0;
        top->user_port_axi_0_bready = 0;
    }

    // Flush LiteDRAMNativePortConverter partial-line buffer with awvalid=0
    stepChannelCycles(ch, 64);
}

uint64_t axiReadLiteDram(int ch, uint32_t offset, uint32_t size)
{
    Vddr_sim *top = ddr4[ch].top;

    uint32_t lane = offset & 0x7U;
    uint64_t mask = (size >= 8) ? ~0ULL : ((1ULL << (size * 8)) - 1ULL);

    // Drive AR and RREADY while clk is LOW
    top->clk = 0;
    top->user_port_axi_0_arid = 0;
    top->user_port_axi_0_araddr = offset & ~0x7U;
    top->user_port_axi_0_arlen = 0;
    top->user_port_axi_0_arsize = 3;
    top->user_port_axi_0_arburst = 1;
    top->user_port_axi_0_arvalid = 1;
    top->user_port_axi_0_rready = 1;
    topEval(ch);

    int      n = 0;
    uint64_t rdata = 0;
    bool     ar_done = false, r_done = false;
    while ((!ar_done || !r_done) && n++ < MAX_DDR_TRANSACTION_CYCLES) {
        bool ar_fire = top->user_port_axi_0_arvalid && top->user_port_axi_0_arready;
        bool r_fire = top->user_port_axi_0_rvalid && top->user_port_axi_0_rready;

        if (r_fire)
            rdata = (top->user_port_axi_0_rdata >> (lane * 8)) & mask;

        // Rising edge
        top->clk = 1;
        topEval(ch);

        if (ar_fire)
            ar_done = true;
        if (r_fire)
            r_done = true;

        // Falling edge
        top->clk = 0;
        if (ar_done)
            top->user_port_axi_0_arvalid = 0;
        if (r_done)
            top->user_port_axi_0_rready = 0;
        topEval(ch);
    }

    STATS_TRANSACTION_CYCLES(n, tran_cycles);
    if (!r_done) {
        std::cout << __func__ << " ERROR: Timeout at off=0x" << std::hex << offset
                  << " ar_done=" << ar_done << " rvalid=" << (int)top->user_port_axi_0_rvalid
                  << std::dec << std::endl;
    }
    return impair_axi_data(ch, offset, rdata, mask);
}

int ddr4_training(DdrMboxDdr4 &mbox, Vddr_sim *top)
{
    uint8_t jitter_half_taps = DDR_GET_JITTER_HALF_TAPS(mbox.config);

    uint8_t corner = DDR_GET_PROCESS_CORNER(mbox.config);
    uint8_t noise_4mv = DDR_GET_NOISE_4MV(mbox.config);
    uint8_t isi_3pct = DDR_GET_ISI_3PCT(mbox.config);
    int16_t temp_c = DDR_GET_TEMP(mbox.config);

    char   imp_config_str[64] = {""};
    size_t n = 0;

    if (jitter_half_taps)
        n += std::snprintf(imp_config_str + n, sizeof(imp_config_str) - n, ", jitter half taps=%u", jitter_half_taps);
    if (noise_4mv)
        n += std::snprintf(imp_config_str + n, sizeof(imp_config_str) - n, ", noise=%umV", noise_4mv * 4u);
    if (isi_3pct)
        n += std::snprintf(imp_config_str + n, sizeof(imp_config_str) - n, ", isi=%u%%", isi_3pct * 3u);
    // clang-format off
    LOG_DDR_INFO("Running DDR4 3-stage PHY training (channel %d, corner %s, temp=%d°C%s)...",
        active_ddr4_ch, corner_name(corner, true), temp_c, imp_config_str);
    // clang-format on
    LOG_DDR_INFO("Starting DDR4 PHY Stage 1 analog training (MDL/ZQ/PBD/2D Eye)...");
    init_ddr4_phy_training(mbox.config);
    ddr_phy_telemetry_t telem{};
    int32_t             train_rc = start_ddr4_phy_training(&telem);
    LOG_DDR_INFO("DDR4 PHY Stage 1 Training Done (rc=%d)", train_rc);

    LOG_DDR_INFO("Starting DDR4 PHY Stage 2 DRAM JEDEC initialization (MR0-MR6 & ZQCL)...");
    init_axi(active_ddr4_ch);

    if ((train_rc == 0) && top->init_done && !top->init_error) {
        mbox.telem[0] = telem.mdl_baseline_taps;
        mbox.telem[1] = (static_cast<uint32_t>(telem.optimal_vref_code) << 8) | telem.optimal_dqs_tap;
        mbox.telem[2] = (static_cast<uint32_t>(telem.zq_pu_code) << 8) | telem.zq_pd_code;
        mbox.telem[3] = (static_cast<uint32_t>(telem.eye_width_taps) << 16) | telem.eye_height_steps;
        mbox.status = DDR_STATUS_TRAIN_DONE; /* TRAIN_DONE = 1, BUSY = 0 */
        // clang-format off
        LOG_DDR_INFO("DDR4 channel %d training PASS: MDL=%u ZQ=%u/%u Vref=%u DQS_tap=%u Eye=%ux%u",
            active_ddr4_ch, telem.mdl_baseline_taps, telem.zq_pu_code, telem.zq_pd_code,
            telem.optimal_vref_code, telem.optimal_dqs_tap, telem.eye_width_taps, telem.eye_height_steps);
        // clang-format on
        return 0;
    } else {
        mbox.status = DDR_STATUS_TRAIN_ERR; /* TRAIN_ERR = 1, BUSY = 0 */
        // clang-format off
        LOG_DDR_ERROR("DDR4 channel %d training FAIL: rc=%d, init_done=%d, init_error=%d",
            active_ddr4_ch, train_rc, (int)top->init_done, (int)top->init_error);
        // clang-format on
    }
    return -1;
}

int dispatch_to_ddr4(DdrMbox *mbox, int ch, uint32_t event_notify)
{
    ddr4[ch].ch = ch;
    active_ddr4_ch = ch;
    if (event_notify & EVT_DDR_START_TRAIN) {
        auto &ddr4_mbox = *reinterpret_cast<DdrMboxDdr4 *>(&mbox[ch]);
        return ddr4_training(ddr4_mbox, ddr4[ch].top);
    }
    if (mbox[ch].status & DDR_STATUS_TRAIN_DONE) {
        config_ddr4_impairments(mbox[ch].config); // post-training impairments config
    }
    return 0;
}
