/* Minimal POSIX/newlib shim for Watcom <io.h> on Switch */
#ifndef _FR3_COMPAT_IO_H
#define _FR3_COMPAT_IO_H

#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#ifndef _A_NORMAL
#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_SUBDIR 0x10
#define _A_ARCH   0x20
#endif

#endif /* _FR3_COMPAT_IO_H */
