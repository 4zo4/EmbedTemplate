#include <cstdint>
#include <cstdlib>

#include "verilated.h"           // Core Verilator definitions
#include "verilated_vcd_c.h"     // For .vcd waveform generation
#include "Vdram_sim.h"           // Top-level class for sim_top.sv
#include "Vdram_sim___024root.h" // Access to root scope (required for public signals)

#define DDR_SIM_HOST
#include "ddr_sim.h"
#include "ddr_sim_ddr4.h"
#include "ddr4_phy_training.h"
#include "ddr_phy_training_if.h"
#include "log.h"
#include "log_marker.h"

extern "C" {
#include "generated/csr.h"
#include "generated/sdram_phy.h"
}

void simStepCycles(uint32_t cycles);

extern Vdram_sim *top; // Pointer to the top-level Verilator simulation module (Vdram_sim)

int ddr4_training(DdrMboxDdr4 &mbox, Vdram_sim *top)
{
    uint8_t corner = DDR_GET_PROCESS_CORNER(mbox.config);
    int8_t  temp_c = DDR_GET_TEMP(mbox.config);

    LOG_DDR_INFO("Running DDR4 3-stage PHY training (corner=0x%02x, temp=%dC)...", corner, temp_c);
    LOG_DDR_INFO("[Stage 1/3] Running DDR4 PHY analog training (MDL/ZQ/PBD/2D Eye)...");
    init_ddr4_phy_training(static_cast<ddr_process_corner_t>(corner));
    ddr_phy_telemetry_t telem{};
    int32_t             train_rc = start_ddr4_phy_training(&telem);
    LOG_DDR_INFO("[Stage 1/3] DDR4 PHY Training Done (rc=%d)", train_rc);

    LOG_DDR_INFO("[Stage 2/3] Running LiteDRAM init_sequence()...");
    init_sequence();
    LOG_DDR_INFO("[Stage 2/3] init_sequence() done");

    uint32_t dfii_flags = DFII_CONTROL_SEL | DFII_CONTROL_CKE |
        DFII_CONTROL_ODT | DFII_CONTROL_RESET_N;
    LOG_DDR_INFO("[Stage 3/3] Setting sdram_dfii_control=0x%x ddrctrl_init_done=1...", dfii_flags);

    /* Hand DFI bus ownership to the LiteDRAM hardware controller and hold static DDR4 control pins:
     *   DFII_CONTROL_SEL     (0x01): Mux DFI master from SW DFII CSRs (0) to HW MemCtrl (1)
     *   DFII_CONTROL_CKE     (0x02): Assert DRAM Clock Enable HIGH (1 = active, 0 = Self-Refresh/Power-Down)
     *   DFII_CONTROL_ODT     (0x04): Enable DRAM On-Die Termination (1 = RTT_NOM active for signal integrity)
     *   DFII_CONTROL_RESET_N (0x08): Deassert active-low DRAM RESET_n pin (1 = normal operation, 0 = hard reset)
     */
    sdram_dfii_control_write(dfii_flags);
    ddrctrl_init_done_write(1);
    simStepCycles(20);

    if ((train_rc == 0) && top->init_done && !top->init_error) {
        mbox.telem[0] = telem.mdl_baseline_taps;
        mbox.telem[1] = (static_cast<uint32_t>(telem.optimal_vref_code) << 8) | telem.optimal_dqs_tap;
        mbox.telem[2] = (static_cast<uint32_t>(telem.zq_pu_code) << 8) | telem.zq_pd_code;
        mbox.telem[3] = (static_cast<uint32_t>(telem.eye_width_taps) << 16) | telem.eye_height_steps;
        mbox.status = DDR_STATUS_TRAIN_DONE; /* TRAIN_DONE = 1, BUSY = 0 */
        LOG_DDR_INFO("DDR4 Training PASS: MDL=%u ZQ=%u/%u Vref=%u DQS_tap=%u Eye=%ux%u", telem.mdl_baseline_taps, telem.zq_pu_code, telem.zq_pd_code, telem.optimal_vref_code, telem.optimal_dqs_tap, telem.eye_width_taps, telem.eye_height_steps);
        return 0;
    } else {
        mbox.status = DDR_STATUS_TRAIN_ERR; /* TRAIN_ERR = 1, BUSY = 0 */
        LOG_DDR_ERROR("DDR4 Training FAIL: rc=%d, init_done=%d, init_error=%d", train_rc, (int)top->init_done, (int)top->init_error);
        return -1;
    }
}

int dispatch_ddr4_training(int mem_type, DdrMbox &mbox)
{
    int rc = -1;
    if (mem_type == MEM_TYPE_DDR4) {
        rc = dispatch_training<DdrMboxDdr4>(mbox, [&](DdrMboxDdr4 &m) {
            return ddr4_training(m, top);
        });
    }
    return rc;
}
