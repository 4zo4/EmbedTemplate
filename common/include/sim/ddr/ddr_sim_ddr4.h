#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// DDR Mailbox Control Commands (DDR_CTRL_REG @ +0x00)
#define DDR_CTRL_SELF_REFRESH_EN (1U << 1) /* 0x02: Enter low-power Self-Refresh (SRE, CKE=0) */
#define DDR_CTRL_SELF_REFRESH_EX (0x03U)   /* 0x03: Exit Self-Refresh (SRX, CKE=1 + tXSR) */
#define DDR_CTRL_VT_TRACK_TICK (1U << 2)   /* 0x04: Run runtime Voltage/Temperature drift update */
#define DDR_CTRL_ZQ_SHORT (0x05U)          /* 0x05: Issue JEDEC ZQCS (ZQ Calibration Short) */
#define DDR_CTRL_ZQ_LONG (0x06U)           /* 0x06: Issue JEDEC ZQCL (ZQ Calibration Long) */
#define DDR_CTRL_REFRESH_BURST (0x07U)     /* 0x07: Trigger manual All-Bank Auto-Refresh (REFab) */
#define DDR_CTRL_SOFT_RESET (1U << 3)      /* 0x08: Reset PHY state & take DRAM offline */

// DDR Mailbox Status Flags (DDR_STATUS_REG @ +0x04, Read-Only)
#define DDR_STATUS_BUSY (1U << 0)         /* 0x01: Command execution in progress */
#define DDR_STATUS_TRAIN_DONE (1U << 1)   /* 0x02: PHY trained & AXI data plane active */
#define DDR_STATUS_TRAIN_ERR (1U << 2)    /* 0x04: Training or JEDEC init failed */
#define DDR_STATUS_SELF_REFRESH (1U << 3) /* 0x08: DRAM currently in Self-Refresh (CKE=0) */
#define DDR_STATUS_VT_UPDATED (1U << 4)   /* 0x10: Last VT tick adjusted SDL delay taps */

#define DDR_TELEM_SIZE (8U) // 8 x 32-bit telemetry words (MDL, VREF_DQS, ZQ, EYE)

// DDR4 Simulation Host Mailbox State Model
typedef struct {
    uint32_t ctrl;                  // Doorbell Register (DDR_CTRL_REG @ +0x00)
    uint32_t status;                // Status Register (DDR_STATUS_REG @ +0x04)
    uint32_t config;                // Configuration Register (DDR_CONFIG_REG @ +0x08)
    uint32_t dirty_bm;              // Dirty Bitmask Register (DDR_DIRTY_REG @ +0x0C)
    uint32_t telem[DDR_TELEM_SIZE]; // 32-bit telemetry words (MDL/VREF_DQS/ZQ/EYE)
    uint32_t pad[DDR_DATA_SIZE - DDR_TELEM_SIZE];
} DdrMboxDdr4;

static_assert(sizeof(DdrMboxDdr4) == sizeof(DdrMbox), "DDR DDR4 mailbox struct size mismatch");

// QEMU Guest Firmware MMIO Accessors
#ifndef DDR_SIM_HOST
#define DDR_MBOX ((volatile DdrMboxDdr4 *)DDR_MBOX_BASE)
enum {
    TELEM_MDL,
    TELEM_VREF_DQS,
    TELEM_ZQ,
    TELEM_EYE,
};
#endif // !DDR_SIM_HOST

#ifdef __cplusplus
}
#endif
