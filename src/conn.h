/* conn - saved connections and the settings of SSH (conn.c, connwin.c) */
#ifndef CONN_H
#define CONN_H
#include "sshcfg.h"

#define CONN_FILE "ENVARC:Zorro/Servers"
#define CONN_KEYS "ENVARC:Zorro/ssh/"
#define CONN_SSH  CONN_KEYS "config"
#define CONN_MAX  16000

char *conn_read(const char *file, LONG max);
BOOL  conn_line(char **at, char **name, char **key, char **url);
BOOL  conn_ssh(const ZUrl *u, SshHost *h);
void  conn_user(ZUrl *u);
BOOL  conn_key(const ZUrl *u, char *out, ULONG len);

/* Connect to Server...: TRUE: url is where to go */
BOOL  conn_window(char *url, ULONG len);

#endif
