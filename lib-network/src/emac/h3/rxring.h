#pragma once

#include "emac.h"

namespace emac::eth {
inline constexpr uint32_t kDmaOwned = 1U << 31;

inline void RxBarrier() {
#ifdef __arm__
    asm volatile("dmb sy" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

inline void ReleaseRx(CoherentRegion& ring) {
    const auto index = ring.rx_currdescnum;
    volatile auto& desc = ring.rx_chain[index];
    RxBarrier(); // finish reading the payload before returning it to EMAC
    desc.status = kDmaOwned;
    ring.rx_currdescnum = index + 1 == CONFIG_RX_DESCR_NUM ? 0 : index + 1;
}

inline uint32_t ReceiveLength(CoherentRegion& ring, uint32_t& errors) {
    const volatile auto& desc = ring.rx_chain[ring.rx_currdescnum];
    const uint32_t status = desc.status;
    if (status & kDmaOwned) return 0;
    RxBarrier();
    const auto length = (status >> 16) & 0x3FFF;
    if (length >= 64 && length <= CONFIG_ETH_RXSIZE) return length;
    // Recv returning zero bypasses the normal protocol FreePkt path.
    // Advance here so the next network poll can make progress.
    ++errors;
    ReleaseRx(ring);
    return 0;
}
} // namespace emac::eth
