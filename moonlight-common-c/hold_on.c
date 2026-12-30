#undef sendmsg

#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>

ssize_t keep_sendmsg(int fd, const struct msghdr *message, int flags) {
    ssize_t sent = sendmsg(fd, message, flags);
    if (sent < 0) {
        switch (errno) {
        case EINVAL:
        case EPERM:
        case EACCES:
        case ENOBUFS:
        case ENOMEM:
        case ENETRESET:
            errno = ENETUNREACH;
            break;
        default:
            break;
        }
    }
    return sent;
}
