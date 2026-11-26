#include "evdevparser.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

namespace fab::input {

namespace {

constexpr AxisRange kFallbackX{0, 20967};
constexpr AxisRange kFallbackY{0, 15725};
constexpr AxisRange kFallbackPressure{0, 4095};
constexpr AxisRange kFallbackTilt{-6400, 6400};

// Private packet-state tags stored in m_pending.timeUs (never exposed; m_state
// and emitted StylusSample always carry real event timestamps).
constexpr qint64 kStateSynced = 0;
constexpr qint64 kStateInitial = -1;
constexpr qint64 kDropSynced = -2;
constexpr qint64 kDropInitial = -3;

AxisRange effectiveRange(const AxisRange &r, const AxisRange &fallback)
{
    return r.isValid() ? r : fallback;
}

qint32 rangeMidpoint(const AxisRange &r)
{
    return static_cast<qint32>((static_cast<qint64>(r.min) + static_cast<qint64>(r.max)) / 2);
}

double normaliseUnit(qint32 raw, const AxisRange &r)
{
    const double span = static_cast<double>(r.max) - static_cast<double>(r.min);
    if (span <= 0.0)
        return 0.0;
    const double n = (static_cast<double>(raw) - static_cast<double>(r.min)) / span;
    return std::clamp(n, 0.0, 1.0);
}

double normaliseCentered(qint32 raw, const AxisRange &r)
{
    const double halfSpan = 0.5 * (static_cast<double>(r.max) - static_cast<double>(r.min));
    if (halfSpan <= 0.0)
        return 0.0;
    const double mid = 0.5 * (static_cast<double>(r.min) + static_cast<double>(r.max));
    const double n = (static_cast<double>(raw) - mid) / halfSpan;
    return std::clamp(n, -1.0, 1.0);
}

bool sampleStateEqual(const StylusSample &a, const StylusSample &b)
{
    return a.x == b.x
        && a.y == b.y
        && a.pressure == b.pressure
        && a.tiltX == b.tiltX
        && a.tiltY == b.tiltY
        && a.inProximity == b.inProximity
        && a.touching == b.touching
        && a.eraser == b.eraser
        && a.button == b.button;
}

} // namespace

Calibration Calibration::load(const QString &path)
{
    Calibration cal;
    if (path.isEmpty())
        return cal;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return cal;

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return cal;

    const QJsonObject obj = doc.object();

    const auto readBool = [&](QLatin1StringView key, bool &dst) {
        const QJsonValue v = obj.value(key);
        if (v.isBool())
            dst = v.toBool();
    };
    const auto readDouble = [&](QLatin1StringView key, double &dst) {
        const QJsonValue v = obj.value(key);
        if (v.isDouble()) {
            const double d = v.toDouble();
            if (std::isfinite(d))
                dst = d;
        }
    };
    const auto readPositiveInt = [&](QLatin1StringView key, int &dst) {
        const QJsonValue v = obj.value(key);
        if (v.isDouble()) {
            const double d = v.toDouble();
            if (std::isfinite(d) && d >= 1.0 && d <= 1'000'000.0) {
                const int iv = static_cast<int>(d);
                if (iv > 0 && static_cast<double>(iv) == d)
                    dst = iv;
            }
        }
    };

    readBool(QLatin1StringView("swapXY"), cal.swapXY);
    readBool(QLatin1StringView("invertX"), cal.invertX);
    readBool(QLatin1StringView("invertY"), cal.invertY);
    readDouble(QLatin1StringView("scaleX"), cal.scaleX);
    readDouble(QLatin1StringView("scaleY"), cal.scaleY);
    readDouble(QLatin1StringView("offsetX"), cal.offsetX);
    readDouble(QLatin1StringView("offsetY"), cal.offsetY);
    readPositiveInt(QLatin1StringView("screenWidth"), cal.screenWidth);
    readPositiveInt(QLatin1StringView("screenHeight"), cal.screenHeight);

    return cal;
}

bool Calibration::save(const QString &path) const
{
    if (path.isEmpty())
        return false;

    const QFileInfo fi(path);
    QDir dir = fi.dir();
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
        return false;

    QJsonObject obj;
    obj.insert(QStringLiteral("swapXY"), swapXY);
    obj.insert(QStringLiteral("invertX"), invertX);
    obj.insert(QStringLiteral("invertY"), invertY);
    obj.insert(QStringLiteral("scaleX"), scaleX);
    obj.insert(QStringLiteral("scaleY"), scaleY);
    obj.insert(QStringLiteral("offsetX"), offsetX);
    obj.insert(QStringLiteral("offsetY"), offsetY);
    obj.insert(QStringLiteral("screenWidth"), screenWidth);
    obj.insert(QStringLiteral("screenHeight"), screenHeight);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size())
        return false;

    return file.commit();
}

EvdevParser::EvdevParser(const DigitizerInfo &info, const Calibration &cal)
    : m_info(info)
    , m_cal(cal)
{
    const AxisRange rx = effectiveRange(m_info.x, kFallbackX);
    const AxisRange ry = effectiveRange(m_info.y, kFallbackY);
    const AxisRange rp = effectiveRange(m_info.pressure, kFallbackPressure);
    const AxisRange rtx = effectiveRange(m_info.tiltX, kFallbackTilt);
    const AxisRange rty = effectiveRange(m_info.tiltY, kFallbackTilt);

    m_rawX = rx.min;
    m_rawY = ry.min;
    m_rawPressure = rp.min;
    m_rawTiltX = rangeMidpoint(rtx);
    m_rawTiltY = rangeMidpoint(rty);

    recompute();
    m_state = m_pending;
    m_state.timeUs = 0;
    m_pending.timeUs = kStateInitial;
}

std::optional<StylusSample> EvdevParser::feed(const RawEvent &ev)
{
    const bool dropping = (m_pending.timeUs == kDropSynced || m_pending.timeUs == kDropInitial);

    if (ev.type == codes::EV_SYN) {
        if (ev.code == codes::SYN_DROPPED) {
            const AxisRange rx = effectiveRange(m_info.x, kFallbackX);
            const AxisRange ry = effectiveRange(m_info.y, kFallbackY);
            const AxisRange rp = effectiveRange(m_info.pressure, kFallbackPressure);
            const AxisRange rtx = effectiveRange(m_info.tiltX, kFallbackTilt);
            const AxisRange rty = effectiveRange(m_info.tiltY, kFallbackTilt);

            const bool hadCommit = (m_pending.timeUs == kStateSynced || m_pending.timeUs == kDropSynced);
            if (!hadCommit) {
                m_rawX = rx.min;
                m_rawY = ry.min;
                m_rawPressure = rp.min;
                m_rawTiltX = rangeMidpoint(rtx);
                m_rawTiltY = rangeMidpoint(rty);
            } else {
                const int w = m_cal.screenWidth > 0 ? m_cal.screenWidth : 2160;
                const int h = m_cal.screenHeight > 0 ? m_cal.screenHeight : 1620;
                double nx = (m_cal.scaleX != 0.0)
                    ? std::clamp((m_state.x / static_cast<double>(w) - m_cal.offsetX) / m_cal.scaleX, 0.0, 1.0)
                    : 0.0;
                double ny = (m_cal.scaleY != 0.0)
                    ? std::clamp((m_state.y / static_cast<double>(h) - m_cal.offsetY) / m_cal.scaleY, 0.0, 1.0)
                    : 0.0;
                if (m_cal.invertX)
                    nx = 1.0 - nx;
                if (m_cal.invertY)
                    ny = 1.0 - ny;
                if (m_cal.swapXY)
                    std::swap(nx, ny);

                m_rawX = rx.min + static_cast<qint32>(std::lround(nx * (static_cast<double>(rx.max) - rx.min)));
                m_rawY = ry.min + static_cast<qint32>(std::lround(ny * (static_cast<double>(ry.max) - ry.min)));
                m_rawPressure = rp.min
                    + static_cast<qint32>(std::lround(m_state.pressure * (static_cast<double>(rp.max) - rp.min)));
                m_rawTiltX = rtx.min
                    + static_cast<qint32>(
                        std::lround((m_state.tiltX + 1.0) * 0.5 * (static_cast<double>(rtx.max) - rtx.min)));
                m_rawTiltY = rty.min
                    + static_cast<qint32>(
                        std::lround((m_state.tiltY + 1.0) * 0.5 * (static_cast<double>(rty.max) - rty.min)));
            }

            m_pending = m_state;
            m_pending.timeUs = hadCommit ? kDropSynced : kDropInitial;
            m_dirty = false;
            return std::nullopt;
        }

        if (ev.code == codes::SYN_REPORT) {
            if (dropping) {
                const qint64 restoredTag = (m_pending.timeUs == kDropInitial) ? kStateInitial : kStateSynced;
                m_pending = m_state;
                m_pending.timeUs = restoredTag;
                m_dirty = false;
                return std::nullopt;
            }

            if (!m_dirty)
                return std::nullopt;

            recompute();

            const bool firstReport = (m_pending.timeUs == kStateInitial);
            if (!firstReport && sampleStateEqual(m_pending, m_state)) {
                m_dirty = false;
                return std::nullopt;
            }

            StylusSample committed = m_pending;
            committed.timeUs = ev.timeUs;
            m_state = committed;
            m_pending = committed;
            m_pending.timeUs = kStateSynced;
            m_dirty = false;
            return committed;
        }

        return std::nullopt;
    }

    if (dropping)
        return std::nullopt;

    if (ev.type == codes::EV_ABS) {
        switch (ev.code) {
        case codes::ABS_X:
            m_rawX = ev.value;
            m_dirty = true;
            break;
        case codes::ABS_Y:
            m_rawY = ev.value;
            m_dirty = true;
            break;
        case codes::ABS_PRESSURE:
            m_rawPressure = ev.value;
            m_dirty = true;
            break;
        case codes::ABS_TILT_X:
            m_rawTiltX = ev.value;
            m_dirty = true;
            break;
        case codes::ABS_TILT_Y:
            m_rawTiltY = ev.value;
            m_dirty = true;
            break;
        case codes::ABS_DISTANCE:
            // Hover distance is a valid digitizer axis; StylusSample tracks
            // proximity via BTN_TOOL_PEN / BTN_TOOL_RUBBER rather than raw z.
            break;
        default:
            break;
        }
        return std::nullopt;
    }

    if (ev.type == codes::EV_KEY) {
        const bool pressed = (ev.value != 0);
        switch (ev.code) {
        case codes::BTN_TOOL_PEN:
            if (pressed) {
                m_pending.inProximity = true;
                m_pending.eraser = false;
            } else if (!m_pending.eraser) {
                m_pending.inProximity = false;
            }
            m_dirty = true;
            break;
        case codes::BTN_TOOL_RUBBER:
            if (pressed) {
                m_pending.inProximity = true;
                m_pending.eraser = true;
            } else if (m_pending.eraser) {
                m_pending.eraser = false;
                m_pending.inProximity = false;
            }
            m_dirty = true;
            break;
        case codes::BTN_TOUCH:
            m_pending.touching = pressed;
            m_dirty = true;
            break;
        case codes::BTN_STYLUS:
            m_pending.button = pressed;
            m_dirty = true;
            break;
        default:
            break;
        }
        return std::nullopt;
    }

    return std::nullopt;
}

void EvdevParser::recompute()
{
    const AxisRange rx = effectiveRange(m_info.x, kFallbackX);
    const AxisRange ry = effectiveRange(m_info.y, kFallbackY);
    const AxisRange rp = effectiveRange(m_info.pressure, kFallbackPressure);
    const AxisRange rtx = effectiveRange(m_info.tiltX, kFallbackTilt);
    const AxisRange rty = effectiveRange(m_info.tiltY, kFallbackTilt);

    double nx = normaliseUnit(m_rawX, rx);
    double ny = normaliseUnit(m_rawY, ry);

    if (m_cal.swapXY)
        std::swap(nx, ny);
    if (m_cal.invertX)
        nx = 1.0 - nx;
    if (m_cal.invertY)
        ny = 1.0 - ny;

    const int w = m_cal.screenWidth > 0 ? m_cal.screenWidth : 2160;
    const int h = m_cal.screenHeight > 0 ? m_cal.screenHeight : 1620;
    const double scaleX = std::isfinite(m_cal.scaleX) ? m_cal.scaleX : 1.0;
    const double scaleY = std::isfinite(m_cal.scaleY) ? m_cal.scaleY : 1.0;
    const double offsetX = std::isfinite(m_cal.offsetX) ? m_cal.offsetX : 0.0;
    const double offsetY = std::isfinite(m_cal.offsetY) ? m_cal.offsetY : 0.0;

    const double maxScreenX = std::nextafter(static_cast<double>(w), 0.0);
    const double maxScreenY = std::nextafter(static_cast<double>(h), 0.0);

    const double rawScreenX = (nx * scaleX + offsetX) * static_cast<double>(w);
    const double rawScreenY = (ny * scaleY + offsetY) * static_cast<double>(h);

    m_pending.x = std::clamp(rawScreenX, 0.0, maxScreenX);
    m_pending.y = std::clamp(rawScreenY, 0.0, maxScreenY);
    m_pending.pressure = normaliseUnit(m_rawPressure, rp);
    m_pending.tiltX = normaliseCentered(m_rawTiltX, rtx);
    m_pending.tiltY = normaliseCentered(m_rawTiltY, rty);
}

} // namespace fab::input
