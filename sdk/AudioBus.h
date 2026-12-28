/* SPDX-License-Identifier: Apache-2.0 OR GPL-2.0-only
 * Local SPSC ABI for the emulator and the native render callback.
 * One writer per cursor. Only publish complete four-channel frames. */
#pragma once
#include <stdint.h>
#define MPE_CAPACITY 16384u
#define MPE_MAGIC 0x4f470601u
#define MPE_GET(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define MPE_SET(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)
typedef struct MPEAudioBus {
    uint32_t magic;
    uint32_t write_index;
    uint64_t frames, packets, lost, last_us, max_gap_us, signal_us;
    uint32_t peaks[4];
    uint64_t armed_us, first_usb, first_hid;
    uint32_t level;
    uint8_t pad[36];
    uint32_t read_index, enabled;
    uint8_t pad2[64];
    int32_t pcm[MPE_CAPACITY][4];
} MPEAudioBus;

static inline void mpe_publish(MPEAudioBus *bus, const int32_t (*pcm)[4], uint32_t n, uint64_t now)
{
    uint64_t last = MPE_GET(bus->last_us);
    uint32_t peak[4] = {0};
    uint32_t w = MPE_GET(bus->write_index);
    uint32_t room = MPE_CAPACITY - (w - MPE_GET(bus->read_index));
    uint32_t count = MPE_GET(bus->enabled) ? (n < room ? n : room) : 0;
    for (uint32_t i = 0; i < n; ++i) {
        for (int c = 0; c < 4; ++c) {
            int32_t v = pcm[i][c];
            uint32_t level = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
            if (level > peak[c]) peak[c] = level;
            if (i < count) bus->pcm[(w+i) % MPE_CAPACITY][c] = v;
        }
    }
    for (int c = 0; c < 4; ++c) {
        if (peak[c] > MPE_GET(bus->peaks[c])) MPE_SET(bus->peaks[c],peak[c]);
    }
    MPE_SET(bus->level, peak[0]>peak[1]?peak[0]:peak[1]);
    if (peak[0] || peak[1]) {
        MPE_SET(bus->signal_us,now);
        uint64_t armed = MPE_GET(bus->armed_us);
        if (armed && now > armed && !MPE_GET(bus->first_usb)) MPE_SET(bus->first_usb,now-armed);
    }
    if (last && now > last && now-last > MPE_GET(bus->max_gap_us)) MPE_SET(bus->max_gap_us,now-last);
    MPE_SET(bus->last_us,now);
    MPE_SET(bus->packets,MPE_GET(bus->packets)+1);
    MPE_SET(bus->frames,MPE_GET(bus->frames)+n);
    if (count < n && MPE_GET(bus->enabled)) MPE_SET(bus->lost,MPE_GET(bus->lost)+n-count);
    if (count) MPE_SET(bus->write_index,w+count);
}
