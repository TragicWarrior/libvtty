#ifndef _VTTY_OSC_DA_
#define _VTTY_OSC_DA_

#include "vtty.h"

/*
    DA (device attributes).  These are CSI replies, kept under the
    historical OSC_DA names.

    Primary:   CSI ? ... c
    Secondary: CSI > Pp ; Pv ; Pc c

    OSC_DA_REPLY_LINUX is not sent.  The LINUX flag returns without
    answering; the linux console misbehaves on DA replies.
*/

#define     OSC_DA_REPLY_XTERM  "\033[?62;0;6c"
//#define     OSC_DA_REPLY_XTERM  "\033[?62;1;6c"

#define     OSC_DA_REPLY_LINUX  "\033[?6c"

#define     OSC_DA_REPLY_VT100  "\033[?1;2c"

/* Pp = 0 (VT100).  Pv and Pc are 0: no firmware version, no cartridge. */
#define     OSC_DA2_REPLY       "\033[>0;0;0c"


int interpret_osc_DA(vtty_t *vtty, int param[], int pcount, char marker);

#endif
