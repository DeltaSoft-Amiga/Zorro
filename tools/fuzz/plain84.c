/* The parts of 1.84 that are plain C, on Linux:
 * gcc -fsanitize=address,undefined -g -Isrc tools/fuzz/plain84.c src/sshcfg.c src/guidetext.c src/unzip.c src/update/unlha.c -o /tmp/p84 && /tmp/p84 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sshcfg.h"
#include "guidetext.h"
static int bad;
#define OK(x) do { if (!(x)) { bad++; printf("line %d: %s\n", __LINE__, #x); } } while (0)
static const char cfg[] =
"# mine\r\n"
"Host srv other \"with space\" # note\n"
"    HostName 10.0.0.5\n  User bob\n  Port 2222\n  IdentityFile ~/.ssh/id_work\n\n"
"Host=web*  !web9\n\tHostname = %h.example.com\n\tUser=\"web user\"\n"
"Match host foo\n  User nobody\n"
"host *.deep\n hostname a%%b\n port 99999\n"
"HOST *\n  User everyone\n  IdentityFile none\n  IdentityFile \"~/.ssh/all keys\"\n  ServerAliveInterval 5";
static const char g[] =
"@database x.guide\n@$VER: x 1\n@remark no\nnot in a node\n@node Main \"The Title\"\n@toc x\n\n"
"Hello @{b}bold@{ub} and @{\" Go there \" link \"a}b\" 3} end \\@here \\\\ a@b\r\n@{line}x@{fg shine}y\n@endnode\n"
"@NODE two\nText\n@endnode\n@node three\n@title \"Third\"\nlast @{\"cut";
static void add(void *h, const char *n) { strcat(h, n); strcat(h, "|"); }
static void none(void *h, const char *n) { *(long *)h += strlen(n); }
int main(int ac, char **av)
{
    SshHost h; char all[300] = ""; long i, k;
    OK(ssh_lookup(cfg, "SRV", &h) && !strcmp(h.host, "10.0.0.5") && !strcmp(h.user, "bob") && h.port == 2222 && h.nkeys == 2 && !strcmp(h.key[1], "~/.ssh/all keys"));
    OK(ssh_lookup(cfg, "web1", &h) && !strcmp(h.host, "web1.example.com") && !strcmp(h.user, "web user") && !h.port);
    OK(ssh_lookup(cfg, "web9", &h) && !h.host[0] && !strcmp(h.user, "everyone"));
    OK(ssh_lookup(cfg, "x.deep", &h) && !strcmp(h.host, "a%b") && !h.port);
    OK(ssh_lookup(cfg, "foo", &h) && !strcmp(h.user, "everyone"));
    OK(!ssh_lookup("", "foo", &h) && !ssh_lookup("Host a\nUser x", "b", &h));
    ssh_names(cfg, add, all);
    OK(!strcmp(all, "srv|other|with space|")); if (bad) puts(all);
    { char o[1000]; long l = guide_text(g, sizeof g - 1, o, 999);
      OK(guide_is(g, sizeof g - 1)); OK(l == (long)strlen(o));
      OK(!strcmp(o, "- The Title -\n\nHello bold and Go there end @here \\ a@b\n\nxy\n\n- two -\n\nText\n\n- Third -\n\nlast cut\n"));
      if (bad) puts(o); }
    for (i = 1; i < ac; i++) { FILE *f = fopen(av[i], "rb"); char *b = malloc(400000), *o = malloc(6001); long l = fread(b, 1, 399999, f);
      fclose(f); k = guide_text(b, l, o, 6000); printf("=== %s %ld of %ld\n%.700s\n", av[i], k, l, o); free(b); free(o); }
    srand(1);
    for (i = 0; i < 400000; i++) {              /* damaged ones, each in a block of its own size */
        const char *src = i & 1 ? g : cfg; long L = (i & 1 ? sizeof g : sizeof cfg) - 1, len = rand() % L + 1, j;
        char *t = malloc(len + 1), *o; memcpy(t, src + rand() % (L - len + 1), len); t[len] = 0;
        for (j = rand() % 6; j; j--) t[rand() % len] = "@{}\"\\ \n\t*?!#=%hH\r\0x"[rand() % 19];
        k = rand() % 200; o = malloc(k + 1); OK(guide_text(t, len, o, k) <= k); free(o);
        ssh_lookup(t, "web1", &h); ssh_names(t, none, &j);
        free(t);
    }
    printf("%d wrong\n", bad); return bad != 0;
}
