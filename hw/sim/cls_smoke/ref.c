// The reference model's answer for the smoke test: cls(colour), flip, and
// write the frame. ref_cls <colour> <out.frames>
#include <stdio.h>
#include <stdlib.h>

#include "pf8ref.h"

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    static pf8ref g;
    static uint8_t frame[128 * 128];
    pf8ref_init(&g);
    pf8ref_write(&g, PF8G_CMD_HEADER(PF8G_OP_CLS, 0, atoi(argv[1]) & 0x0F));
    pf8ref_write(&g, PF8G_CMD_HEADER(PF8G_OP_FLIP, 0, 0));
    pf8ref_frame(&g, frame);
    FILE *f = fopen(argv[2], "wb");
    if (!f || fwrite(frame, 1, sizeof frame, f) != sizeof frame) return 1;
    fclose(f);
    return 0;
}
