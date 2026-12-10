#include <stdint.h>

#include "ddr_sim.h"
#include "ddr_sim_ddr4.h"
#include "log.h"
#include "log_marker.h"

/*
 * Note that writes to DDR_CTRL_REG and DDR_CONFIG_REG are trigger events (see sim/ddr/ddr_cosim.cpp)
 */
int ddr4_training(uint32_t corner_profile, int16_t ambient_c)
{
    int rc = 0;

    const uint32_t config = DDR_CFG_PROCESS_CORNER(corner_profile) | DDR_CFG_MEM(MEM_TYPE_DDR4 | DDR_CFG_MBOX_SIZE(sizeof(DdrMboxDdr4) / sizeof(uint32_t)));
    // Select process corner profile & ring doorbell
    DDR_MBOX->config = config | DDR_CFG_TEMP(ambient_c);
    LOG_DDR_DEBUG("CONFIG ACK received.");
    DDR_MBOX->ctrl = DDR_CTRL_START_TRAIN;
    LOG_DDR_DEBUG("CTRL ACK received.");

    // Poll STATUS until BUSY clears (with timeout safeguard)
    uint32_t status = 0;
    uint32_t polls = 0;
    do {
        status = DDR_MBOX->status;
        polls++;
        if (polls == 1U) {
            LOG_DDR_DEBUG("First STATUS read = 0x%08lx", (unsigned long)status);
        }
    } while (((status & DDR_STATUS_BUSY) != 0U) && (polls < POLLS_TIMEOUT));

    if (polls >= POLLS_TIMEOUT) {
        rc = -1;
        LOG_DDR_ERROR("Timeout waiting for DRAM training");
        goto exit;
    }

    LOG_DDR_DEBUG("Poll finished after %lu reads (status=0x%08lx)", (unsigned long)polls, (unsigned long)status);

    if (((status & DDR_STATUS_TRAIN_ERR) != 0U) ||
        ((status & DDR_STATUS_TRAIN_DONE) == 0U)) {
        rc = -2;
        LOG_DDR_ERROR("DRAM Training error (status=0x%08lx)", (unsigned long)status);
        goto exit;
    }

    // Read calibrated telemetry
    uint32_t mdl_taps = DDR_MBOX->telem[TELEM_MDL];
    uint32_t vref_dqs = DDR_MBOX->telem[TELEM_VREF_DQS];
    uint32_t zq_codes = DDR_MBOX->telem[TELEM_ZQ];
    uint32_t eye_info = DDR_MBOX->telem[TELEM_EYE];

    LOG_DDR_INFO("DRAM Training Done: MDL=%lu taps, Vref=%lu, DQS_tap=%lu, "
                 "ZQ_PU=%lu, ZQ_PD=%lu, Eye=%lux%lu",
                 (unsigned long)mdl_taps, (unsigned long)((vref_dqs >> 8) & 0xFFU), (unsigned long)(vref_dqs & 0xFFU), (unsigned long)((zq_codes >> 8) & 0xFFU), (unsigned long)(zq_codes & 0xFFU), (unsigned long)((eye_info >> 16) & 0xFFFFU), (unsigned long)(eye_info & 0xFFFFU));
exit:
    return rc;
}
