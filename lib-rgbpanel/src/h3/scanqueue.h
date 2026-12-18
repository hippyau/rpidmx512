#pragma once

#include <cstdint>

namespace rgbpanel {
// One producer and one consumer. Each owns one of three buffers. Only
// the middle index is shared. Replacing an unscanned frame is intentional.
class ScanQueue {
   public:
    static constexpr uint32_t kWriter = 0, kReader = 1;
    void Reset() { middle_ = 2; } // before starting the scan core
    bool Pending() const { return (__atomic_load_n(&middle_, __ATOMIC_ACQUIRE) & kReady) != 0; }

    bool Publish(uint32_t& writer) {
        const auto old = __atomic_exchange_n(&middle_, writer | kReady, __ATOMIC_ACQ_REL);
        writer = old & ~kReady;
        return (old & kReady) != 0;
    }

    bool Acquire(uint32_t& reader) {
        // Only the consumer clears kReady. A concurrent publish can only
        // replace the pending frame with a newer, completely encoded frame.
        if (!Pending()) return false;
        reader = __atomic_exchange_n(&middle_, reader, __ATOMIC_ACQ_REL) & ~kReady;
        return true;
    }

   private:
    static constexpr uint32_t kReady = 4;
    static_assert(__atomic_always_lock_free(sizeof(uint32_t), nullptr));
    uint32_t middle_{2};
};
} // namespace rgbpanel
