/* Zorro - the start of Zorro.sftp and Zorro.smb (see modapi.h). Linked
 * first, without the C library's own start. */
#include <exec/types.h>
#include <proto/exec.h>
#include <string.h>
#include "zorro.h"
#include "net.h"
#include "modapi.h"

APTR *zmod_init(const struct ZModImp *imp);

__asm(".text\n"
      ".globl _zmod_head\n"
      "_zmod_head:\n"
      "    bra.w zmod_prog\n"
      "    .long 0x5A4D4F44\n"
      "    .long " ZSTR(ZMOD_API) "\n"
      "    .ascii \"" ZORRO_VERSION "\"\n"
      "    .fill 12-(.-_zmod_head-12),1,0\n"
      "    .long _zmod_init\n"
      "    .even\n"
      /* Started like a program, there is nothing to do; but Workbench's
       * message must be answered, or DOS takes it for a packet of its own
       * and the Amiga goes down */
      "zmod_prog:\n"
      "    movem.l %d2/%a2/%a6,-(%sp)\n"
      "    move.l 4.w,%a6\n"
      "    sub.l %a1,%a1\n"
      "    jsr -294(%a6)\n"            /* FindTask */
      "    move.l %d0,%a2\n"
      "    tst.l 172(%a2)\n"           /* pr_CLI */
      "    bne.s 1f\n"
      "    lea 92(%a2),%a0\n"          /* pr_MsgPort */
      "    jsr -384(%a6)\n"            /* WaitPort */
      "    lea 92(%a2),%a0\n"
      "    jsr -372(%a6)\n"            /* GetMsg */
      "    move.l %d0,%d2\n"
      "    jsr -132(%a6)\n"            /* Forbid: until the process is gone */
      "    move.l %d2,%a1\n"
      "    jsr -378(%a6)\n"            /* ReplyMsg */
      "1:  moveq #20,%d0\n"
      "    movem.l (%sp)+,%d2/%a2/%a6\n"
      "    rts\n");

/* A call of name() here goes to Zorro's: the arguments are on the stack, so
 * any function with any arguments can be passed on like this. */
APTR zimp[ZMOD_NIMP];
__asm(".set zoff,0\n");
#define X(name) __asm(".globl _" #name "\n_" #name ":\n" \
                      "    move.l _zimp+zoff,%a0\n    jmp (%a0)\n    .set zoff,zoff+4\n");
#include ZMOD_IMPORTS
#undef X

struct ExecBase *SysBase;
struct DosLibrary *DOSBase;
struct UtilityBase *UtilityBase;
const char *__ctype_ptr;
int *__errno;

#ifdef ZMOD_SFTP
static APTR ex[ZX_COUNT] = { sftp_open, sftp_close, sftp_list, sftp_stat, sftp_get, sftp_put,
                             sftp_op, sftp_errtext, sftp_lost, zssl_close };
char __sF[1024];                        /* only for libssh2's debug texts, which are off */
#else
static APTR ex[ZX_COUNT] = { smb_open, smb_close, smb_list, smb_stat, smb_get, smb_put,
                             smb_op, smb_errtext, smb_lost, NULL };
#endif

APTR *zmod_init(const struct ZModImp *imp)
{
    int i;
    if (imp->size != ZMOD_NIMP)
        return NULL;
    SysBase = imp->sys;
    DOSBase = imp->dos;
    UtilityBase = imp->util;
    __ctype_ptr = imp->ctype;
    __errno = imp->err;
    for (i = 0; i < ZMOD_NIMP; i++)
        zimp[i] = imp->fn[i];
    return ex;
}
