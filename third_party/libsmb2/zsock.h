/* libsmb2 inside Zorro: every task has its own bsdsocket base (net.c) */
struct Library;
struct Library *zsock_base(void);
#define BSDSOCKET_BASE_NAME zsock_base()
