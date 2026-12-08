#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Mailbox Register Offsets (relative to DDR_MBOX_OFFSET)
#define DDR_CTRL_REG (0x00U)
#define DDR_STATUS_REG (0x04U)
#define DDR_CONFIG_REG (0x08U)
#define DDR_TELEM_BASE_REG (0x10U)
#define DDR_TELEM_MDL_REG (0x10U)
#define DDR_TELEM_VREF_DQS_REG (0x14U)
#define DDR_TELEM_ZQ_REG (0x18U)
#define DDR_TELEM_EYE_REG (0x1CU)
#define DDR_TELEM_END_REG (0x30U)
#define DDR_TELEM_SIZE ((DDR_TELEM_END_REG - DDR_TELEM_BASE_REG) >> 2) // size in 32-bit words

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

#define DDR_CFG_TEMP_DELTA_SHIFT (8U)
#define DDR_CFG_TEMP_DELTA_MASK (0xFF00U)
#define DDR_CFG_SET_TEMP_DELTA(c) (((uint32_t)((int8_t)(c))) << DDR_CFG_TEMP_DELTA_SHIFT)
#define DDR_CFG_GET_TEMP_DELTA(reg) ((int8_t)(((reg) & DDR_CFG_TEMP_DELTA_MASK) >> DDR_CFG_TEMP_DELTA_SHIFT))

// DDR4 Simulation Host Mailbox State Model
typedef struct {
    uint32_t ctrl;                  // Doorbell Register (DDR_CTRL_REG @ +0x00)
    uint32_t status;                // Status Register (DDR_STATUS_REG @ +0x04)
    uint32_t config;                // Configuration Register (DDR_CONFIG_REG @ +0x08)
    uint32_t telem[DDR_TELEM_SIZE]; // 32-bit telemetry words (MDL/VREF_DQS/ZQ/EYE)
} DdrMboxDdr4;

static_assert(sizeof(DdrMboxDdr4) <= sizeof(DdrMbox), "DDR DDR4 mailbox struct size mismatch");

// QEMU Guest Firmware MMIO Accessors
#ifndef DDR_SIM_HOST
#define DDR_MBOX ((volatile DdrMboxDdr4 *)DDR_MBOX_BASE)
#define TELEM_MDL (0U)
#define TELEM_VREF_DQS (1U)
#define TELEM_ZQ (2U)
#define TELEM_EYE (3U)
#endif // !DDR_SIM_HOST

#ifdef __cplusplus
}
#endif
