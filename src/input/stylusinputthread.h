#pragma once

#include "evdevparser.h"

#include <QMetaType>
#include <QString>
#include <QThread>

#include <atomic>

Q_DECLARE_METATYPE(fab::input::StylusSample)

namespace fab::input {

// Dedicated reader for the Paper Pro's pen digitizer on /dev/input/event*.
// Auto-detects the node exposing ABS_X/ABS_Y/ABS_PRESSURE + BTN_TOOL_PEN,
// decodes it with EvdevParser and emits samples (queued to the GUI thread).
// Linux only; on other platforms isSupported() is false and start() is a
// no-op. Does not EVIOCGRAB, so it can coexist with the QPA plugin.
class StylusInputThread : public QThread
{
    Q_OBJECT
public:
    explicit StylusInputThread(QObject *parent = nullptr);
    ~StylusInputThread() override;

    static bool isSupported();
    // Path of the first matching device, or empty. `name` receives its name.
    static QString findPenDevice(QString *name = nullptr, DigitizerInfo *info = nullptr);

    void setDevicePath(const QString &path) { m_path = path; } // optional override
    void setCalibration(const Calibration &cal);
    void stop();

signals:
    void sample(const fab::input::StylusSample &sample);
    void deviceOpened(const QString &path, const QString &name);
    void failed(const QString &message);

protected:
    void run() override;

private:
    QString m_path;
    Calibration m_cal;
    std::atomic_bool m_stop{false};
    int m_wakePipe[2] = {-1, -1};
};

} // namespace fab::input
