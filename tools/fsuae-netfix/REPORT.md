<!-- Draft of an issue for github.com/FrodeSolheim/fs-uae. NOT SENT. The first line is the title. -->
# A2065 + slirp: downloads limited to ~200 KB/s because the notify callback does nothing

**Version:** FS-UAE 3.2.35 (3.2.35-0 .deb), Linux x86-64, kernel 7.0
**Setup:** AmigaOS 3.2, `a2065.device`, slirp, Roadshow 1.15

### What happens

Downloads through the emulated A2065 stay at about 200 KB/s, however fast the line or the host is. Uploads are not affected in the same way (about 1.3 MB/s). Opening a TCP connection to a server on the host takes about 425 ms.

Data arrives in bursts of about 100 KB within 40-90 ms, then nothing comes until the next multiple of 500 ms. The speed is the same with a guest receive window from 4 KB to 33 KB, so the TCP window is not the limit.

### Steps to reproduce

1. Start an Amiga with an A2065 on slirp and a TCP/IP stack.
2. Run an HTTP server on the host and download a file of a few MB from 10.0.2.2.

### Cause

In `slirp_uae.cpp`, `slirp_receive_func` waits in `poll()` (or `sleep_millis()` if there is no descriptor) for the time given by `slirp_pollfds_fill`, which is up to 500 ms while TCP connections exist (`TIMEOUT_SLOW`).

`slirp_pollfds_fill` asks for `SLIRP_POLL_IN` on a socket only while `so_snd` is less than half full. Once a download fills it past half, the thread waits without watching that socket. When the guest acknowledges the data, libslirp reports it (`sodrop()` calls `cb->notify`), but the callback is empty, so the thread sleeps until the timeout:

```c
static void uae_slirp_notify(void *opaque)
{
	(void) opaque;
}
```

I think the slow connect has the same origin: `tcp_fconnect()` makes the socket while the thread is already waiting on the old set of descriptors, and `register_poll_fd` is empty too.

I measured this with 3.2.35. In `main` (5812fc1f) I have only read the code; the loop and the empty callbacks are the same there.

### Measurements

To check this I used an `LD_PRELOAD` library that limits the waits of the `slirp-receive` thread to 2 ms and changes nothing else:

| | 3.2.35 | waits limited to 2 ms |
|---|---|---|
| Download from the host | 212 KB/s | 5382 KB/s |
| Connect to the host | ~425 ms | ~8 ms |
| Download from the Internet | ~230 KB/s | ~1820 KB/s |

When idle, the short waits cost about 0.8% of one CPU core.

### Possible fix

Let the callbacks wake the thread. A sketch for Linux and macOS, not compiled or tested:

```c
static int wake_fd[2] = { -1, -1 };   /* pipe(), both ends O_NONBLOCK, made in uae_slirp_init */

static void uae_slirp_wake(void)
{
	char c = 0;
	if (write(wake_fd[1], &c, 1) < 0) { /* full: a wake-up is already pending */ }
}

static void uae_slirp_notify(void *opaque)                   { uae_slirp_wake(); }
static void uae_slirp_register_poll_fd(int fd, void *opaque) { uae_slirp_wake(); }
```

In `slirp_receive_func`, add `wake_fd[0]` with `POLLIN` to `pfd` after `slirp_pollfds_fill`, and empty the pipe after `poll()`. If only the pipe woke the thread, that must not be taken for an error or a timeout. Two things to check:

- `register_poll_fd` is called before `connect()`. If `slirp_input()` can run without `slirp_sem2` held, it is safer to wake the thread after `slirp_input()` returns.
- `WSAPoll` on Windows takes only sockets, so a loopback socket would be needed there instead of a pipe.

A much simpler alternative is to limit `timeout` to a few milliseconds while a TCP connection is open.
