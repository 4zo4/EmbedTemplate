#pragma once

namespace ddr_sim {

// =============================================================================
// LPDDR5 Training Stage Bitmask & Result Telemetry
// =============================================================================
enum TrainStageMask : uint32_t {
    STAGE_ZQ_CAL = (1u << 0),
    STAGE_CBT = (1u << 1),
    STAGE_WCK2CK = (1u << 2),
    STAGE_READ_EYE = (1u << 3),
    STAGE_WRITE_EYE = (1u << 4),
    STAGE_DCA_TRACKING = (1u << 5),
    STAGE_ALL = 0x3Fu
};

struct Eye2DResult {
    bool    passed = false;
    uint8_t center_tap = 0;
    uint8_t center_vref = 0;
    uint8_t eye_width = 0;  // Passing tap span at optimal VREF
    uint8_t eye_height = 0; // Passing VREF span at optimal tap
};

struct Lpddr5TrainResults {
    uint32_t completed_stages = 0;
    uint32_t failed_stages = 0;

    // Stage 1: ZQ
    bool zq_ok = false;

    // Stage 2: Command Bus Training (CA)
    Eye2DResult ca_eye;

    // Stage 3: WCK2CK Leveling
    bool    wck2ck_ok = false;
    uint8_t wck_center_tap = 0;

    // Stage 4: Read Training (Gate + Per-Bit Deskew + 2D Read Eye)
    bool        rd_gate_ok = false;
    uint8_t     rdqs_gate_tap = 0;
    uint8_t     rd_pbd_taps[16] = {0};
    Eye2DResult rd_eye;

    // Stage 5: Write Training (Per-Bit Deskew + 2D Write Eye)
    uint8_t     wr_pbd_taps[16] = {0};
    Eye2DResult wr_eye_byte0;
    Eye2DResult wr_eye_byte1;

    // Stage 6: DCA & Periodic VT Tracking
    uint8_t  dca_code_l = 8;
    uint8_t  dca_code_u = 8;
    uint16_t base_wck2dqi_cnt = 0;
    uint16_t base_wck2dqo_cnt = 0;
    int8_t   track_wr_offset = 0;
    int8_t   track_rd_offset = 0;
};

// =============================================================================
// Hardware Pin / Cycle Abstraction (Bound by ddr_cosim.cpp to Vlpddr5_phy_top)
// =============================================================================
struct PhyPinOps {
    std::function<void(uint32_t cycles)> tick;

    // Protocol Commands
    std::function<void(uint8_t addr, uint8_t data)> mrw;
    std::function<uint8_t(uint8_t addr)>            mrr;
    std::function<void(uint8_t op)>                 mpc;
    std::function<void(uint16_t data, uint8_t dmi)> wr_fifo;
    std::function<uint16_t(bool *valid)>            rd_fifo;
    std::function<uint16_t(uint8_t ca_pattern)>     cbt_pulse;

    // PHY Delay Line & Slicer Knobs
    std::function<void(uint8_t tap)>              set_ca_tap;
    std::function<void(uint8_t tap)>              set_wck_tap;
    std::function<void(uint8_t tap)>              set_dq_tx_tap;
    std::function<void(uint8_t tap)>              set_rdqs_gate_tap;
    std::function<void(uint8_t tap)>              set_rdqs_rx_tap;
    std::function<void(uint8_t vref)>             set_host_rx_vref;
    std::function<void(uint8_t bit, uint8_t tap)> set_tx_pbd;
    std::function<void(uint8_t bit, uint8_t tap)> set_rx_pbd;

    // Status & Handshake
    std::function<void(bool active)> set_dfi_init_start;
    std::function<void(bool done)>   set_trn_done;
    std::function<bool()>            get_zq_calibrated;
    std::function<uint16_t()>        get_phy_rd_data;

    std::function<void(uint16_t data, uint8_t dmi)>            ctrl_wr_fifo;
    std::function<uint16_t(uint8_t *dmi_out, bool *valid_out)> ctrl_rd_fifo;
};

// =============================================================================
// 6-Stage LPDDR5 Training Engine
// =============================================================================
class Lpddr5TrainingCtrl {
  public:
    explicit Lpddr5TrainingCtrl(PhyPinOps ops);

    // Executes requested stages in strict JEDEC dependency order
    bool RunTraining(uint32_t stage_mask = STAGE_ALL);

    // Runtime periodic oscillator check (call from cosim loop on thermal update)
    void RunPeriodicTracking();

    // Mission-mode WR_FIFO / RD_FIFO loopback helpers
    void     WriteFifo(uint32_t wr_word);
    uint32_t ReadFifo();

    // Direct Mode Register Read/Write helpers (MA[6:0] -> OP[7:0])
    void MRW(uint8_t addr, uint8_t data)
    {
        if (ops_.mrw) {
            ops_.mrw(addr, data);
        }
    }

    uint8_t MRR(uint8_t addr)
    {
        return ops_.mrr ? ops_.mrr(addr) : 0x00U;
    }

    void Tick(uint32_t cycles = 1U)
    {
        if (ops_.tick) {
            ops_.tick(cycles);
        }
    }

    const Lpddr5TrainResults &results() const
    {
        return results_;
    }

  private:
    bool Stage1_ZqCalibration();
    bool Stage2_CommandBusTraining();
    bool Stage3_Wck2CkLeveling();
    bool Stage4_ReadTraining();
    bool Stage5_WriteTraining();
    bool Stage6_DcaAndOscInit();

    // 2D Shmoo Helper: finds centroid (best tap & VREF) from a pass/fail bitmap
    static Eye2DResult Analyze2DEye(const uint8_t pass_grid[128][64], uint8_t vref_min, uint8_t vref_max, uint8_t tap_min, uint8_t tap_max);

    PhyPinOps          ops_;
    Lpddr5TrainResults results_;
};

} // namespace ddr_sim
