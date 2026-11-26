#pragma once

#include <QString>
#include <QtGlobal>

#include <optional>

// Platform-independent evdev decoding for the Paper Pro digitizer. Mirrors
// the subset of <linux/input-event-codes.h> we need so it builds and is
// unit-testable on any OS.
namespace fab::input {

namespace codes {
constexpr quint16 EV_SYN = 0x00;
constexpr quint16 EV_KEY = 0x01;
constexpr quint16 EV_ABS = 0x03;
constexpr quint16 SYN_REPORT = 0;
constexpr quint16 SYN_DROPPED = 3;
constexpr quint16 ABS_X = 0x00;
constexpr quint16 ABS_Y = 0x01;
constexpr quint16 ABS_PRESSURE = 0x18;
constexpr quint16 ABS_DISTANCE = 0x19;
constexpr quint16 ABS_TILT_X = 0x1a;
constexpr quint16 ABS_TILT_Y = 0x1b;
constexpr quint16 ABS_MT_SLOT = 0x2f;
constexpr quint16 ABS_MT_POSITION_X = 0x35;
constexpr quint16 ABS_MT_POSITION_Y = 0x36;
constexpr quint16 ABS_MT_TRACKING_ID = 0x39;
constexpr quint16 BTN_TOOL_PEN = 0x140;
constexpr quint16 BTN_TOOL_RUBBER = 0x141;
constexpr quint16 BTN_TOUCH = 0x14a;
constexpr quint16 BTN_STYLUS = 0x14b;
constexpr quint16 BTN_STYLUS2 = 0x14c;
} // namespace codes

struct RawEvent {
    qint64 timeUs = 0;
    quint16 type = 0;
    quint16 code = 0;
    qint32 value = 0;
};

struct AxisRange {
    qint32 min = 0;
    qint32 max = 0;
    bool isValid() const { return max > min; }
};

struct DigitizerInfo {
    AxisRange x, y, pressure, tiltX, tiltY, distance;
};

// Maps raw digitizer coordinates to screen pixels:
//   n = normalised raw (0..1); optional swap/invert; then
//   screen = (n * scale + offset) * screenSize
struct Calibration {
    bool swapXY = false;
    bool invertX = false;
    bool invertY = false;
    double scaleX = 1.0, scaleY = 1.0;
    double offsetX = 0.0, offsetY = 0.0; // fractions of the screen
    int screenWidth = 2160;
    int screenHeight = 1620;

    static Calibration load(const QString &path); // JSON; defaults when missing
    bool save(const QString &path) const;
};

struct StylusSample {
    double x = 0.0, y = 0.0; // screen px
    double pressure = 0.0;   // 0..1
    double tiltX = 0.0, tiltY = 0.0; // -1..1 (fraction of axis range around centre)
    bool inProximity = false; // BTN_TOOL_PEN / BTN_TOOL_RUBBER held
    bool touching = false;    // BTN_TOUCH
    bool eraser = false;      // BTN_TOOL_RUBBER
    bool button = false;      // BTN_STYLUS
    qint64 timeUs = 0;
};

class EvdevParser
{
public:
    EvdevParser(const DigitizerInfo &info = {}, const Calibration &cal = {});
    void setInfo(const DigitizerInfo &info) { m_info = info; }
    void setCalibration(const Calibration &cal) { m_cal = cal; }
    const Calibration &calibration() const { return m_cal; }
    // Feed one event; returns the new sample on SYN_REPORT when anything
    // changed since the last report. SYN_DROPPED resets pending state.
    std::optional<StylusSample> feed(const RawEvent &ev);
    const StylusSample &state() const { return m_state; }

private:
    void recompute();
    DigitizerInfo m_info;
    Calibration m_cal;
    qint32 m_rawX = 0, m_rawY = 0, m_rawPressure = 0, m_rawTiltX = 0, m_rawTiltY = 0;
    StylusSample m_state;
    StylusSample m_pending;
    bool m_dirty = false;
};

} // namespace fab::input
