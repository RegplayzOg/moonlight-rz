#pragma once

#include "usbpipe.h"
#include "usbport.h"
#include "usbwire.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class UsbEngine
{
public:
    enum End
    {
        Stopped,
        PeerLeft,
        PeerWrong,
        PeerSilent,
        DeviceLeft,
        Broken,
    };

    struct Traffic
    {
        uint64_t toPeer = 0;
        uint64_t toDevice = 0;
        uint64_t requests = 0;
    };

    UsbEngine(UsbPort &port, UsbPipe &pipe, const UsbBell &stop, std::string busid);
    ~UsbEngine();

    UsbEngine(const UsbEngine &) = delete;
    UsbEngine &operator=(const UsbEngine &) = delete;

    void onStarted(std::function<void()> told) { m_Started = std::move(told); }
    void setGreetingLimit(int milliseconds) { m_GreetingLimit = milliseconds; }
    End run();
    Traffic traffic() const;
    size_t mostHeld() const { return m_MostHeld; }
    bool settled() const { return m_Flying == 0; }

private:
    struct Job
    {
        uint32_t number = 0;
        uint8_t endpoint = 0;
        UsbEndpointShape::Kind kind = UsbEndpointShape::Control;
        bool in = false;
        bool special = false;
        bool strict = false;
        bool tail = false;
        bool waiting = false;
        bool flying = false;
        bool unlinked = false;
        uint32_t unlinkNumber = 0;
        uint32_t length = 0;
        uint32_t done = 0;
        uint32_t step = 0;
        size_t lead = 0;
        uint8_t setup[8] = {};
        std::unique_ptr<uint8_t[]> room;
        UsbPiece piece;
    };

    struct Lane
    {
        std::deque<Job *> waiting;
        int flying = 0;
    };

    struct Chunk
    {
        std::unique_ptr<uint8_t[]> room;
        size_t at = 0;
        size_t end = 0;
        size_t size = 0;
    };

    enum Stage
    {
        Greeting,
        Head,
        Body,
        Skip,
    };

    enum Listen
    {
        Quiet,
        More,
        Closed,
        Wrong,
    };

    bool hearing() const;
    Listen listen();
    bool greet();
    bool command();
    void bodyDone();
    void skipDone();
    bool accept(const UsbWire::Command &command);
    void refuse(const UsbWire::Command &command, int32_t status);
    void unlink(uint32_t number, uint32_t target);
    void enqueue(std::unique_ptr<Job> job);

    void pump();
    void pumpLane(Lane &lane);
    int launch(Job &job);
    void special(Job &job);
    int choose(int configuration);
    int clean(int result);
    bool reap();
    void land(Job &job, int32_t status, uint32_t actual);
    void finish(Job &job, int32_t status);
    void forget(Job &job);
    void calm();

    void say(const uint8_t *data, size_t size);
    bool speak();

    Lane &lane(const Job &job);

    UsbPort &m_Port;
    UsbPipe &m_Pipe;
    const UsbBell &m_Stop;
    std::string m_Busid;
    std::function<void()> m_Started;
    int m_GreetingLimit = 30000;

    std::unordered_map<uint32_t, std::unique_ptr<Job>> m_Jobs;
    Lane m_Lanes[32];
    int m_Flying = 0;
    size_t m_FlyingBytes = 0;
    size_t m_Held = 0;
    size_t m_MostHeld = 0;
    bool m_Starved = false;
    bool m_Backed = false;

    std::deque<Chunk> m_Out;
    size_t m_OutBytes = 0;

    Stage m_Stage = Greeting;
    std::vector<uint8_t> m_Inbox;
    size_t m_InAt = 0;
    size_t m_InEnd = 0;
    std::unique_ptr<Job> m_Coming;
    size_t m_ComingAt = 0;
    uint64_t m_SkipLeft = 0;
    std::vector<uint8_t> m_Packets;
    UsbWire::Command m_Refused;
    int32_t m_RefusedStatus = 0;

    std::atomic<uint64_t> m_ToPeer { 0 };
    std::atomic<uint64_t> m_ToDevice { 0 };
    std::atomic<uint64_t> m_Requests { 0 };
};
