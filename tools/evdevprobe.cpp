#include "evdevparser.h"
#include "stylusinputthread.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSocketNotifier>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cstdio>

#ifdef Q_OS_LINUX
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace {

using fab::input::Calibration;
using fab::input::StylusInputThread;

void printCalibration(const Calibration &cal, const QString &sourceLabel)
{
    std::printf("Calibration (%s): screen=%dx%d swapXY=%d invertX=%d invertY=%d "
                "scale=(%.4f, %.4f) offset=(%.4f, %.4f)\n",
                qPrintable(sourceLabel),
                cal.screenWidth,
                cal.screenHeight,
                cal.swapXY ? 1 : 0,
                cal.invertX ? 1 : 0,
                cal.invertY ? 1 : 0,
                cal.scaleX,
                cal.scaleY,
                cal.offsetX,
                cal.offsetY);
}

#ifdef Q_OS_LINUX

int g_signalPipe[2] = {-1, -1};

void handleSignal(int)
{
    if (g_signalPipe[1] >= 0) {
        const char byte = 1;
        if (::write(g_signalPipe[1], &byte, 1) < 0) {
        }
    }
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

QStringList sortedEventPaths()
{
    QDir dir(QStringLiteral("/dev/input"));
    const QStringList entries = dir.entryList(
        {QStringLiteral("event*")},
        QDir::System | QDir::Files | QDir::NoDotAndDotDot);

    struct Entry {
        bool numeric = false;
        int index = 0;
        QString name;
    };
    QVector<Entry> sorted;
    sorted.reserve(entries.size());
    for (const QString &e : entries) {
        bool ok = false;
        const int idx = QStringView(e).mid(5).toInt(&ok);
        sorted.push_back({ok, idx, e});
    }
    std::sort(sorted.begin(), sorted.end(), [](const Entry &a, const Entry &b) {
        if (a.numeric != b.numeric)
            return a.numeric;
        if (a.numeric && a.index != b.index)
            return a.index < b.index;
        return a.name < b.name;
    });

    QStringList out;
    out.reserve(sorted.size());
    for (const Entry &e : sorted)
        out.push_back(dir.filePath(e.name));
    return out;
}

void printAxisIfPresent(int fd, const unsigned long *absBits, quint16 code, const char *label)
{
    if (!testBit(code, absBits))
        return;
    struct input_absinfo ai{};
    if (::ioctl(fd, EVIOCGABS(code), &ai) == 0) {
        std::printf("    %-14s min=%d max=%d val=%d res=%d\n",
                    label, ai.minimum, ai.maximum, ai.value, ai.resolution);
    }
}

void listEvdevDevices()
{
    const QStringList paths = sortedEventPaths();
    if (paths.isEmpty()) {
        std::puts("No /dev/input/event* nodes found.");
        return;
    }

    std::printf("Scanning %lld /dev/input/event* node(s):\n", static_cast<long long>(paths.size()));
    for (const QString &path : paths) {
        const QByteArray encoded = QFile::encodeName(path);
        const int fd = ::open(encoded.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            std::printf("  %s: [cannot open: %s]\n", qPrintable(path), std::strerror(errno));
            continue;
        }

        char nameBuf[256] = {};
        if (::ioctl(fd, EVIOCGNAME(sizeof(nameBuf) - 1), nameBuf) < 0)
            std::snprintf(nameBuf, sizeof(nameBuf), "Unknown");

        unsigned long evBits[bitsToLongs(EV_CNT)] = {};
        unsigned long absBits[bitsToLongs(ABS_CNT)] = {};
        unsigned long keyBits[bitsToLongs(KEY_CNT)] = {};
        (void)::ioctl(fd, EVIOCGBIT(0, sizeof(evBits)), evBits);
        if (testBit(EV_ABS, evBits))
            (void)::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits);
        if (testBit(EV_KEY, evBits))
            (void)::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits);

        const bool isPen = testBit(EV_ABS, evBits) && testBit(EV_KEY, evBits)
            && testBit(ABS_X, absBits) && testBit(ABS_Y, absBits)
            && testBit(ABS_PRESSURE, absBits) && testBit(BTN_TOOL_PEN, keyBits);

        QStringList caps;
        if (testBit(EV_SYN, evBits))
            caps << QStringLiteral("EV_SYN");
        if (testBit(EV_KEY, evBits))
            caps << QStringLiteral("EV_KEY");
        if (testBit(EV_ABS, evBits))
            caps << QStringLiteral("EV_ABS");
        if (testBit(BTN_TOOL_PEN, keyBits))
            caps << QStringLiteral("BTN_TOOL_PEN");
        if (testBit(BTN_TOOL_RUBBER, keyBits))
            caps << QStringLiteral("BTN_TOOL_RUBBER");
        if (testBit(BTN_TOUCH, keyBits))
            caps << QStringLiteral("BTN_TOUCH");
        if (testBit(BTN_STYLUS, keyBits))
            caps << QStringLiteral("BTN_STYLUS");
        if (testBit(BTN_STYLUS2, keyBits))
            caps << QStringLiteral("BTN_STYLUS2");
        if (testBit(ABS_MT_POSITION_X, absBits))
            caps << QStringLiteral("ABS_MT");

        std::printf("  %s: \"%s\"%s [%s]\n",
                    qPrintable(path),
                    nameBuf,
                    isPen ? " [PEN DIGITIZER]" : "",
                    qPrintable(caps.join(QStringLiteral(", "))));

        if (testBit(EV_ABS, evBits)) {
            printAxisIfPresent(fd, absBits, ABS_X, "ABS_X");
            printAxisIfPresent(fd, absBits, ABS_Y, "ABS_Y");
            printAxisIfPresent(fd, absBits, ABS_PRESSURE, "ABS_PRESSURE");
            printAxisIfPresent(fd, absBits, ABS_TILT_X, "ABS_TILT_X");
            printAxisIfPresent(fd, absBits, ABS_TILT_Y, "ABS_TILT_Y");
            printAxisIfPresent(fd, absBits, ABS_DISTANCE, "ABS_DISTANCE");
        }

        ::close(fd);
    }
}

#endif // Q_OS_LINUX

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("fabcad-evdev-probe"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.3.0"));

    QCommandLineParser cli;
    cli.setApplicationDescription(
        QStringLiteral("FabCAD raw evdev digitizer capability scanner and live stylus sample monitor."));
    cli.addHelpOption();
    cli.addVersionOption();

    const QCommandLineOption calOption(
        {QStringLiteral("c"), QStringLiteral("calibration")},
        QStringLiteral("Load screen calibration JSON from <path>."),
        QStringLiteral("path"));
    const QCommandLineOption devOption(
        {QStringLiteral("d"), QStringLiteral("device")},
        QStringLiteral("Override input device node (default: auto-detect pen digitizer)."),
        QStringLiteral("path"));
    const QCommandLineOption listOption(
        {QStringLiteral("l"), QStringLiteral("list")},
        QStringLiteral("List /dev/input/event* capabilities and exit without streaming samples."));

    cli.addOption(calOption);
    cli.addOption(devOption);
    cli.addOption(listOption);
    cli.process(app);

    const QString calPath = cli.value(calOption);
    const Calibration cal = calPath.isEmpty() ? Calibration{} : Calibration::load(calPath);
    printCalibration(cal, calPath.isEmpty() ? QStringLiteral("defaults") : calPath);

    if (!StylusInputThread::isSupported()) {
        std::puts("Raw Linux evdev input is not supported on this platform.");
        return 0;
    }

#ifdef Q_OS_LINUX
    listEvdevDevices();

    QString detectedName;
    fab::input::DigitizerInfo detectedInfo;
    const QString overrideDev = cli.value(devOption);
    const QString penPath = overrideDev.isEmpty()
        ? StylusInputThread::findPenDevice(&detectedName, &detectedInfo)
        : overrideDev;

    if (cli.isSet(listOption)) {
        if (penPath.isEmpty())
            std::puts("Auto-detect result: no pen digitizer found.");
        else
            std::printf("Auto-detect result: %s (%s)\n", qPrintable(penPath), qPrintable(detectedName));
        return 0;
    }

    if (penPath.isEmpty()) {
        std::puts("No pen digitizer available to monitor.");
        return 1;
    }

    StylusInputThread reader;
    if (!overrideDev.isEmpty())
        reader.setDevicePath(overrideDev);
    reader.setCalibration(cal);

    QObject::connect(&reader, &StylusInputThread::deviceOpened,
                     &app, [](const QString &path, const QString &name) {
        std::printf("Opened pen digitizer: %s (\"%s\") — streaming samples (Ctrl+C to quit)...\n",
                    qPrintable(path), qPrintable(name));
        std::fflush(stdout);
    });

    QObject::connect(&reader, &StylusInputThread::failed,
                     &app, [](const QString &msg) {
        std::fprintf(stderr, "evdev error: %s\n", qPrintable(msg));
    });

    QObject::connect(&reader, &StylusInputThread::sample,
                     &app, [](const fab::input::StylusSample &s) {
        std::printf("[%lld] x=%7.2f y=%7.2f p=%.3f tilt=(%+5.2f,%+5.2f) "
                    "prox=%d touch=%d eraser=%d btn=%d\n",
                    static_cast<long long>(s.timeUs),
                    s.x, s.y, s.pressure, s.tiltX, s.tiltY,
                    s.inProximity ? 1 : 0,
                    s.touching ? 1 : 0,
                    s.eraser ? 1 : 0,
                    s.button ? 1 : 0);
        std::fflush(stdout);
    });

    QSocketNotifier *sigNotifier = nullptr;
    if (::pipe(g_signalPipe) == 0) {
        (void)::fcntl(g_signalPipe[0], F_SETFL, O_NONBLOCK);
        (void)::fcntl(g_signalPipe[1], F_SETFL, O_NONBLOCK);
        sigNotifier = new QSocketNotifier(g_signalPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(sigNotifier, &QSocketNotifier::activated, &app, [&]() {
            char drain[16];
            while (::read(g_signalPipe[0], drain, sizeof(drain)) > 0) {
            }
            std::puts("\nStopping evdev monitor...");
            reader.stop();
            app.quit();
        });
        std::signal(SIGINT, handleSignal);
        std::signal(SIGTERM, handleSignal);
    }

    reader.start();
    const int rc = app.exec();
    reader.stop();
    reader.wait();

    if (g_signalPipe[0] >= 0)
        ::close(g_signalPipe[0]);
    if (g_signalPipe[1] >= 0)
        ::close(g_signalPipe[1]);
    return rc;
#else
    return 0;
#endif
}
