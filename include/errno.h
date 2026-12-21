#ifndef _ERRNO_H
#define _ERRNO_H

extern int *__errno(void);
#define errno (*__errno())

#define EPERM   1
#define ENOENT  2
#define EIO     5
#define EBADF   9
#define ENOMEM  12
#define EACCES  13
#define EBUSY   16
#define EEXIST  17
#define ENODEV  19
#define EINVAL  22
#define EMFILE  24
#define ENOSPC  28
#define ESPIPE  29

#endif /* _ERRNO_H */
