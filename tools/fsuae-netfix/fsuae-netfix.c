/* fsuae-netfix: LD_PRELOAD shim for FS-UAE 3.2.35 on Linux.
 *
 * FS-UAE's thread "slirp-receive" waits up to 500 ms in poll() or a sleep.
 * While its send buffer is more than half full it does not wait for the
 * host's socket at all, and nothing wakes it when the Amiga has taken the
 * data: downloads come in bursts of ~100 KB, two a second (~230 KB/s).
 * Here that thread never waits longer than MAX_MS while a wait for longer
 * was asked for. Other threads are left alone.
 *
 *   gcc -O2 -shared -fPIC -o fsuae-netfix.so fsuae-netfix.c -ldl
 *   LD_PRELOAD=/path/fsuae-netfix.so fs-uae ...
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <poll.h>
#include <string.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#define MAX_MS 2
static __thread int mine = -1;
static int slirp(void)
{
    if (mine < 0) {
        char n[17] = "";
        prctl(PR_GET_NAME, n, 0, 0, 0);
        mine = !strncmp(n, "slirp-receive", 13);
    }
    return mine;
}
int poll(struct pollfd *p, nfds_t n, int ms)
{
    static int (*f)(struct pollfd *, nfds_t, int);
    if (!f) f = dlsym(RTLD_NEXT, "poll");
    if ((ms < 0 || ms > MAX_MS) && slirp()) ms = MAX_MS;
    return f(p, n, ms);
}
int __poll_chk(struct pollfd *p, nfds_t n, int ms, size_t len) { (void)len; return poll(p, n, ms); }
int usleep(useconds_t us)
{
    struct timespec t;
    if (us > MAX_MS * 1000 && slirp()) us = MAX_MS * 1000;
    t.tv_sec = us / 1000000; t.tv_nsec = us % 1000000 * 1000;
    return nanosleep(&t, NULL);
}
void SDL_Delay(unsigned int ms)
{
    static void (*f)(unsigned int);
    if (!f) f = dlsym(RTLD_NEXT, "SDL_Delay");
    if (ms > MAX_MS && slirp()) ms = MAX_MS;
    f(ms);
}
