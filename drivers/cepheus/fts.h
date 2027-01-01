#ifndef CEPHEUS_FTS_H
#define CEPHEUS_FTS_H
#include <stdint.h>

struct cepheus_contact {
    uint16_t x, y;
    uint8_t slot, event;
};

/* ST FTS F1 FIFO entry. Release events identify a slot only. */
static inline int cepheus_fts_decode(const uint8_t *p, unsigned length,
                                     struct cepheus_contact *out)
{
    if (!p || !out || length != 8 || p[0] < 3 || p[0] > 5)
        return 0;
    unsigned slot = p[1] & 15;
    if (slot >= 10)
        return 0;
    unsigned x = 0, y = 0;
    if (p[0] != 4) {
        x = (p[2] << 4) | (p[4] >> 4);
        y = (p[3] << 4) | (p[4] & 15);
        if (x > 1080 || y > 2340)
            return 0;
    }
    out->x = (uint16_t)(x == 1080 ? 1079 : x);
    out->y = (uint16_t)(y == 2340 ? 2339 : y);
    out->slot = (uint8_t)slot;
    out->event = p[0];
    return 1;
}
#endif
