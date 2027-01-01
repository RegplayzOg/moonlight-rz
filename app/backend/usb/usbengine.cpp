#include "usbengine.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <new>
#include <poll.h>
#include <sys/epoll.h>
#include <unistd.h>

using namespace UsbWire;
using Clock = std::chrono::steady_clock;

static constexpr size_t KILO = 1024;
static constexpr size_t MEGA = 1024 * KILO;
static constexpr size_t INBOX = 64 * KILO;
static constexpr size_t TINY = 4 * KILO;
static constexpr size_t SMALL_CHUNK = 16 * KILO;
static constexpr size_t MOST_HELD = 32 * MEGA;
static constexpr size_t MOST_UNSENT = 16 * MEGA;
static constexpr size_t MOST_JOBS = 4096;
static constexpr uint32_t MOST_TRANSFER = 16 * MEGA;
static constexpr uint32_t MOST_CONTROL = 65535;
static constexpr uint32_t SMALLEST_STEP = 16 * KILO;
static constexpr size_t TURN = 2 * MEGA;
static constexpr int STARVED_MS = 10;
static constexpr int CALM_LIMIT_MS = 3000;

static constexpr uint8_t SET_ADDRESS = 5;
static constexpr uint8_t SET_CONFIGURATION = 9;
static constexpr uint8_t SET_INTERFACE = 11;
static constexpr uint8_t CLEAR_FEATURE = 1;
static constexpr uint8_t SET_FEATURE = 3;
static constexpr uint8_t PORT_RESET = 4;

static uint16_t little16(const uint8_t *from)
{
    return uint16_t(from[0] | from[1] << 8);
}

static bool isSpecial(const uint8_t *setup)
{
    uint16_t value = little16(setup + 2);
    switch (setup[0]) {
    case 0x00:
        return setup[1] == SET_ADDRESS || setup[1] == SET_CONFIGURATION;
    case 0x01:
        return setup[1] == SET_INTERFACE;
    case 0x02:
        return setup[1] == CLEAR_FEATURE && value == 0 && (setup[4] & 0x0f) != 0;
    case 0x23:
        return setup[1] == SET_FEATURE && value == PORT_RESET;
    default:
        return false;
    }
}

UsbEngine::UsbEngine(UsbPort &port, UsbPipe &pipe, const UsbBell &stop, std::string busid)
    : m_Port(port)
    , m_Pipe(pipe)
    , m_Stop(stop)
    , m_Busid(std::move(busid))
    , m_Inbox(INBOX)
{
}

UsbEngine::~UsbEngine() = default;

UsbEngine::Traffic UsbEngine::traffic() const
{
    Traffic all;
    all.toPeer = m_ToPeer.load(std::memory_order_relaxed);
    all.toDevice = m_ToDevice.load(std::memory_order_relaxed);
    all.requests = m_Requests.load(std::memory_order_relaxed);
    return all;
}

UsbEngine::Lane &UsbEngine::lane(const Job &job)
{
    uint8_t number = job.endpoint & 0x0f;
    return m_Lanes[number == 0 || !job.in ? number : number + 16];
}

UsbEngine::End UsbEngine::run()
{
    int poller = epoll_create1(EPOLL_CLOEXEC);
    if (poller < 0) {
        return Broken;
    }
    auto watch = [&](int fd, uint32_t events, int action) {
        epoll_event event = {};
        event.events = events;
        event.data.fd = fd;
        return epoll_ctl(poller, action, fd, &event) == 0;
    };

    uint32_t pipeEvents = EPOLLIN | EPOLLRDHUP;
    End end = Broken;
    if (watch(m_Stop.handle(), EPOLLIN, EPOLL_CTL_ADD) && watch(m_Pipe.handle(), pipeEvents, EPOLL_CTL_ADD)
            && watch(m_Port.handle(), m_Port.events(), EPOLL_CTL_ADD)) {
        Clock::time_point greetingEnd = Clock::now() + std::chrono::milliseconds(m_GreetingLimit);
        for (;;) {
            if (m_Stop.rung()) {
                end = Stopped;
                break;
            }
            if (!reap()) {
                end = DeviceLeft;
                break;
            }
            pump();
            Listen heard = hearing() ? listen() : Quiet;
            if (heard == Wrong) {
                end = PeerWrong;
                break;
            }
            if (!speak() || heard == Closed) {
                end = PeerLeft;
                break;
            }

            bool room = m_Backed && m_OutBytes <= MOST_UNSENT;
            int patience = heard == More || room ? 0 : m_Starved ? STARVED_MS : -1;
            if (m_Stage == Greeting) {
                auto left = std::chrono::duration_cast<std::chrono::milliseconds>(greetingEnd - Clock::now()).count();
                if (left <= 0) {
                    end = PeerSilent;
                    break;
                }
                patience = patience < 0 ? int(left) : std::min(patience, int(left));
            }

            uint32_t wanted = (hearing() ? uint32_t(EPOLLIN) : 0u) | EPOLLRDHUP | (m_Pipe.wantsRoom() ? uint32_t(EPOLLOUT) : 0u);
            if (wanted != pipeEvents) {
                pipeEvents = wanted;
                watch(m_Pipe.handle(), wanted, EPOLL_CTL_MOD);
            }

            epoll_event events[4];
            int count = epoll_wait(poller, events, 4, patience);
            if (count < 0 && errno != EINTR) {
                break;
            }
            bool lost = false;
            for (int i = 0; i < count; i++) {
                if (events[i].data.fd == m_Pipe.handle() && !(pipeEvents & EPOLLIN)
                        && events[i].events & (EPOLLRDHUP | EPOLLHUP | EPOLLERR)) {
                    lost = true;
                }
            }
            if (lost) {
                end = PeerLeft;
                break;
            }
        }
    }
    close(poller);
    calm();
    if ((end == PeerLeft || end == PeerWrong) && m_Port.used() && settled() && !m_Stop.rung()) {
        clean(m_Port.renew());
    }
    return end;
}

bool UsbEngine::hearing() const
{
    return m_Held < MOST_HELD || m_Stage == Body;
}

UsbEngine::Listen UsbEngine::listen()
{
    size_t heard = 0;
    for (;;) {
        if (m_Stage == Body && m_InAt == m_InEnd && m_Coming->length - m_ComingAt >= TINY) {
            long count = m_Pipe.take(m_Coming->room.get() + m_Coming->lead + m_ComingAt, m_Coming->length - m_ComingAt);
            if (count <= 0) {
                return count < 0 ? Closed : Quiet;
            }
            m_ComingAt += size_t(count);
            heard += size_t(count);
        }
        else if (m_InAt == m_InEnd) {
            m_InAt = 0;
            m_InEnd = 0;
            long count = m_Pipe.take(m_Inbox.data(), m_Inbox.size());
            if (count <= 0) {
                return count < 0 ? Closed : Quiet;
            }
            m_InEnd = size_t(count);
            heard += size_t(count);
        }

        for (;;) {
            size_t ready = m_InEnd - m_InAt;
            if (m_Stage == Body) {
                size_t part = std::min(ready, m_Coming->length - m_ComingAt);
                memcpy(m_Coming->room.get() + m_Coming->lead + m_ComingAt, m_Inbox.data() + m_InAt, part);
                m_InAt += part;
                m_ComingAt += part;
                if (m_ComingAt < m_Coming->length) {
                    break;
                }
                bodyDone();
                if (m_Held >= MOST_HELD) {
                    return Quiet;
                }
                continue;
            }
            if (m_Stage == Skip) {
                size_t part = size_t(std::min<uint64_t>(ready, m_SkipLeft));
                if (m_SkipLeft - part < m_Packets.size()) {
                    size_t left = size_t(m_SkipLeft);
                    size_t lead = left > m_Packets.size() ? left - m_Packets.size() : 0;
                    size_t to = left > m_Packets.size() ? 0 : m_Packets.size() - left;
                    if (part > lead) {
                        memcpy(m_Packets.data() + to, m_Inbox.data() + m_InAt + lead, part - lead);
                    }
                }
                m_InAt += part;
                m_SkipLeft -= part;
                if (m_SkipLeft > 0) {
                    break;
                }
                skipDone();
                continue;
            }

            size_t need = m_Stage == Greeting ? ASK_SIZE : HEAD_SIZE;
            if (ready < need) {
                if (m_InAt > 0) {
                    memmove(m_Inbox.data(), m_Inbox.data() + m_InAt, ready);
                    m_InAt = 0;
                    m_InEnd = ready;
                }
                if (ready == 0) {
                    break;
                }
                long count = m_Pipe.take(m_Inbox.data() + m_InEnd, m_Inbox.size() - m_InEnd);
                if (count <= 0) {
                    return count < 0 ? Closed : Quiet;
                }
                m_InEnd += size_t(count);
                heard += size_t(count);
                continue;
            }
            if (!(m_Stage == Greeting ? greet() : command())) {
                return Wrong;
            }
        }
        if (heard >= TURN) {
            return More;
        }
    }
}

bool UsbEngine::greet()
{
    Ask ask;
    bool good = readAsk(m_Inbox.data() + m_InAt, ask) && ask.busid == m_Busid;
    m_InAt += ASK_SIZE;
    if (!good) {
        return false;
    }
    uint8_t answer[TELL_SIZE];
    writeImport(answer, 0, m_Port.identity());
    say(answer, sizeof(answer));
    m_Stage = Head;
    return true;
}

bool UsbEngine::command()
{
    Command command;
    bool good = readCommand(m_Inbox.data() + m_InAt, command);
    m_InAt += HEAD_SIZE;
    if (!good) {
        return false;
    }
    if (command.kind == Unlink) {
        unlink(command.number, command.target);
        return true;
    }
    return accept(command);
}

bool UsbEngine::accept(const Command &command)
{
    if (m_Jobs.size() >= MOST_JOBS || m_Jobs.count(command.number)) {
        return false;
    }
    if (m_Requests.fetch_add(1, std::memory_order_relaxed) == 0 && m_Started) {
        m_Started();
    }
    if (command.packets > 0) {
        refuse(command, -EOPNOTSUPP);
        return true;
    }
    if (command.length > MOST_TRANSFER) {
        refuse(command, -EMSGSIZE);
        return true;
    }

    std::unique_ptr<Job> job(new Job);
    job->number = command.number;
    job->length = command.length;
    job->in = command.in;
    job->strict = command.flags & SHORT_NOT_OK;
    job->tail = command.flags & ZERO_PACKET;
    job->step = m_Port.largest();
    job->lead = HEAD_SIZE;

    if (command.endpoint == 0) {
        memcpy(job->setup, command.setup, sizeof(job->setup));
        uint16_t wanted = little16(command.setup + 6);
        bool setupIn = command.setup[0] & 0x80;
        job->kind = UsbEndpointShape::Control;
        job->special = isSpecial(command.setup);
        job->lead = HEAD_SIZE + 8;
        if (command.length > MOST_CONTROL || (command.length > 0 && setupIn != command.in) || (!setupIn && command.length != wanted)) {
            refuse(command, -EINVAL);
            return true;
        }
        if (setupIn) {
            job->length = std::min<uint32_t>(command.length, wanted);
            job->setup[6] = uint8_t(job->length);
            job->setup[7] = uint8_t(job->length >> 8);
        }
    }
    else {
        const UsbConfigShape *config = m_Port.shape().config(m_Port.configuration());
        job->endpoint = uint8_t(command.endpoint | (command.in ? 0x80 : 0));
        const UsbEndpointShape *endpoint = config ? config->endpoint(job->endpoint) : nullptr;
        if (!endpoint || endpoint->kind == UsbEndpointShape::Isochronous || endpoint->kind == UsbEndpointShape::Control) {
            refuse(command, endpoint ? -EOPNOTSUPP : -ENOENT);
            return true;
        }
        job->kind = endpoint->kind;
    }

    if (!command.in && command.length > 0) {
        job->room.reset(new (std::nothrow) uint8_t[job->lead + command.length]);
        if (!job->room) {
            refuse(command, -ENOMEM);
            return true;
        }
        m_Held += command.length;
        m_MostHeld = std::max(m_MostHeld, m_Held);
        m_Coming = std::move(job);
        m_ComingAt = 0;
        m_Stage = Body;
        return true;
    }
    enqueue(std::move(job));
    return true;
}

void UsbEngine::refuse(const Command &command, int32_t status)
{
    m_Refused = command;
    m_RefusedStatus = status;
    m_Packets.assign(command.packets * PACKET_SIZE, 0);
    m_SkipLeft = (command.in ? 0 : uint64_t(command.length)) + m_Packets.size();
    m_Stage = Skip;
    if (m_SkipLeft == 0) {
        skipDone();
    }
}

void UsbEngine::skipDone()
{
    m_Stage = Head;
    uint8_t head[HEAD_SIZE];
    writeSubmitAnswer(head, m_Refused.number, m_RefusedStatus, 0, m_Refused.startFrame, m_Refused.packets, m_Refused.packets);
    say(head, sizeof(head));
    for (size_t at = 0; at < m_Packets.size(); at += PACKET_SIZE) {
        write32(m_Packets.data() + at + 8, 0);
        write32(m_Packets.data() + at + 12, uint32_t(-EXDEV));
    }
    if (!m_Packets.empty()) {
        say(m_Packets.data(), m_Packets.size());
        m_Packets.clear();
    }
}

void UsbEngine::bodyDone()
{
    m_Stage = Head;
    enqueue(std::move(m_Coming));
}

void UsbEngine::enqueue(std::unique_ptr<Job> job)
{
    Job &one = *job;
    m_Jobs[one.number] = std::move(job);
    one.waiting = true;
    Lane &queue = lane(one);
    queue.waiting.push_back(&one);
    pumpLane(queue);
}

void UsbEngine::unlink(uint32_t number, uint32_t target)
{
    uint8_t head[HEAD_SIZE];
    auto found = m_Jobs.find(target);
    if (found == m_Jobs.end() || found->second->unlinked) {
        writeUnlinkAnswer(head, number, 0);
        say(head, sizeof(head));
        return;
    }

    Job &job = *found->second;
    if (!job.flying) {
        writeUnlinkAnswer(head, number, -ECONNRESET);
        say(head, sizeof(head));
        Lane &queue = lane(job);
        forget(job);
        pumpLane(queue);
        return;
    }
    job.unlinked = true;
    job.unlinkNumber = number;
    m_Port.discard(job.piece);
}

void UsbEngine::pump()
{
    m_Starved = false;
    m_Backed = false;
    for (Lane &one : m_Lanes) {
        if (!one.waiting.empty()) {
            pumpLane(one);
        }
    }
}

void UsbEngine::pumpLane(Lane &lane)
{
    while (!lane.waiting.empty()) {
        Job &job = *lane.waiting.front();
        if (job.flying) {
            return;
        }
        if (job.special) {
            if (lane.flying > 0) {
                return;
            }
            special(job);
            continue;
        }
        if (job.in && job.length > TINY && m_OutBytes > MOST_UNSENT) {
            m_Backed = true;
            return;
        }
        int result = launch(job);
        if (result == -EAGAIN) {
            m_Starved = true;
            return;
        }
        if (result < 0) {
            finish(job, result);
        }
        else if (job.waiting) {
            return;
        }
    }
}

int UsbEngine::launch(Job &job)
{
    bool control = job.kind == UsbEndpointShape::Control;
    if (!job.room) {
        job.room.reset(new (std::nothrow) uint8_t[job.lead + job.length]);
        if (!job.room) {
            return -ENOMEM;
        }
    }
    for (;;) {
        uint32_t left = job.length - job.done;
        uint32_t size = control ? left : std::min(left, job.step);
        if (m_Flying > 0 && m_FlyingBytes + size > m_Port.budget()) {
            return -EAGAIN;
        }

        bool last = size == left;
        UsbPiece &piece = job.piece;
        piece.endpoint = job.endpoint;
        piece.kind = job.kind;
        piece.strict = job.strict && job.in;
        piece.tail = job.tail && !job.in && last;
        piece.owner = &job;
        piece.data = job.room.get() + job.lead + job.done;
        piece.size = size;
        if (control) {
            piece.data -= 8;
            piece.size += 8;
            memcpy(piece.data, job.setup, sizeof(job.setup));
        }

        int result = m_Port.send(piece);
        if (result == 0) {
            if (!control || !(job.setup[0] & 0x80)) {
                m_Port.setUsed(true);
            }
            job.flying = true;
            lane(job).flying++;
            m_Flying++;
            m_FlyingBytes += piece.size;
            if (last) {
                lane(job).waiting.pop_front();
                job.waiting = false;
            }
            return 0;
        }
        if (result != -ENOMEM) {
            return result == -EAGAIN ? -EIO : result;
        }
        if (control || size <= SMALLEST_STEP) {
            return m_Flying > 0 ? -EAGAIN : -ENOMEM;
        }
        job.step = std::max<uint32_t>(SMALLEST_STEP, size / 2 / SMALLEST_STEP * SMALLEST_STEP);
    }
}

void UsbEngine::special(Job &job)
{
    int result = 0;
    uint16_t value = little16(job.setup + 2);
    uint16_t index = little16(job.setup + 4);
    if (job.setup[0] == 0x23) {
        result = clean(m_Port.reset());
    }
    else if (job.setup[1] == SET_CONFIGURATION) {
        result = choose(value & 0xff);
    }
    else if (job.setup[1] == SET_INTERFACE) {
        result = m_Port.setSetting(uint8_t(index), uint8_t(value));
        if (uint8_t(value) != 0) {
            m_Port.setUsed(true);
        }
    }
    else if (job.setup[1] == CLEAR_FEATURE) {
        result = m_Port.unstall(uint8_t(index));
    }
    finish(job, result);
}

int UsbEngine::choose(int configuration)
{
    if (configuration == 0) {
        return 0;
    }
    if (configuration != m_Port.configuration()) {
        return clean(m_Port.configure(configuration));
    }
    return m_Port.used() ? clean(m_Port.renew()) : 0;
}

int UsbEngine::clean(int result)
{
    if (result == 0) {
        m_Port.setUsed(false);
    }
    return result;
}

bool UsbEngine::reap()
{
    for (;;) {
        int fault = 0;
        UsbPiece *piece = m_Port.reap(fault);
        if (!piece) {
            return fault == 0;
        }
        Job &job = *static_cast<Job *>(piece->owner);
        job.flying = false;
        lane(job).flying--;
        m_Flying--;
        m_FlyingBytes -= piece->size;
        land(job, piece->status, piece->actual);
    }
}

void UsbEngine::land(Job &job, int32_t status, uint32_t actual)
{
    uint32_t size = job.kind == UsbEndpointShape::Control ? job.piece.size - 8 : job.piece.size;
    actual = std::min(actual, size);
    job.done += actual;
    bool more = status == 0 && job.waiting && actual == size;
    if (job.unlinked && (more || status != 0)) {
        uint8_t head[HEAD_SIZE];
        writeUnlinkAnswer(head, job.unlinkNumber, -ECONNRESET);
        say(head, sizeof(head));
        forget(job);
        return;
    }
    if (!more) {
        finish(job, status);
    }
}

void UsbEngine::finish(Job &job, int32_t status)
{
    bool unlinked = job.unlinked;
    uint32_t unlinkNumber = job.unlinkNumber;
    uint32_t actual = std::min(job.done, job.length);
    (job.in ? m_ToPeer : m_ToDevice).fetch_add(actual, std::memory_order_relaxed);
    if (job.in && actual > 0) {
        uint8_t *from = job.room.get() + job.lead - HEAD_SIZE;
        writeSubmitAnswer(from, job.number, status, actual);
        if (actual <= TINY) {
            say(from, HEAD_SIZE + actual);
        }
        else {
            Chunk chunk;
            chunk.room = std::move(job.room);
            chunk.at = job.lead - HEAD_SIZE;
            chunk.end = job.lead + actual;
            chunk.size = chunk.end;
            m_OutBytes += chunk.end - chunk.at;
            m_Out.push_back(std::move(chunk));
        }
    }
    else {
        uint8_t head[HEAD_SIZE];
        writeSubmitAnswer(head, job.number, status, actual);
        say(head, sizeof(head));
    }
    forget(job);
    if (unlinked) {
        uint8_t head[HEAD_SIZE];
        writeUnlinkAnswer(head, unlinkNumber, 0);
        say(head, sizeof(head));
    }
}

void UsbEngine::forget(Job &job)
{
    if (job.waiting) {
        std::deque<Job *> &waiting = lane(job).waiting;
        waiting.erase(std::find(waiting.begin(), waiting.end(), &job));
    }
    if (!job.in) {
        m_Held -= job.length;
    }
    m_Jobs.erase(job.number);
}

void UsbEngine::calm()
{
    for (auto &one : m_Jobs) {
        if (one.second->flying) {
            m_Port.discard(one.second->piece);
        }
    }
    Clock::time_point until = Clock::now() + std::chrono::milliseconds(CALM_LIMIT_MS);
    while (m_Flying > 0) {
        int fault = 0;
        UsbPiece *piece = m_Port.reap(fault);
        if (piece) {
            Job &job = *static_cast<Job *>(piece->owner);
            job.flying = false;
            lane(job).flying--;
            m_Flying--;
            m_FlyingBytes -= piece->size;
            continue;
        }
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
        if (fault != 0 || left <= 0) {
            break;
        }
        pollfd one { m_Port.handle(), short(m_Port.events()), 0 };
        poll(&one, 1, int(std::min<long long>(left, 100)));
    }
}

void UsbEngine::say(const uint8_t *data, size_t size)
{
    if (m_Out.empty() || m_Out.back().size - m_Out.back().end < size) {
        Chunk chunk;
        chunk.size = std::max(size, SMALL_CHUNK);
        chunk.room.reset(new uint8_t[chunk.size]);
        m_Out.push_back(std::move(chunk));
    }
    Chunk &last = m_Out.back();
    memcpy(last.room.get() + last.end, data, size);
    last.end += size;
    m_OutBytes += size;
}

bool UsbEngine::speak()
{
    while (!m_Out.empty()) {
        Chunk &first = m_Out.front();
        long count = m_Pipe.give(first.room.get() + first.at, first.end - first.at);
        if (count < 0) {
            return false;
        }
        if (count == 0) {
            return true;
        }
        first.at += size_t(count);
        m_OutBytes -= size_t(count);
        if (first.at == first.end) {
            m_Out.pop_front();
        }
    }
    return true;
}
