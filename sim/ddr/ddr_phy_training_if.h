#pragma once

#define EVT_DDR_START_TRAIN (1U << 0) // start DDR training event
#define EVT_DDR_CTRL_UPDATE (1U << 1) // DDR control update event
#define EVT_DDR_CFG_UPDATE (1U << 2)  // DDR configuration update event

template <typename TargetMbox, typename EntryFn>
int dispatch_handler(DdrMbox &mbox, EntryFn &&target_entry_fn)
{
    static_assert(sizeof(TargetMbox) <= sizeof(DdrMbox), "TargetMbox exceeds DdrMbox size");
    static_assert(std::is_trivially_copyable_v<TargetMbox>, "TargetMbox must be trivially copyable");

    TargetMbox typed_mbox{};
    std::memcpy(&typed_mbox, &mbox, sizeof(TargetMbox));

    int rc = target_entry_fn(typed_mbox);

    std::memcpy(&mbox, &typed_mbox, sizeof(TargetMbox));
    return rc;
}
