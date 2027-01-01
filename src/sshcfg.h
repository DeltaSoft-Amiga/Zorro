/*
 * sshcfg - reads the simple settings of an OpenSSH config file: Host, HostName,
 * User, Port, IdentityFile. Plain C, no Amiga calls: tools/fuzz/plain84.c runs it on Linux.
 */
#ifndef SSHCFG_H
#define SSHCFG_H

#define SSH_KEYS 3

typedef struct {
    char host[128];                     /* where to connect, "" = the name itself */
    char user[64];                      /* "" = not said */
    int  port;                          /* 0 = not said */
    int  nkeys;
    char key[SSH_KEYS][108];            /* as they are written: "~/.ssh/name" */
} SshHost;

/* what the text says about the name; 0: nothing */
int ssh_lookup(const char *text, const char *name, SshHost *h);
/* each name on the Host lines that is no pattern */
void ssh_names(const char *text, void (*each)(void *h, const char *name), void *h);

#endif
