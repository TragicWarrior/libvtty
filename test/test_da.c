/*
    Device-attribute replies (headless, NOPTY | NOCURSES).

    Pins:
      - CSI c and CSI 0 c answer with the primary DA, and nothing else
      - CSI > c and CSI > 0 c answer with the secondary DA
      - the two replies tmux sends at startup stay distinct and contain
        no NUL (sizeof used to count the terminator; a 0x00 is Ctrl-Space)
      - CSI > 1 c, CSI = c, CSI ? c, and an echoed primary reply get no
        answer and paint nothing
      - XTVERSION, OSC 10/11, and the theme DSR also get no answer
      - VT100 uses the VT100 primary reply and the same secondary reply
      - LINUX answers neither
      - a plain character still paints

    The reply is captured from a pipe installed as pty_fd.  vtty_create
    with NOPTY calls fcntl on fd 0; the saved stdin flags are put back.

    Build: cmake -DBUILD_TESTS=ON . && make test_da
*/

#ifndef _XOPEN_SOURCE_EXTENDED
#define _XOPEN_SOURCE_EXTENDED
#endif

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>

#include "vtty.h"
#include "vtty_private.h"

static int  failures = 0;
static int  reply_rd = -1;
static int  reply_wr = -1;

#define CHECK(_cond, ...)                                   \
            do                                              \
            {                                               \
                if(!(_cond))                                \
                {                                           \
                    fprintf(stderr, "FAIL: " __VA_ARGS__);  \
                    fprintf(stderr, "\n");                  \
                    failures++;                             \
                }                                           \
            }                                               \
            while(0)

#define CELL(_vt, _c) \
            ((_vt)->vtty_desc[VTTY_BUF_STANDARD].cells[0][(_c)])

static void
R(vtty_t *vt, const char *s)
{
    vtty_render(vt, (char *)s, (int)strlen(s));
}

static void
close_pipe(void)
{
    if(reply_rd >= 0) close(reply_rd);
    if(reply_wr >= 0) close(reply_wr);
    reply_rd = -1;
    reply_wr = -1;
}

static vtty_t *
open_vt(uint32_t flags)
{
    vtty_t      *vt;
    int         saved;
    int         fds[2];

    close_pipe();

    saved = fcntl(STDIN_FILENO, F_GETFL);

    if(pipe(fds) != 0)
    {
        perror("pipe");
        exit(1);
    }

    if(fcntl(fds[0], F_SETFL, O_NONBLOCK) != 0)
    {
        perror("fcntl");
        exit(1);
    }

    vt = vtty_create(80, 24, flags | VTTY_FLAG_NOPTY | VTTY_FLAG_NOCURSES);

    if(saved != -1)
        fcntl(STDIN_FILENO, F_SETFL, saved);

    if(vt == NULL)
    {
        fprintf(stderr, "vtty_create failed\n");
        exit(1);
    }

    /* NOPTY leaves pty_fd at 0.  Replies must land on the pipe. */
    vt->pty_fd = fds[1];
    reply_rd = fds[0];
    reply_wr = fds[1];

    return vt;
}

static void
close_vt(vtty_t *vt)
{
    close_pipe();
    vtty_destroy(vt);
}

static int
grab(unsigned char *out, int cap)
{
    int         got = 0;

    while(got < cap)
    {
        ssize_t n = read(reply_rd, out + got, (size_t)(cap - got));

        if(n < 0)
        {
            if(errno == EINTR) continue;
            if(errno == EAGAIN || errno == EWOULDBLOCK) break;
            return -1;
        }

        if(n == 0) break;
        got += (int)n;
    }

    return got;
}

static void
show_bytes(const char *name, const unsigned char *b, int n)
{
    int         i;

    fprintf(stderr, "  %s (%d):", name, n);

    for(i = 0; i < n; i++)
    {
        if(b[i] == 0x1b) fprintf(stderr, " ESC");
        else if(b[i] == 0) fprintf(stderr, " NUL");
        else if(b[i] >= 32 && b[i] < 127) fprintf(stderr, " %c", b[i]);
        else fprintf(stderr, " %02x", b[i]);
    }

    fprintf(stderr, "\n");
}

static int
row0_blank(vtty_t *vt)
{
    int         c;
    int         cols;

    cols = vt->vtty_desc[VTTY_BUF_STANDARD].cols;

    for(c = 0; c < cols; c++)
        if(CELL(vt, c).wch[0] != L' ') return 0;

    return 1;
}

/*
    Feed one sequence.  want == NULL means no reply bytes.  paint == 0
    means the first row stays blank and the cursor stays home; otherwise
    that character is painted at column 0 and the cursor advances.
*/
static void
feed(vtty_t *vt, const char *name, const char *seq, const char *want,
    wchar_t paint)
{
    unsigned char   buf[64];
    int             got;
    int             want_n;
    int             col;
    int             row;
    int             match;

    R(vt, seq);
    got = grab(buf, (int)sizeof(buf));

    if(want == NULL)
    {
        if(got != 0) show_bytes(name, buf, got);
        CHECK(got == 0, "%s: %d reply byte(s), want none", name, got);
    }
    else
    {
        want_n = (int)strlen(want);
        match = (got == want_n && memcmp(buf, want, (size_t)want_n) == 0);

        if(!match)
        {
            show_bytes(name, buf, got);
            show_bytes("want", (const unsigned char *)want, want_n);
        }

        CHECK(match, "%s: reply does not match", name);
        CHECK(memchr(buf, 0, (size_t)got) == NULL, "%s: reply contains NUL",
            name);
    }

    vtty_get_cursor_position(vt, &col, &row);

    if(paint == 0)
    {
        CHECK(row0_blank(vt), "%s: screen was painted", name);
        CHECK(row == 0 && col == 0, "%s: cursor at %d,%d, want 0,0",
            name, row, col);
    }
    else
    {
        CHECK(CELL(vt, 0).wch[0] == paint, "%s: cell is %lc, want %lc",
            name, (wint_t)CELL(vt, 0).wch[0], (wint_t)paint);
        CHECK(row == 0 && col == 1, "%s: cursor at %d,%d, want 0,1",
            name, row, col);
    }
}

int
main(void)
{
    vtty_t      *vt;
    int         stdin_flags;
    const char  *primary = "\033[?62;0;6c";
    const char  *secondary = "\033[>0;0;0c";
    const char  *vt100 = "\033[?1;2c";
    char        pair[32];

    stdin_flags = fcntl(STDIN_FILENO, F_GETFL);

    vt = open_vt(0);

    feed(vt, "primary CSI c", "\033[c", primary, 0);
    feed(vt, "primary CSI 0 c", "\033[0c", primary, 0);
    feed(vt, "secondary CSI > c", "\033[>c", secondary, 0);
    feed(vt, "secondary CSI > 0 c", "\033[>0c", secondary, 0);

    snprintf(pair, sizeof(pair), "%s%s", primary, secondary);
    feed(vt, "tmux startup pair", "\033[c\033[>c", pair, 0);

    feed(vt, "secondary Ps 1", "\033[>1c", NULL, 0);
    feed(vt, "tertiary CSI = c", "\033[=c", NULL, 0);
    feed(vt, "tertiary CSI = 0 c", "\033[=0c", NULL, 0);
    feed(vt, "private CSI ? c", "\033[?c", NULL, 0);
    feed(vt, "private CSI ? 0 c", "\033[?0c", NULL, 0);
    feed(vt, "echoed primary", "\033[?62;0;6c", NULL, 0);
    feed(vt, "primary Ps 1", "\033[1c", NULL, 0);
    feed(vt, "XTVERSION", "\033[>q", NULL, 0);
    feed(vt, "OSC 10 and 11", "\033]10;?\033\\\033]11;?\033\\", NULL, 0);
    feed(vt, "theme DSR", "\033[?996n", NULL, 0);

    vt->flags |= VTTY_FLAG_VT100;
    feed(vt, "vt100 primary", "\033[c", vt100, 0);
    feed(vt, "vt100 secondary", "\033[>c", secondary, 0);

    vt->flags &= ~VTTY_FLAG_VT100;
    vt->flags |= VTTY_FLAG_LINUX;
    feed(vt, "linux primary", "\033[c", NULL, 0);
    feed(vt, "linux secondary", "\033[>c", NULL, 0);

    vt->flags &= ~VTTY_FLAG_LINUX;
    feed(vt, "plain Z", "Z", NULL, L'Z');

    close_vt(vt);

    CHECK(fcntl(STDIN_FILENO, F_GETFL) == stdin_flags,
        "stdin flags were left changed");

    if(failures)
    {
        fprintf(stderr, "test_da: %d failure(s)\n", failures);
        return 1;
    }

    printf("test_da: ok\n");
    return 0;
}
