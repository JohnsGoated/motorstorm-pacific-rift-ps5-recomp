/* see ps5_compat.h: ps5_syscall answers SYS_futex with the console's _umtx_op */
#ifndef PS5_LINUX_FUTEX_H
#define PS5_LINUX_FUTEX_H
#define FUTEX_WAIT_PRIVATE 128
#define FUTEX_WAKE_PRIVATE 129
#endif
