#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>
#include <filesystem>

#include "verilated.h" // Core Verilator definitions

#define DDR_SIM_HOST
#include "ddr_ami_channel.h"
#include "ddr_sim.h"
#include "ddr_sim_lpddr5.h"
#include "ddr_phy_training_if.h"
#include "log.h"
#include "log_marker.h"
#include "term_codes.h"
#include "utils.h"

#define MBOX_DIRTY_BIT(field) BIT(offsetof(DdrMboxLpddr5, field) >> 2)

void init_ddr4_top(const volatile sig_atomic_t &terminated);
int  log_file_open(const char *file_path);
void log_file_close(void);

volatile sig_atomic_t terminated = 0;
void (*sim_step[2])(uint32_t){};

const uint8_t profile[] = {DDR_PROCESS_CORNER_TT, DDR_PROCESS_CORNER_FF, DDR_PROCESS_CORNER_SS};
const int     num_profiles = true ? sizeof(profile) / sizeof(profile[0]) : 1;

static void simStepCycles(uint32_t cycles)
{
    sim_step[0](cycles); // ddr4
    sim_step[1](cycles); // lpddr5
}

static std::string get_log_path(const std::string &filename)
{
    std::filesystem::path dir(STR(LOG_DIR));
    std::error_code       ec;
    std::filesystem::create_directories(dir, ec);
    return (dir / filename).string();
}

std::string get_vcd_path(const char *waveform_name)
{
    std::string filename = std::string(waveform_name) + ".vcd";
    return get_log_path(filename);
}

static bool run_ddr4_corner_sweep(DdrMbox *mbox)
{
    std::printf("\n[TEST 1] DDR4 3-Stage PHY + LiteDRAM Corner Sweep (TT / FF / SS)\n");

    for (int ch = 0; ch < DDR_NUM_DDR4_CHANNELS; ++ch) {
        for (int i = 0; i < num_profiles; ++i) {
            std::memset(&mbox[ch], 0, sizeof(DdrMbox));
            mbox[ch].config = DDR_CFG_MEM_TYPE(MEM_TYPE_DDR4) |
                DDR_CFG_PROCESS_CORNER(profile[i]) |
                DDR_CFG_TEMP(25);
            int rc = dispatch_to_ddr4(mbox, ch, EVT_DDR_START_TRAIN);
            std::printf("  DDR4 channel %d Corner %s: rc=%d status=0x%08x\n", ch, corner_name(profile[i], true), rc, mbox[ch].status);
            if (rc != 0 || (mbox[ch].status & DDR_STATUS_TRAIN_ERR)) {
                std::fprintf(stderr, "  [FAIL] DDR4 channel %d corner %s failed!\n", ch, corner_name(profile[i], true));
                return false;
            }
        }
    }
    return true;
}

static bool run_lpddr5_corner_sweep(DdrMbox *mbox)
{
    std::printf("\n[TEST 2] LPDDR5 6-Stage PHY + Loopback Corner Sweep (TT / FF / SS)\n");

    for (int ch = DDR_NUM_DDR4_CHANNELS; ch < DDR_NUM_CHANNELS; ++ch) {
        for (int i = 0; i < num_profiles; ++i) {
            auto &lp_mbox = *reinterpret_cast<DdrMboxLpddr5 *>(&mbox[ch]);
            std::memset(&lp_mbox, 0, sizeof(DdrMboxLpddr5));
            lp_mbox.config = DDR_CFG_MEM_TYPE(MEM_TYPE_LPDDR5) |
                DDR_CFG_PROCESS_CORNER(profile[i]) |
                DDR_CFG_TEMP(25);
            lp_mbox.stage_mask = DDR_STAGE_ALL;
            lp_mbox.dirty_bm = MBOX_DIRTY_BIT(config) | MBOX_DIRTY_BIT(stage_mask);
            int rc = dispatch_to_lpddr5(mbox, ch, EVT_DDR_START_TRAIN);
            // clang-format off
            std::printf("  LPDDR5 channel %d corner %s: rc=%d status=0x%08x WR0=%ux%u WR1=%ux%u\n",
                ch, corner_name(profile[i], true), rc, lp_mbox.status, lp_mbox.wr_eye_byte0.eye_width, lp_mbox.wr_eye_byte0.eye_height,
                lp_mbox.wr_eye_byte1.eye_width, lp_mbox.wr_eye_byte1.eye_height);
            // clang-format on
            if (rc != 0 || (lp_mbox.status & DDR_STATUS_TRAIN_ERR)) {
                std::fprintf(stderr, "  [FAIL] LPDDR5 channel %d corner %s training failed!\n", ch, corner_name(profile[i], true));
                return false;
            }
            // Verify post-training DFI/FIFO loopback (0xA55A, DMI=1 -> 0x8001A55A)
            lp_mbox.fifo_wr_data = 0x0001A55AU;
            lp_mbox.ctrl = DDR_CTRL_FIFO_WRITE_TRIG;
            dispatch_to_lpddr5(mbox, ch, EVT_DDR_CTRL_UPDATE);
            lp_mbox.ctrl = DDR_CTRL_FIFO_READ_TRIG;
            dispatch_to_lpddr5(mbox, ch, EVT_DDR_CTRL_UPDATE);
            std::printf("  LPDDR5 Corner %s Loopback Read: 0x%08x\n", corner_name(profile[i], true), lp_mbox.fifo_rd_data);
            if (lp_mbox.fifo_rd_data != 0x8001A55AU) {
                std::fprintf(stderr, "  [FAIL]  LPDDR5 channel %d expected 0x8001A55A, got 0x%08x\n", ch, lp_mbox.fifo_rd_data);
                return false;
            }
        }
    }
    return true;
}

static bool run_channel_impairment_test(DdrMbox *mbox)
{
    std::printf("\n[TEST 3] Channel Impairment Injection (Pre-Training & Post-Training AXI R/W)\n");

    // --- Part A: Pre-Training Severe Impairment on LPDDR5 channels (Expect TRAIN_ERR) ---
    {
        for (int ch = DDR_NUM_DDR4_CHANNELS; ch < DDR_NUM_CHANNELS; ++ch) {
            auto &lp_mbox = *reinterpret_cast<DdrMboxLpddr5 *>(&mbox[ch]);
            std::memset(&lp_mbox, 0, sizeof(DdrMboxLpddr5));
            lp_mbox.config = DDR_CFG_MEM_TYPE(MEM_TYPE_LPDDR5) |
                DDR_CFG_PROCESS_CORNER(DDR_CORNER_SS) |
                DDR_CFG_TEMP(85) |
                DDR_CFG_JITTER_HALF_TAPS(15) | // 7.5 taps jitter
                DDR_CFG_NOISE_4MV(30) |        // 120 mV noise
                DDR_CFG_ISI_3PCT(30);          // 90% extra ISI
            lp_mbox.stage_mask = DDR_STAGE_ALL;
            lp_mbox.injected_dcd = 3;
            lp_mbox.auto_vt_track = 1U;
            lp_mbox.dirty_bm = MBOX_DIRTY_BIT(config) |
                MBOX_DIRTY_BIT(stage_mask) |
                MBOX_DIRTY_BIT(injected_dcd) |
                MBOX_DIRTY_BIT(auto_vt_track);
            int rc = dispatch_to_lpddr5(mbox, ch, EVT_DDR_START_TRAIN);
            std::printf("  [Part A] LPDDR5 channel %d Closed-Eye Train: rc=%d status=0x%08x\n", ch, rc, lp_mbox.status);
            if (rc == 0 || !(lp_mbox.status & DDR_STATUS_TRAIN_ERR)) {
                std::fprintf(stderr, "  [FAIL] LPDDR5 channel %d expected DDR_STATUS_TRAIN_ERR under severe impairment!\n", ch);
                return false;
            }
        }
    }

    // --- Part B: Post-Training Runtime Degradation on DDR4 channels AXI R/W ---
    {
        constexpr uint32_t test_offset = 0x100; // dram offset
        constexpr uint64_t pattern = 0xDEADBEEFCAFEBABEULL;

        for (int ch = 0; ch < DDR_NUM_DDR4_CHANNELS; ++ch) {
            // 1. Clean train at TT with zero impairments
            std::memset(&mbox[ch], 0, sizeof(DdrMbox));
            mbox[ch].config = DDR_CFG_MEM_TYPE(MEM_TYPE_DDR4) |
                DDR_CFG_PROCESS_CORNER(DDR_CORNER_TT) |
                DDR_CFG_TEMP(25);
            if (dispatch_to_ddr4(mbox, ch, EVT_DDR_START_TRAIN) != 0) {
                std::fprintf(stderr, "  [FAIL]  DDR4 channel %d clean baseline training failed!\n", ch);
                return false;
            }

            axiWriteLiteDram(ch, test_offset, pattern, 8);
            uint64_t clean_rd = axiReadLiteDram(ch, test_offset, 8);
            // clang-format off
            std::printf("  [Part B] Clean channel %d AXI Read: wrote=0x%016llx read=0x%016llx\n",
                ch, (unsigned long long)pattern, (unsigned long long)clean_rd);
            // clang-format on
            if (clean_rd != pattern) {
                std::fprintf(stderr, "  [FAIL] DDR4 channel %d clean AXI read mismatch!\n", ch);
                return false;
            }

            // 2. Inject severe runtime jitter + voltage noise via mailbox config (no retrain)
            mbox[ch].config |= DDR_CFG_JITTER_HALF_TAPS(15) | DDR_CFG_NOISE_4MV(30);
            dispatch_to_ddr4(mbox, ch, EVT_DDR_CFG_UPDATE);

            axiWriteLiteDram(ch, test_offset, pattern, 8);
            uint64_t impaired_rd = axiReadLiteDram(ch, test_offset, 8);
            uint64_t err_bits = pattern ^ impaired_rd;
            // clang-format off
            std::printf("  [Part B] Impaired channel %d AXI Read: wrote=0x%016llx read=0x%016llx (flipped_bits=0x%016llx)\n",
                ch, (unsigned long long)pattern, (unsigned long long)impaired_rd, (unsigned long long)err_bits);
            // clang-format on
            if (err_bits == 0) {
                std::fprintf(stderr, "  [FAIL]  DDR4 channel %d expected bit errors under closed post-training eye!\n", ch);
                return false;
            }

            // 3. Clear impairments, retrain, and verify clean AXI R/W recovery
            std::memset(&mbox[ch], 0, sizeof(DdrMbox));
            mbox[ch].config = DDR_CFG_MEM_TYPE(MEM_TYPE_DDR4) |
                DDR_CFG_PROCESS_CORNER(DDR_CORNER_TT) |
                DDR_CFG_TEMP(25);
            dispatch_to_ddr4(mbox, ch, EVT_DDR_START_TRAIN);

            axiWriteLiteDram(ch, test_offset, pattern, 8);
            uint64_t recovered_rd = axiReadLiteDram(ch, test_offset, 8);
            // clang-format off
            std::printf("  [Part B] Recovered channel %d AXI Read: wrote=0x%016llx read=0x%016llx\n",
                ch, (unsigned long long)pattern, (unsigned long long)recovered_rd);
            // clang-format on
            if (recovered_rd != pattern) {
                std::fprintf(stderr, "  [FAIL]  DDR4 channel %d AXI read failed to recover after clearing impairments!\n", ch);
                return false;
            }
        }
    }

    return true;
}

int main()
{
    DdrMbox     mbox[DDR_NUM_CHANNELS]{};
    std::string log_file{};

    std::setvbuf(stdout, nullptr, _IONBF, 0);
    log_set_level(DOMAIN_SYS, ENTITY_DDR, LOG_LEVEL_INFO);
    log_file = get_log_path("ddr_sim_test.log");
    setup_log_file(log_file.c_str());
    log_file_open(log_file.c_str());

#if defined(ENABLE_TRACE) && (ENABLE_TRACE == 1)
    Verilated::traceEverOn(true);
#endif
    init_ddr4_top(terminated);
    init_lpddr5_top();

    std::printf("\n[REGRESSION] Standalone DDR simulation test start\n");

    bool ok = true;
    ok = run_ddr4_corner_sweep(mbox) && ok;
    ok = run_lpddr5_corner_sweep(mbox) && ok;
    ok = run_channel_impairment_test(mbox) && ok;

    close_lpddr5_top();
    close_ddr4_top();

    if (!ok) {
        std::printf("\n[REGRESSION] Standalone DDR simulation test " UI_COLOR_RED "FAIL" UI_STYLE_RESET "\n");
        return 1;
    }
    std::printf("\n[REGRESSION] DDR4 & LPDDR5 standalone RTL + IBIS-AMI tests " UI_COLOR_GREEN "PASS" UI_STYLE_RESET "\n");
    log_file_close();
    return 0;
}
