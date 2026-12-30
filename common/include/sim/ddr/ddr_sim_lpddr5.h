#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// DDR Mailbox Control Commands (DDR_CTRL_REG @ +0x00)
// Command bits are self-clearing triggers, except DDR_CTRL_RUN_PERIODIC_TRACK which is a persistent enable bit
#define DDR_CTRL_RUN_PERIODIC_TRACK (1u << 1) /* 0x02: Manual VT oscillator update */
#define DDR_CTRL_SOFT_RESET (1u << 2)         /* 0x04: Reset PHY + DRAM model */
#define DDR_CTRL_FIFO_WRITE_TRIG (1u << 3)    /* 0x08: Mission-mode WR_FIFO push */
#define DDR_CTRL_FIFO_READ_TRIG (1u << 4)     /* 0x10: Mission-mode RD_FIFO pop */
#define DDR_CTRL_ZQ_CAL_START (1u << 5)       /* 0x20: Command-based MPC ZQCAL START (0x08) */
#define DDR_CTRL_ZQ_CAL_LATCH (1u << 6)       /* 0x40: Command-based MPC ZQCAL LATCH (0x09) */

// DDR_STATUS Register Bits
#define DDR_STATUS_ZQ_CALIBRATED (1u << 3)
#define DDR_STATUS_RDQS_GATE_LOCKED (1u << 4)

// Training Stage Bitmask
#define DDR_STAGE_ZQ_CAL (1u << 0)
#define DDR_STAGE_CBT (1u << 1)
#define DDR_STAGE_WCK2CK (1u << 2)
#define DDR_STAGE_READ_EYE (1u << 3)
#define DDR_STAGE_WRITE_EYE (1u << 4)
#define DDR_STAGE_DCA_TRACKING (1u << 5)
#define DDR_STAGE_ALL 0x0000003Fu

enum TrainStageMask : uint32_t {
    STAGE_ZQ_CAL = DDR_STAGE_ZQ_CAL,
    STAGE_CBT = DDR_STAGE_CBT,
    STAGE_WCK2CK = DDR_STAGE_WCK2CK,
    STAGE_READ_EYE = DDR_STAGE_READ_EYE,
    STAGE_WRITE_EYE = DDR_STAGE_WRITE_EYE,
    STAGE_DCA_TRACKING = DDR_STAGE_DCA_TRACKING,
    STAGE_ALL = DDR_STAGE_ALL
};

// Shared 2D Eye & Training Telemetry Layout (POD C/C++ ABI)
typedef struct {
    uint8_t passed;
    uint8_t center_tap;
    uint8_t center_vref;
    uint8_t eye_width;
    uint8_t eye_height;
    uint8_t reserved[3];
} ddr_eye_2d_info_t;

static_assert(sizeof(ddr_eye_2d_info_t) == 8, "DDR LPDDR5 eye info struct size mismatch");

typedef struct {
    // 0x000: Control, Status & Stage Masks
    uint32_t ctrl;             // RW: DDR_CTRL_* triggers
    uint32_t status;           // RO: DDR_STATUS_* flags
    uint32_t config;           // RW: DDR_CONFIG_* fields
    uint32_t dirty_bm;         // RW: DDR_DIRTY_* bitmap
    uint32_t stage_mask;       // RW: DDR_STAGE_* enable mask
    uint32_t completed_stages; // RO: Bitmask of passed stages
    uint32_t failed_stages;    // RO: Bitmask of failed stages

    // 0x014: PVT & Channel Impairment Injection (from FreeRTOS Thermal Sim)
    int32_t  volt_delta_mv; // RW: Voltage droop (-50..+50 mV)
    int32_t  injected_dcd;  // RW: WCK duty-cycle distortion
    uint32_t auto_vt_track; // RW: 1 = auto-run oscillator on PVT write

    // 0x024: Mission-Mode FIFO Test Access
    uint32_t fifo_wr_data; // RW: 16-bit DQ + [17:16] DMI
    uint32_t fifo_rd_data; // RO: 16-bit DQ + [17:16] DMI + [31] valid

    // 0x02C: Trained Centers & Margins
    ddr_eye_2d_info_t ca_eye;       // 0x02C
    ddr_eye_2d_info_t rd_eye;       // 0x034
    ddr_eye_2d_info_t wr_eye_byte0; // 0x03C
    ddr_eye_2d_info_t wr_eye_byte1; // 0x044

    // 0x04C: Scalar Training & Oscillator Telemetry
    uint8_t wck_center_tap;
    uint8_t rdqs_gate_tap;
    uint8_t dca_code_l;
    uint8_t dca_code_u;

    uint16_t base_wck2dqi_cnt;
    uint16_t base_wck2dqo_cnt;
    uint16_t cur_wck2dqi_cnt;
    uint16_t cur_wck2dqo_cnt;

    int8_t  track_wr_offset;
    int8_t  track_rd_offset;
    uint8_t reserved[2];

    // 0x05C: Per-Bit Deskew Taps (16 bits)
    uint8_t rd_pbd_taps[16];
    uint8_t wr_pbd_taps[16];
} DdrMboxLpddr5;

static_assert(sizeof(DdrMboxLpddr5) % 8 == 0, "DDR LPDDR5 mailbox must be 8-byte aligned");
static_assert(sizeof(DdrMboxLpddr5) == sizeof(DdrMbox), "DDR LPDDR5 mailbox struct size mismatch");

#ifndef DDR_SIM_HOST
#define DDR_MBOX ((volatile DdrMboxLpddr5 *)DDR_MBOX_BASE)
#endif

#ifdef __cplusplus
}
#endif
