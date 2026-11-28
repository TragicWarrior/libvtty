#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

#include "vtty.h"
#include "vtty_private.h"
#include "vtty_osc_DA.h"
#include "strings.h"
#include "vtty_reply.h"

/*
    reply_buf_sz is a byte count for write().  strlen, not sizeof:
    sizeof counts the terminating NUL, and a 0x00 on the pty is
    Ctrl-Space (readline set-mark).
*/
static void
da_send(vtty_t *vtty, const char *reply)
{
    size_t      n;

    n = strlen(reply);
    if(n > sizeof(vtty->reply_buf)) return;

    memset(vtty->reply_buf, 0, sizeof(vtty->reply_buf));
    memcpy(vtty->reply_buf, reply, n);
    vtty->reply_buf_sz = (ssize_t)n;

    vtty_reply_buffer(vtty);
}

int
interpret_osc_DA(vtty_t *vtty, int param[], int pcount, char marker)
{
    int     verb;

    if(pcount == 0) verb = 0;
    else verb = param[0];

    /* the linux console misbehaves on DA replies.  send none. */
    if(vtty->flags & VTTY_FLAG_LINUX) return 0;

    /* Ps other than 0 (or omitted) is not a request. */
    if(verb != 0) return 0;

    /* CSI c / CSI 0 c.  A private marker is a different query. */
    if(marker == 0)
    {
        if(vtty->flags & VTTY_FLAG_VT100)
            da_send(vtty, OSC_DA_REPLY_VT100);
        else
            da_send(vtty, OSC_DA_REPLY_XTERM);

        return 0;
    }

    /*
        CSI > c / CSI > 0 c.  Pp = 0 is VT100.  tmux records that as
        "secondary DA answered" and turns on no extra features.
    */
    if(marker == '>')
    {
        da_send(vtty, OSC_DA2_REPLY);
        return 0;
    }

    /* CSI = c and CSI ? ... c are not answered with the primary reply. */
    return 0;
}

