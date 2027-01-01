#include "usbpipe.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

UsbFdPipe::UsbFdPipe(int fd)
    : m_Fd(fd)
{
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
}

UsbFdPipe::~UsbFdPipe()
{
    close(m_Fd);
}

long UsbFdPipe::take(uint8_t *to, size_t most)
{
    for (;;) {
        ssize_t count = recv(m_Fd, to, most, 0);
        if (count > 0) {
            return count;
        }
        if (count < 0 && errno == EINTR) {
            continue;
        }
        return count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : -1;
    }
}

long UsbFdPipe::give(const uint8_t *from, size_t size)
{
    for (;;) {
        ssize_t count = send(m_Fd, from, size, MSG_NOSIGNAL);
        m_Full = false;
        if (count >= 0) {
            return count;
        }
        if (errno == EINTR) {
            continue;
        }
        m_Full = errno == EAGAIN || errno == EWOULDBLOCK;
        return m_Full ? 0 : -1;
    }
}

UsbBell::UsbBell()
    : m_Fd(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK))
{
}

UsbBell::~UsbBell()
{
    if (m_Fd >= 0) {
        close(m_Fd);
    }
}

void UsbBell::ring()
{
    uint64_t one = 1;
    ssize_t done = write(m_Fd, &one, sizeof(one));
    (void)done;
}

void UsbBell::clear()
{
    uint64_t count;
    ssize_t done = read(m_Fd, &count, sizeof(count));
    (void)done;
}

bool UsbBell::rung() const
{
    return wait(0);
}

bool UsbBell::wait(int milliseconds) const
{
    using Clock = std::chrono::steady_clock;
    Clock::time_point until = Clock::now() + std::chrono::milliseconds(milliseconds);
    for (;;) {
        pollfd one { m_Fd, POLLIN, 0 };
        int count = poll(&one, 1, milliseconds);
        if (count >= 0) {
            return count > 0;
        }
        if (errno != EINTR) {
            return true;
        }
        milliseconds = int(std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count()));
    }
}
