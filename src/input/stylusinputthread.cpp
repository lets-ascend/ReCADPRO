#include "stylusinputthread.h"

#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QStringList>
#include <QVector>

#include <algorithm>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifndef input_event_sec
#define input_event_sec time.tv_sec
#define input_event_usec time.tv_usec
#endif
#endif

namespace fab::input {

namespace {

QMutex s_calMutex;

#ifdef Q_OS_LINUX

Calibration readCalibrationThreadSafe(const Calibration &cal)
{
    QMutexLocker<QMutex> locker(&s_calMutex);
    return cal;
}

constexpr size_t kBitsPerLong = sizeof(unsigned long) * 8;

constexpr size_t bitsToLongs(size_t bits)
{
    return (bits + kBitsPerLong - 1) / kBitsPerLong;
}

bool testBit(size_t bit, const unsigned long *array)
{
    return ((array[bit / kBitsPerLong] >> (bit % kBitsPerLong)) & 1UL) != 0;
}

void setCloexecAndNonblock(int fd)
{
    const int fdFlags = ::fcntl(fd, F_GETFD);
    if (fdFlags >= 0)
        (void)::fcntl(fd, F_SETFD, fdFlags | FD_CLOEXEC);
    const int flFlags = ::fcntl(fd, F_GETFL);
    if (flFlags >= 0)
        (void)::fcntl(fd, F_SETFL, flFlags | O_NONBLOCK);
}

void drainFd(int fd)
{
    if (fd < 0)
        return;
    char buf[64];
    while (::read(fd, buf, sizeof(buf)) > 0) {
    }
}

QStringList sortedEventNodes()
{
    QDir inputDir(QStringLiteral("/dev/input"));
    QStringList entries = inputDir.entryList(
        {QStringLiteral("event*")},
        QDir::System | QDir::Files | QDir::NoDotAndDotDot);

    struct NumberedEntry {
        bool numeric = false;
        int index = 0;
        QString name;
    };

    QVector<NumberedEntry> items;
    items.reserve(entries.size());
    for (const QString &entry : entries) {
        bool ok = false;
        const int idx = QStringView(entry).mid(5).toInt(&ok);
        items.push_back({ok, idx, entry});
    }

    std::sort(items.begin(), items.end(), [](const NumberedEntry &a, const NumberedEntry &b) {
        if (a.numeric != b.numeric)
            return a.numeric;
        if (a.numeric && a.index != b.index)
            return a.index < b.index;
        return a.name < b.name;
    });

    QStringList paths;
    paths.reserve(items.size());
    for (const NumberedEntry &item : items)
        paths.push_back(inputDir.filePath(item.name));
    return paths;
}

QString queryDeviceName(int fd)
{
    char rawName[256] = {};
    if (::ioctl(fd, EVIOCGNAME(sizeof(rawName) - 1), rawName) >= 0) {
        const QString trimmed = QString::fromUtf8(rawName).trimmed();
        if (!trimmed.isEmpty())
            return trimmed;
    }
    return QStringLiteral("Unknown evdev pen");
}

void readAxisRange(int fd, const unsigned long *absBits, quint16 axis, AxisRange &outRange, qint32 *outValue = nullptr)
{
    if (!testBit(axis, absBits))
        return;
    struct input_absinfo absInfo{};
    if (::ioctl(fd, EVIOCGABS(axis), &absInfo) == 0) {
        outRange.min = absInfo.minimum;
        outRange.max = absInfo.maximum;
        if (outValue)
            *outValue = absInfo.value;
    }
}

DigitizerInfo queryDigitizerInfo(int fd, const unsigned long *absBits)
{
    DigitizerInfo info;
    readAxisRange(fd, absBits, ABS_X, info.x);
    readAxisRange(fd, absBits, ABS_Y, info.y);
    readAxisRange(fd, absBits, ABS_PRESSURE, info.pressure);
    readAxisRange(fd, absBits, ABS_TILT_X, info.tiltX);
    readAxisRange(fd, absBits, ABS_TILT_Y, info.tiltY);
    readAxisRange(fd, absBits, ABS_DISTANCE, info.distance);
    return info;
}

bool probePenCapabilities(int fd, unsigned long (&absBits)[bitsToLongs(ABS_CNT)])
{
    unsigned long evBits[bitsToLongs(EV_CNT)] = {};
    if (::ioctl(fd, EVIOCGBIT(0, sizeof(evBits)), evBits) < 0)
        return false;
    if (!testBit(EV_ABS, evBits) || !testBit(EV_KEY, evBits))
        return false;

    std::memset(absBits, 0, sizeof(absBits));
    if (::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits) < 0)
        return false;
    if (!testBit(ABS_X, absBits) || !testBit(ABS_Y, absBits) || !testBit(ABS_PRESSURE, absBits))
        return false;

    unsigned long keyBits[bitsToLongs(KEY_CNT)] = {};
    if (::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) < 0)
        return false;
    if (!testBit(BTN_TOOL_PEN, keyBits))
        return false;

    return true;
}

std::optional<StylusSample> seedParserState(int fd, const unsigned long *absBits, EvdevParser &parser)
{
    const quint16 axes[] = {ABS_X, ABS_Y, ABS_PRESSURE, ABS_TILT_X, ABS_TILT_Y, ABS_DISTANCE};
    for (quint16 axis : axes) {
        if (!testBit(axis, absBits))
            continue;
        struct input_absinfo absInfo{};
        if (::ioctl(fd, EVIOCGABS(axis), &absInfo) == 0)
            (void)parser.feed(RawEvent{0, EV_ABS, axis, absInfo.value});
    }

    unsigned long keyState[bitsToLongs(KEY_CNT)] = {};
    if (::ioctl(fd, EVIOCGKEY(sizeof(keyState)), keyState) >= 0) {
        const quint16 buttons[] = {BTN_TOOL_PEN, BTN_TOOL_RUBBER, BTN_TOUCH, BTN_STYLUS};
        for (quint16 btn : buttons)
            (void)parser.feed(RawEvent{0, EV_KEY, btn, testBit(btn, keyState) ? 1 : 0});
    }

    return parser.feed(RawEvent{0, EV_SYN, SYN_REPORT, 0});
}

void waitStoppableMs(int wakeReadFd, const std::atomic_bool &stopFlag, int timeoutMs)
{
    if (stopFlag.load(std::memory_order_acquire))
        return;
    if (wakeReadFd < 0) {
        QThread::msleep(static_cast<unsigned long>(timeoutMs));
        return;
    }
    struct pollfd pfd{};
    pfd.fd = wakeReadFd;
    pfd.events = POLLIN;
    const int rc = ::poll(&pfd, 1, timeoutMs);
    if (rc > 0 && (pfd.revents & (POLLIN | POLLERR | POLLHUP)))
        drainFd(wakeReadFd);
}

#endif // Q_OS_LINUX

} // namespace

StylusInputThread::StylusInputThread(QObject *parent)
    : QThread(parent)
{
    qRegisterMetaType<fab::input::StylusSample>("fab::input::StylusSample");
    qRegisterMetaType<fab::input::StylusSample>();

#ifdef Q_OS_LINUX
    if (::pipe(m_wakePipe) == 0) {
        setCloexecAndNonblock(m_wakePipe[0]);
        setCloexecAndNonblock(m_wakePipe[1]);
    } else {
        m_wakePipe[0] = -1;
        m_wakePipe[1] = -1;
    }
#endif
}

StylusInputThread::~StylusInputThread()
{
    stop();
    wait();

#ifdef Q_OS_LINUX
    if (m_wakePipe[0] >= 0) {
        ::close(m_wakePipe[0]);
        m_wakePipe[0] = -1;
    }
    if (m_wakePipe[1] >= 0) {
        ::close(m_wakePipe[1]);
        m_wakePipe[1] = -1;
    }
#endif
}

bool StylusInputThread::isSupported()
{
#ifdef Q_OS_LINUX
    return true;
#else
    return false;
#endif
}

QString StylusInputThread::findPenDevice(QString *name, DigitizerInfo *info)
{
    if (name)
        name->clear();
    if (info)
        *info = {};

#ifdef Q_OS_LINUX
    const QStringList candidates = sortedEventNodes();
    for (const QString &devPath : candidates) {
        const QByteArray encoded = QFile::encodeName(devPath);
        const int fd = ::open(encoded.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;

        unsigned long absBits[bitsToLongs(ABS_CNT)] = {};
        if (!probePenCapabilities(fd, absBits)) {
            ::close(fd);
            continue;
        }

        if (name)
            *name = queryDeviceName(fd);
        if (info)
            *info = queryDigitizerInfo(fd, absBits);

        ::close(fd);
        return devPath;
    }
#endif

    return {};
}

void StylusInputThread::setCalibration(const Calibration &cal)
{
    {
        QMutexLocker<QMutex> locker(&s_calMutex);
        m_cal = cal;
    }
#ifdef Q_OS_LINUX
    if (m_wakePipe[1] >= 0) {
        const char wakeByte = 'c';
        if (::write(m_wakePipe[1], &wakeByte, 1) < 0) {
        }
    }
#endif
}

void StylusInputThread::stop()
{
    m_stop.store(true, std::memory_order_release);
#ifdef Q_OS_LINUX
    if (m_wakePipe[1] >= 0) {
        const char wakeByte = 's';
        if (::write(m_wakePipe[1], &wakeByte, 1) < 0) {
        }
    }
#endif
}

void StylusInputThread::run()
{
#ifdef Q_OS_LINUX
    const QString overridePath = m_path;
    bool reportedOpenFailure = false;

    while (!m_stop.load(std::memory_order_acquire)) {
        QString devName;
        DigitizerInfo devInfo;
        const QString targetPath = overridePath.isEmpty() ? findPenDevice(&devName, &devInfo) : overridePath;

        if (targetPath.isEmpty()) {
            if (!reportedOpenFailure) {
                emit failed(QStringLiteral("No evdev pen digitizer found under /dev/input/event*"));
                reportedOpenFailure = true;
            }
            waitStoppableMs(m_wakePipe[0], m_stop, 1000);
            continue;
        }

        const QByteArray encoded = QFile::encodeName(targetPath);
        // Open read-only + non-blocking without EVIOCGRAB so QPA can coexist.
        const int fd = ::open(encoded.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            const int err = errno;
            if (!reportedOpenFailure) {
                emit failed(QStringLiteral("Failed to open %1: %2")
                                .arg(targetPath, QString::fromLocal8Bit(std::strerror(err))));
                reportedOpenFailure = true;
            }
            waitStoppableMs(m_wakePipe[0], m_stop, 1000);
            continue;
        }

        reportedOpenFailure = false;

        unsigned long absBits[bitsToLongs(ABS_CNT)] = {};
        (void)::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits);
        if (devName.isEmpty())
            devName = queryDeviceName(fd);
        if (!overridePath.isEmpty())
            devInfo = queryDigitizerInfo(fd, absBits);

        emit deviceOpened(targetPath, devName);

        EvdevParser parser(devInfo, readCalibrationThreadSafe(m_cal));
        if (const auto seeded = seedParserState(fd, absBits, parser)) {
            if (seeded->inProximity || seeded->touching)
                emit sample(*seeded);
        }

        bool needResync = false;
        bool deviceLost = false;

        while (!m_stop.load(std::memory_order_acquire) && !deviceLost) {
            struct pollfd pfds[2] = {};
            pfds[0].fd = fd;
            pfds[0].events = POLLIN;
            nfds_t nfds = 1;
            if (m_wakePipe[0] >= 0) {
                pfds[1].fd = m_wakePipe[0];
                pfds[1].events = POLLIN;
                nfds = 2;
            }

            const int pollRc = ::poll(pfds, nfds, -1);
            if (pollRc < 0) {
                if (errno == EINTR)
                    continue;
                emit failed(QStringLiteral("poll() failed on %1: %2")
                                .arg(targetPath, QString::fromLocal8Bit(std::strerror(errno))));
                deviceLost = true;
                break;
            }

            if (nfds == 2 && (pfds[1].revents & (POLLIN | POLLERR | POLLHUP))) {
                drainFd(m_wakePipe[0]);
                if (m_stop.load(std::memory_order_acquire))
                    break;
                parser.setCalibration(readCalibrationThreadSafe(m_cal));
            }

            if (pfds[0].revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) {
                parser.setCalibration(readCalibrationThreadSafe(m_cal));

                struct input_event events[64];
                while (!m_stop.load(std::memory_order_acquire)) {
                    const ssize_t bytesRead = ::read(fd, events, sizeof(events));
                    if (bytesRead < 0) {
                        const int err = errno;
                        if (err == EINTR)
                            continue;
                        if (err == EAGAIN || err == EWOULDBLOCK)
                            break;
                        if (err != ENODEV) {
                            emit failed(QStringLiteral("Read error on %1: %2")
                                            .arg(targetPath, QString::fromLocal8Bit(std::strerror(err))));
                        }
                        deviceLost = true;
                        break;
                    }
                    if (bytesRead == 0) {
                        deviceLost = true;
                        break;
                    }

                    const size_t count = static_cast<size_t>(bytesRead) / sizeof(struct input_event);
                    for (size_t i = 0; i < count; ++i) {
                        const struct input_event &ie = events[i];
                        const qint64 timeUs = static_cast<qint64>(ie.input_event_sec) * 1'000'000LL
                            + static_cast<qint64>(ie.input_event_usec);

                        if (ie.type == EV_SYN && ie.code == SYN_DROPPED)
                            needResync = true;

                        const std::optional<StylusSample> decoded =
                            parser.feed(RawEvent{timeUs, ie.type, ie.code, ie.value});
                        if (decoded)
                            emit sample(*decoded);

                        if (needResync && ie.type == EV_SYN && ie.code == SYN_REPORT) {
                            needResync = false;
                            if (const auto resynced = seedParserState(fd, absBits, parser))
                                emit sample(*resynced);
                        }
                    }
                }
            }
        }

        ::close(fd);

        if (!m_stop.load(std::memory_order_acquire) && deviceLost)
            waitStoppableMs(m_wakePipe[0], m_stop, 1000);
    }
#endif
}

} // namespace fab::input
