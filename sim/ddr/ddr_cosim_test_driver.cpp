#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>

#define DDR_SIM_HOST
#include "ddr_ami_channel.h"
#include "ddr_sim.h"
#include "ddr_sim_lpddr5.h"
#include "ddr_phy_training_if.h"
#include "utils.h"

void init_ddr4_top(const volatile sig_atomic_t &terminated);

volatile sig_atomic_t terminated = 0;
void (*sim_step[2])(uint32_t){};

static void simStepCycles(uint32_t cycles)
{
    sim_step[0](cycles);
    sim_step[1](cycles);
}

static bool run_ddr4_corner_sweep(DdrMbox *mbox)
{
    std::printf("\n[TEST 1] DDR4 Full 3-Stage PHY + LiteDRAM Corner Sweep (TT / FF / SS)\n");
    const uint8_t corners[] = {
        DDR_PROCESS_CORNER_TT,
        DDR_PROCESS_CORNER_FF,
        DDR_PROCESS_CORNER_SS
    };
    const char *names[] = {"TT", "FF", "SS"};

    for (int ch = 0; ch < DDR_NUM_DDR4_CHANNELS; ++ch) {
        for (int i = 0; i < 3; ++i) {
            std::memset(&mbox[0], 0, sizeof(DdrMbox));
            mbox[0].config = DDR_CFG_MEM(MEM_TYPE_DDR4) |
                DDR_CFG_PROCESS_CORNER(corners[i]) |
                DDR_CFG_TEMP(25);
            int rc = dispatch_to_ddr4(mbox, ch);
            std::printf("  DDR4 channel %d Corner %s: rc=%d status=0x%08x\n", ch, names[i], rc, mbox[ch].status);
            if (rc != 0 || (mbox[0].status & DDR_STATUS_TRAIN_ERR)) {
                std::fprintf(stderr, "  [FAIL] DDR4 corner %s failed!\n", names[i]);
                return false;
            }
        }
    }
    return true;
}

static bool run_lpddr5_corner_sweep(DdrMbox *mbox)
{
    std::printf("\n[TEST 2] LPDDR5 Full 6-Stage PHY + Loopback Corner Sweep (TT / FF / SS)\n");
    const uint8_t corners[] = {
        DDR_PROCESS_CORNER_TT,
        DDR_PROCESS_CORNER_FF,
        DDR_PROCESS_CORNER_SS
    };
    const char *names[] = {"TT", "FF", "SS"};

    for (int ch = DDR_NUM_DDR4_CHANNELS; ch < DDR_NUM_CHANNELS; ++ch) {
        for (int i = 0; i < 3; ++i) {
            auto &lp_mbox = *reinterpret_cast<DdrMboxLpddr5 *>(&mbox[ch]);
            std::memset(&lp_mbox, 0, sizeof(DdrMboxLpddr5));
            lp_mbox.config = DDR_CFG_MEM(MEM_TYPE_LPDDR5) |
                DDR_CFG_PROCESS_CORNER(corners[i]) |
                DDR_CFG_TEMP(25);
            lp_mbox.stage_mask = DDR_STAGE_ALL;
            int rc = dispatch_to_lpddr5(mbox, ch, EVT_DDR_START_TRAIN);
            // clang-format off
            std::printf("  LPDDR5 channel %d Corner %s: rc=%d status=0x%08x WR0=%ux%u WR1=%ux%u\n",
                ch, names[i], rc, lp_mbox.status, lp_mbox.wr_eye_byte0.eye_width, lp_mbox.wr_eye_byte0.eye_height,
                lp_mbox.wr_eye_byte1.eye_width, lp_mbox.wr_eye_byte1.eye_height);
            // clang-format on
            if (rc != 0 || (lp_mbox.status & DDR_STATUS_TRAIN_ERR)) {
                std::fprintf(stderr, "  [FAIL] LPDDR5 corner %s training failed!\n", names[i]);
                return false;
            }

            // Verify post-training DFI/FIFO loopback (0xA55A, DMI=1 -> 0x8001A55A)
            lp_mbox.fifo_wr_data = 0x0001A55AU;
            lp_mbox.ctrl = DDR_CTRL_FIFO_WRITE_TRIG;
            dispatch_to_lpddr5(mbox, ch, EVT_DDR_CTRL_UPDATE);

            lp_mbox.ctrl = DDR_CTRL_FIFO_READ_TRIG;
            dispatch_to_lpddr5(mbox, ch, EVT_DDR_CTRL_UPDATE);
            std::printf("  LPDDR5 Corner %s Loopback Read: 0x%08x\n", names[i], lp_mbox.fifo_rd_data);
            if (lp_mbox.fifo_rd_data != 0x8001A55AU) {
                std::fprintf(stderr, "  [FAIL] Expected 0x8001A55A, got 0x%08x\n", lp_mbox.fifo_rd_data);
                return false;
            }
        }
    }
    return true;
}

static bool export_lpddr5_eye_heatmap()
{
    ddr_sim::DdrAmiChannel ami;

    std::string root = STR(IBISAMI_DIR);
    std::string csv_path = std::string(STR(DDRSIM_DIR)) + "/lpddr5_channel_impulse.csv";
    if (!ami.init(root + "/example_tx.so", root + "/example_rx.so", csv_path)) {
        return false;
    }

    ddr_sim::AmiEqConfig cfg{};
    cfg.bit_time_ps = 156.25;
    cfg.dfe_mode = 2;
    ami.configure(cfg);

    ami.dump_eye_ascii(stdout, "LPDDR5-6400 Write Eye (DFE Active)");
    std::string out_csv = std::string(STR(LOG_DIR)) + "/lpddr5_eye_heatmap.csv";
    if (ami.export_eye_csv(out_csv)) {
        std::printf("  Exported 128x64 eye margin CSV to %s\n", out_csv.c_str());
    }
    return true;
}

int main()
{
    DdrMbox mbox[DDR_NUM_CHANNELS]{};

    std::fprintf(stderr, "\n[REGRESSION] Standalone DDR simulation test start\n");

    init_ddr4_top(terminated);
    init_lpddr5_top();

    bool ok = true;
    ok = run_ddr4_corner_sweep(mbox) && ok;
    ok = run_lpddr5_corner_sweep(mbox) && ok;
    ok = export_lpddr5_eye_heatmap() && ok;

    close_lpddr5_top();
    close_ddr4_top();

    if (!ok) {
        std::fprintf(stderr, "\n[REGRESSION] Standalone DDR simulation test FAIL\n");
        return 1;
    }
    std::printf("\n[REGRESSION] DDR4 & LPDDR5 standalone RTL + IBIS-AMI tests PASS\n");
    return 0;
}
