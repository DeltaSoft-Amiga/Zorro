/* Zorro: what libssh2 needs from the system, routed to the calling task's
 * bsdsocket.library and AmiSSL bases (see src/zssl.c). */
#ifndef AMIGA_COMPAT_H
#define AMIGA_COMPAT_H
#include <exec/types.h>
#include <sys/types.h>
#include <sys/time.h>

struct Library *zssl_base(void);
struct Library *zsslext_base(void);
#define AMISSL_BASE_NAME    zssl_base()
#define AMISSLEXT_BASE_NAME zsslext_base()

/* sockets: implemented in zssl.c with WaitSelect()/recv()/send() */
#ifndef FD_SETSIZE
#define FD_SETSIZE 64
#endif
#include <sys/socket.h>
long zs_recv(int s, void *buf, long len, int flags);
long zs_send(int s, const void *buf, long len, int flags);
int  zs_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv);
#define recv(s, b, l, f)   zs_recv((s), (b), (l), (f))
#define send(s, b, l, f)   zs_send((s), (b), (l), (f))
#define select(n, r, w, e, t) zs_select((n), (r), (w), (e), (t))
#endif
