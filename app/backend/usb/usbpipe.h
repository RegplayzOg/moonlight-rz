#pragma once

#include <cstddef>
#include <cstdint>

class UsbPipe
{
public:
    virtual ~UsbPipe() = default;

    virtual int handle() const = 0;
    virtual long take(uint8_t *to, size_t most) = 0;
    virtual long give(const uint8_t *from, size_t size) = 0;
    virtual bool wantsRoom() const = 0;
};

class UsbFdPipe : public UsbPipe
{
public:
    explicit UsbFdPipe(int fd);
    ~UsbFdPipe() override;

    UsbFdPipe(const UsbFdPipe &) = delete;
    UsbFdPipe &operator=(const UsbFdPipe &) = delete;

    int handle() const override { return m_Fd; }
    long take(uint8_t *to, size_t most) override;
    long give(const uint8_t *from, size_t size) override;
    bool wantsRoom() const override { return m_Full; }

private:
    int m_Fd;
    bool m_Full = false;
};

class UsbBell
{
public:
    UsbBell();
    ~UsbBell();

    UsbBell(const UsbBell &) = delete;
    UsbBell &operator=(const UsbBell &) = delete;

    void ring();
    void clear();
    bool rung() const;
    bool wait(int milliseconds) const;
    int handle() const { return m_Fd; }

private:
    int m_Fd;
};
