#include <array>
#include <cassert>
#include <cstdint>
#include <thread>

#include "rxring.h"
#include "scanqueue.h"

int main() {
    using namespace emac::eth;
    static CoherentRegion ring{};
    uint32_t errors = 0;
    ring.rx_currdescnum = CONFIG_RX_DESCR_NUM - 1;
    auto& last = ring.rx_chain[CONFIG_RX_DESCR_NUM - 1];
    last.status = kDmaOwned;
    assert(ReceiveLength(ring, errors) == 0 && errors == 0);
    last.status = 63U << 16;
    ring.rx_chain[0].status = (CONFIG_ETH_RXSIZE + 1U) << 16;
    ring.rx_chain[1].status = 64U << 16;
    assert(ReceiveLength(ring, errors) == 0 && last.status == kDmaOwned);
    assert(ring.rx_currdescnum == 0);
    assert(ReceiveLength(ring, errors) == 0 && errors == 2);
    assert(ReceiveLength(ring, errors) == 64 && ring.rx_currdescnum == 1);
    ReleaseRx(ring);
    assert(ring.rx_chain[1].status == kDmaOwned && ring.rx_currdescnum == 2);

    rgbpanel::ScanQueue queue;
    uint32_t write = queue.kWriter, read = queue.kReader;
    assert(!queue.Acquire(read));
    assert(!queue.Publish(write));
    assert(queue.Publish(write));
    assert(queue.Acquire(read) && read == 2 && write == 0);
    assert(!queue.Pending());

    constexpr unsigned count = 200000;
    std::array<std::array<unsigned, 128>, 3> buffers{};
    unsigned replaced = 0, shown = 0;
    std::thread producer([&] {
        for (unsigned n = 1; n <= count; ++n) {
            buffers[write].fill(n);
            if (queue.Publish(write)) ++replaced;
        }
    });
    unsigned previous = 0;
    while (previous != count) {
        if (!queue.Acquire(read)) {
            std::this_thread::yield();
            continue;
        }
        ++shown;
        const auto n = buffers[read][0];
        assert(n > previous);
        for (auto value : buffers[read]) assert(value == n);
        previous = n;
    }
    producer.join();
    assert(shown + replaced == count);
}
