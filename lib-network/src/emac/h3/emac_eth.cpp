/**
 * @file emac_eth.cpp
 *
 */
/* Copyright (C) 2018-2026 by Arjan van Vught mailto:info@gd32-dmx.org
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:

 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.

 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#pragma GCC push_options
#pragma GCC optimize("O2")
#pragma GCC optimize("no-tree-loop-distribute-patterns")

#include <cstdint>

#include "h3.h"
#include "rxring.h"
#include "emac/emac_debug.h"
#include "emac_counters.h"
#include "firmware/debug/debug_dump.h"

namespace emac::eth::globals {
struct Counters counter;
} // namespace emac::eth::globals

extern struct CoherentRegion* p_coherent_region;

namespace emac::eth {
__attribute__((hot)) uint32_t Recv(uint8_t** packetp) {
    auto& ring = *p_coherent_region;
    const auto length = ReceiveLength(ring, globals::counter.received_error);
    if (length == 0) return 0;
    *packetp = reinterpret_cast<uint8_t*>(ring.rx_chain[ring.rx_currdescnum].buf_addr);
    debug::Dump(reinterpret_cast<void*>(*packetp), static_cast<uint16_t>(length));
    ++globals::counter.received;
    return length;
}

void FreePkt() {
    ReleaseRx(*p_coherent_region);
}

uint8_t* SendGetDmaBuffer() {
    const auto kDescNum = p_coherent_region->tx_currdescnum;
    auto* desc_p = &p_coherent_region->tx_chain[kDescNum];

    /* Mandatory undocumented bit */
    desc_p->st |= (1U << 24);

    return reinterpret_cast<uint8_t*>(desc_p->buf_addr);
}

void Send(uint32_t length) {
    auto desc_num = p_coherent_region->tx_currdescnum;
    auto* desc_p = &p_coherent_region->tx_chain[desc_num];

    desc_p->st = length;

    /* frame end */
    desc_p->st |= (1U << 30);
    desc_p->st |= (1U << 31);

    /*frame begin */
    desc_p->st |= (1U << 29);
    desc_p->status = (1U << 31);

    /* Move to next Descriptor and wrap around */
    if (++desc_num >= CONFIG_TX_DESCR_NUM) {
        desc_num = 0;
    }

    p_coherent_region->tx_currdescnum = desc_num;

    /* Start the DMA */
    uint32_t value = H3_EMAC->TX_CTL1;
    value |= (1U << 31); /* mandatory */
    value |= (1U << 30); /* mandatory */
    H3_EMAC->TX_CTL1 = value;
	
	emac::eth::globals::counter.sent++;
}

void Send(void* buffer, uint32_t length) {
    auto* dst = SendGetDmaBuffer();

    h3_memcpy(dst, buffer, length);
    debug::Dump(dst, length);

    Send(length);
}
} // namespace emac::eth
#pragma GCC pop_options
