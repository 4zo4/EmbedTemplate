#pragma once

#define EVT_DDR_START_TRAIN (1U << 0) // start DDR training event
#define EVT_DDR_CTRL_UPDATE (1U << 1) // DDR control update event
#define EVT_DDR_CFG_UPDATE (1U << 2)  // DDR configuration update event
#define EVT_DDR_DATA_UPDATE (1U << 3) // Data update event

template <typename TargetMbox, typename TrainFn>
int dispatch_handler(DdrMbox &mbox, TrainFn &&train_fn)
{
    static_assert(sizeof(TargetMbox) <= sizeof(DdrMbox), "TargetMbox exceeds DdrMbox size");
    static_assert(std::is_trivially_copyable_v<TargetMbox>, "TargetMbox must be trivially copyable");

    TargetMbox typed_mbox{};
    std::memcpy(&typed_mbox, &mbox, sizeof(TargetMbox));

    int rc = train_fn(typed_mbox);

    std::memcpy(&mbox, &typed_mbox, sizeof(TargetMbox));
    return rc;
}
