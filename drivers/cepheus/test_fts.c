#include "fts.h"
#include <assert.h>

int main(void)
{
    struct cepheus_contact c;
    uint8_t p[8] = {3, 0x21, 0x43, 0x92, 0x84};
    assert(cepheus_fts_decode(p, 8, &c));
    assert(c.x == 1079 && c.y == 2339 && c.slot == 1);
    p[0] = 5;
    p[2] = 1;
    p[3] = 2;
    assert(cepheus_fts_decode(p, 8, &c) && c.x == 24 && c.y == 36);
    p[2] = 255;
    assert(!cepheus_fts_decode(p, 8, &c));
    p[0] = 4;
    assert(cepheus_fts_decode(p, 8, &c) && c.event == 4 && c.slot == 1);
    assert(!cepheus_fts_decode(p, 7, &c));
    p[0] = 0;
    assert(!cepheus_fts_decode(p, 8, &c));
}
