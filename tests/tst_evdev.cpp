#include "evdevparser.h"
#include "stylusinputthread.h"

#include <QElapsedTimer>
#include <QFile>
#include <QMetaType>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

namespace {

// Capture fab::input::codes constants before <linux/input.h> defines C macros
// with the same names on Linux.
constexpr quint16 kEvSyn = fab::input::codes::EV_SYN;
constexpr quint16 kEvKey = fab::input::codes::EV_KEY;
constexpr quint16 kEvAbs = fab::input::codes::EV_ABS;
constexpr quint16 kSynReport = fab::input::codes::SYN_REPORT;
constexpr quint16 kSynDropped = fab::input::codes::SYN_DROPPED;
constexpr quint16 kAbsX = fab::input::codes::ABS_X;
constexpr quint16 kAbsY = fab::input::codes::ABS_Y;
constexpr quint16 kAbsPressure = fab::input::codes::ABS_PRESSURE;
constexpr quint16 kAbsDistance = fab::input::codes::ABS_DISTANCE;
constexpr quint16 kAbsTiltX = fab::input::codes::ABS_TILT_X;
constexpr quint16 kAbsTiltY = fab::input::codes::ABS_TILT_Y;
constexpr quint16 kBtnToolPen = fab::input::codes::BTN_TOOL_PEN;
constexpr quint16 kBtnToolRubber = fab::input::codes::BTN_TOOL_RUBBER;
constexpr quint16 kBtnTouch = fab::input::codes::BTN_TOUCH;
constexpr quint16 kBtnStylus = fab::input::codes::BTN_STYLUS;
constexpr quint16 kBtnStylus2 = fab::input::codes::BTN_STYLUS2;

} // namespace

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <linux/input.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef input_event_sec
#define input_event_sec time.tv_sec
#define input_event_usec time.tv_usec
#endif

static_assert(kEvSyn == EV_SYN);
static_assert(kEvKey == EV_KEY);
static_assert(kEvAbs == EV_ABS);
static_assert(kSynReport == SYN_REPORT);
static_assert(kSynDropped == SYN_DROPPED);
static_assert(kAbsX == ABS_X);
static_assert(kAbsY == ABS_Y);
static_assert(kAbsPressure == ABS_PRESSURE);
static_assert(kAbsDistance == ABS_DISTANCE);
static_assert(kAbsTiltX == ABS_TILT_X);
static_assert(kAbsTiltY == ABS_TILT_Y);
static_assert(kBtnToolPen == BTN_TOOL_PEN);
static_assert(kBtnToolRubber == BTN_TOOL_RUBBER);
static_assert(kBtnTouch == BTN_TOUCH);
static_assert(kBtnStylus == BTN_STYLUS);
static_assert(kBtnStylus2 == BTN_STYLUS2);
#endif

using fab::input::AxisRange;
using fab::input::Calibration;
using fab::input::DigitizerInfo;
using fab::input::EvdevParser;
using fab::input::RawEvent;
using fab::input::StylusInputThread;
using fab::input::StylusSample;

namespace {

DigitizerInfo makePaperProDigitizer()
{
    DigitizerInfo info;
    info.x = {0, 20967};
    info.y = {0, 15725};
    info.pressure = {0, 4095};
    info.tiltX = {-6400, 6400};
    info.tiltY = {-6400, 6400};
    info.distance = {0, 255};
    return info;
}

DigitizerInfo makeEvenDigitizer()
{
    DigitizerInfo info;
    info.x = {0, 2160};
    info.y = {0, 1620};
    info.pressure = {0, 4000};
    info.tiltX = {-6400, 6400};
    info.tiltY = {-6400, 6400};
    info.distance = {0, 100};
    return info;
}

constexpr double kEps = 1e-6;

} // namespace

class TstEvdev : public QObject
{
    Q_OBJECT

private slots:
    void proximityTouchLiftLifecycle();
    void eraserToolLifecycle();
    void synReportBatchingAndDeduplication();
    void synDroppedRecovery();
    void calibrationIdentityMapping();
    void calibrationSwapInvertScaleOffset();
    void pressureAndTiltNormalisation();
    void invalidRangeSafety();
    void calibrationJsonRoundTrip();
    void stylusThreadLifecycleAndLiveStream();
};

void TstEvdev::proximityTouchLiftLifecycle()
{
    EvdevParser parser(makeEvenDigitizer());

    // 1. Stylus enters proximity hovering at (540, 405).
    QVERIFY(!parser.feed({1000, kEvKey, kBtnToolPen, 1}).has_value());
    QVERIFY(!parser.feed({1000, kEvAbs, kAbsX, 540}).has_value());
    QVERIFY(!parser.feed({1000, kEvAbs, kAbsY, 405}).has_value());
    QVERIFY(!parser.feed({1000, kEvAbs, kAbsDistance, 40}).has_value());
    auto s1 = parser.feed({1050, kEvSyn, kSynReport, 0});
    QVERIFY(s1.has_value());
    QVERIFY(s1->inProximity);
    QVERIFY(!s1->touching);
    QVERIFY(!s1->eraser);
    QVERIFY(!s1->button);
    QVERIFY(std::abs(s1->x - 540.0) < kEps);
    QVERIFY(std::abs(s1->y - 405.0) < kEps);
    QVERIFY(std::abs(s1->pressure - 0.0) < kEps);
    QCOMPARE(s1->timeUs, 1050LL);

    // 2. Stylus touches surface with half pressure.
    QVERIFY(!parser.feed({2000, kEvKey, kBtnTouch, 1}).has_value());
    QVERIFY(!parser.feed({2000, kEvAbs, kAbsPressure, 2000}).has_value());
    QVERIFY(!parser.feed({2000, kEvAbs, kAbsDistance, 0}).has_value());
    auto s2 = parser.feed({2010, kEvSyn, kSynReport, 0});
    QVERIFY(s2.has_value());
    QVERIFY(s2->inProximity);
    QVERIFY(s2->touching);
    QVERIFY(!s2->eraser);
    QVERIFY(std::abs(s2->pressure - 0.5) < kEps);
    QCOMPARE(s2->timeUs, 2010LL);

    // 3. Drag stroke while pressing barrel button (BTN_STYLUS).
    QVERIFY(!parser.feed({3000, kEvAbs, kAbsX, 1080}).has_value());
    QVERIFY(!parser.feed({3000, kEvAbs, kAbsY, 810}).has_value());
    QVERIFY(!parser.feed({3000, kEvAbs, kAbsPressure, 4000}).has_value());
    QVERIFY(!parser.feed({3000, kEvKey, kBtnStylus, 1}).has_value());
    auto s3 = parser.feed({3025, kEvSyn, kSynReport, 0});
    QVERIFY(s3.has_value());
    QVERIFY(s3->inProximity);
    QVERIFY(s3->touching);
    QVERIFY(s3->button);
    QVERIFY(std::abs(s3->x - 1080.0) < kEps);
    QVERIFY(std::abs(s3->y - 810.0) < kEps);
    QVERIFY(std::abs(s3->pressure - 1.0) < kEps);

    // 4. Lift tip back to hover and release barrel button.
    QVERIFY(!parser.feed({4000, kEvKey, kBtnTouch, 0}).has_value());
    QVERIFY(!parser.feed({4000, kEvKey, kBtnStylus, 0}).has_value());
    QVERIFY(!parser.feed({4000, kEvAbs, kAbsPressure, 0}).has_value());
    auto s4 = parser.feed({4010, kEvSyn, kSynReport, 0});
    QVERIFY(s4.has_value());
    QVERIFY(s4->inProximity);
    QVERIFY(!s4->touching);
    QVERIFY(!s4->button);
    QVERIFY(std::abs(s4->pressure - 0.0) < kEps);

    // 5. Leave proximity altogether.
    QVERIFY(!parser.feed({5000, kEvKey, kBtnToolPen, 0}).has_value());
    auto s5 = parser.feed({5005, kEvSyn, kSynReport, 0});
    QVERIFY(s5.has_value());
    QVERIFY(!s5->inProximity);
    QVERIFY(!s5->touching);
    QVERIFY(!s5->eraser);
    QCOMPARE(s5->timeUs, 5005LL);
}

void TstEvdev::eraserToolLifecycle()
{
    EvdevParser parser(makeEvenDigitizer());

    // Enter proximity with tail eraser (BTN_TOOL_RUBBER).
    parser.feed({100, kEvKey, kBtnToolRubber, 1});
    parser.feed({100, kEvAbs, kAbsX, 300});
    parser.feed({100, kEvAbs, kAbsY, 200});
    auto enter = parser.feed({110, kEvSyn, kSynReport, 0});
    QVERIFY(enter.has_value());
    QVERIFY(enter->inProximity);
    QVERIFY(enter->eraser);
    QVERIFY(!enter->touching);

    // Touch eraser to screen.
    parser.feed({200, kEvKey, kBtnTouch, 1});
    parser.feed({200, kEvAbs, kAbsPressure, 3000});
    auto touch = parser.feed({210, kEvSyn, kSynReport, 0});
    QVERIFY(touch.has_value());
    QVERIFY(touch->inProximity);
    QVERIFY(touch->eraser);
    QVERIFY(touch->touching);
    QVERIFY(std::abs(touch->pressure - 0.75) < kEps);

    // Lift and flip directly from rubber to pen in one packet (PEN=1 before RUBBER=0).
    parser.feed({300, kEvKey, kBtnTouch, 0});
    parser.feed({300, kEvAbs, kAbsPressure, 0});
    parser.feed({300, kEvKey, kBtnToolPen, 1});
    parser.feed({300, kEvKey, kBtnToolRubber, 0});
    auto flippedToPen = parser.feed({310, kEvSyn, kSynReport, 0});
    QVERIFY(flippedToPen.has_value());
    QVERIFY(flippedToPen->inProximity);
    QVERIFY(!flippedToPen->eraser);
    QVERIFY(!flippedToPen->touching);

    // Flip from pen back to rubber in one packet (RUBBER=1 before PEN=0).
    parser.feed({400, kEvKey, kBtnToolRubber, 1});
    parser.feed({400, kEvKey, kBtnToolPen, 0});
    auto flippedToRubber = parser.feed({410, kEvSyn, kSynReport, 0});
    QVERIFY(flippedToRubber.has_value());
    QVERIFY(flippedToRubber->inProximity);
    QVERIFY(flippedToRubber->eraser);

    // Leave eraser proximity.
    parser.feed({500, kEvKey, kBtnToolRubber, 0});
    auto leave = parser.feed({510, kEvSyn, kSynReport, 0});
    QVERIFY(leave.has_value());
    QVERIFY(!leave->inProximity);
    QVERIFY(!leave->eraser);
}

void TstEvdev::synReportBatchingAndDeduplication()
{
    EvdevParser parser(makePaperProDigitizer());

    // Empty SYN_REPORT on fresh parser produces nothing.
    QVERIFY(!parser.feed({10, kEvSyn, kSynReport, 0}).has_value());

    // Multiple axis updates in one packet batch into a single StylusSample.
    QVERIFY(!parser.feed({20, kEvKey, kBtnToolPen, 1}).has_value());
    QVERIFY(!parser.feed({21, kEvAbs, kAbsX, 1000}).has_value());
    QVERIFY(!parser.feed({22, kEvAbs, kAbsX, 2000}).has_value());
    QVERIFY(!parser.feed({23, kEvAbs, kAbsY, 3000}).has_value());
    auto first = parser.feed({25, kEvSyn, kSynReport, 0});
    QVERIFY(first.has_value());
    QVERIFY(std::abs(first->x - (2000.0 / 20967.0) * 2160.0) < kEps);
    QVERIFY(std::abs(first->y - (3000.0 / 15725.0) * 1620.0) < kEps);
    QCOMPARE(first->timeUs, 25LL);

    // Empty SYN_REPORT after commit produces nothing.
    QVERIFY(!parser.feed({30, kEvSyn, kSynReport, 0}).has_value());

    // Re-sending identical raw values produces nothing because state did not change.
    parser.feed({40, kEvAbs, kAbsX, 2000});
    parser.feed({41, kEvAbs, kAbsY, 3000});
    parser.feed({42, kEvKey, kBtnToolPen, 1});
    QVERIFY(!parser.feed({45, kEvSyn, kSynReport, 0}).has_value());
    QCOMPARE(parser.state().timeUs, 25LL);

    // Hover distance changes alone do not alter StylusSample state.
    parser.feed({50, kEvAbs, kAbsDistance, 120});
    QVERIFY(!parser.feed({55, kEvSyn, kSynReport, 0}).has_value());

    // Sub-pixel increment (1 raw unit) emits a new sample.
    parser.feed({60, kEvAbs, kAbsX, 2001});
    auto subpx = parser.feed({65, kEvSyn, kSynReport, 0});
    QVERIFY(subpx.has_value());
    QVERIFY(std::abs((subpx->x - first->x) - (2160.0 / 20967.0)) < 1e-9);
    QCOMPARE(subpx->timeUs, 65LL);
}

void TstEvdev::synDroppedRecovery()
{
    EvdevParser parser(makeEvenDigitizer());

    // SYN_DROPPED before any sample has ever been committed: discard until SYN_REPORT.
    parser.feed({10, kEvKey, kBtnToolPen, 1});
    parser.feed({11, kEvAbs, kAbsX, 900});
    QVERIFY(!parser.feed({12, kEvSyn, kSynDropped, 0}).has_value());
    parser.feed({13, kEvKey, kBtnTouch, 1});
    QVERIFY(!parser.feed({14, kEvSyn, kSynReport, 0}).has_value());
    QVERIFY(!parser.state().inProximity);
    QVERIFY(!parser.state().touching);

    // Commit a clean baseline sample.
    parser.feed({100, kEvKey, kBtnToolPen, 1});
    parser.feed({100, kEvAbs, kAbsX, 400});
    parser.feed({100, kEvAbs, kAbsY, 300});
    parser.feed({100, kEvAbs, kAbsPressure, 1000});
    parser.feed({100, kEvAbs, kAbsTiltX, 1600});
    auto baseline = parser.feed({110, kEvSyn, kSynReport, 0});
    QVERIFY(baseline.has_value());
    QVERIFY(std::abs(baseline->x - 400.0) < kEps);
    QVERIFY(std::abs(baseline->y - 300.0) < kEps);
    QVERIFY(std::abs(baseline->pressure - 0.25) < kEps);
    QVERIFY(std::abs(baseline->tiltX - 0.25) < kEps);

    // Start a packet that overflows mid-frame: events both before and after
    // SYN_DROPPED up to the next SYN_REPORT must be discarded.
    parser.feed({200, kEvAbs, kAbsX, 1999});
    parser.feed({201, kEvAbs, kAbsPressure, 4000});
    parser.feed({202, kEvKey, kBtnTouch, 1});
    parser.feed({203, kEvKey, kBtnStylus, 1});
    QVERIFY(!parser.feed({204, kEvSyn, kSynDropped, 0}).has_value());
    parser.feed({205, kEvAbs, kAbsY, 1500});
    parser.feed({206, kEvKey, kBtnToolRubber, 1});
    QVERIFY(!parser.feed({210, kEvSyn, kSynReport, 0}).has_value());

    // Committed state must still match baseline.
    QVERIFY(std::abs(parser.state().x - 400.0) < kEps);
    QVERIFY(std::abs(parser.state().y - 300.0) < kEps);
    QVERIFY(std::abs(parser.state().pressure - 0.25) < kEps);
    QVERIFY(parser.state().inProximity);
    QVERIFY(!parser.state().touching);
    QVERIFY(!parser.state().eraser);
    QVERIFY(!parser.state().button);
    QCOMPARE(parser.state().timeUs, 110LL);

    // Next packet updates ONLY Y; X, pressure, tilt and buttons must come from baseline.
    parser.feed({300, kEvAbs, kAbsY, 810});
    auto recovered = parser.feed({310, kEvSyn, kSynReport, 0});
    QVERIFY(recovered.has_value());
    QVERIFY(std::abs(recovered->x - 400.0) < kEps);
    QVERIFY(std::abs(recovered->y - 810.0) < kEps);
    QVERIFY(std::abs(recovered->pressure - 0.25) < kEps);
    QVERIFY(std::abs(recovered->tiltX - 0.25) < kEps);
    QVERIFY(recovered->inProximity);
    QVERIFY(!recovered->touching);
    QVERIFY(!recovered->eraser);
    QVERIFY(!recovered->button);
    QCOMPARE(recovered->timeUs, 310LL);
}

void TstEvdev::calibrationIdentityMapping()
{
    const DigitizerInfo info = makePaperProDigitizer();
    Calibration cal; // defaults: 2160x1620, identity transform
    QCOMPARE(cal.screenWidth, 2160);
    QCOMPARE(cal.screenHeight, 1620);

    EvdevParser parser(info, cal);

    // Origin (0, 0) -> (0.0, 0.0).
    parser.feed({1, kEvAbs, kAbsX, 0});
    parser.feed({1, kEvAbs, kAbsY, 0});
    auto topLeft = parser.feed({2, kEvSyn, kSynReport, 0});
    QVERIFY(topLeft.has_value());
    QCOMPARE(topLeft->x, 0.0);
    QCOMPARE(topLeft->y, 0.0);

    // Sub-pixel interior point.
    parser.feed({3, kEvAbs, kAbsX, 7000});
    parser.feed({3, kEvAbs, kAbsY, 5000});
    auto mid = parser.feed({4, kEvSyn, kSynReport, 0});
    QVERIFY(mid.has_value());
    QVERIFY(std::abs(mid->x - (7000.0 / 20967.0) * 2160.0) < 1e-9);
    QVERIFY(std::abs(mid->y - (5000.0 / 15725.0) * 1620.0) < 1e-9);

    // Maximum raw corner maps strictly within [0, screenWidth) x [0, screenHeight).
    parser.feed({5, kEvAbs, kAbsX, 20967});
    parser.feed({5, kEvAbs, kAbsY, 15725});
    auto bottomRight = parser.feed({6, kEvSyn, kSynReport, 0});
    QVERIFY(bottomRight.has_value());
    QVERIFY(bottomRight->x >= 0.0 && bottomRight->x < 2160.0);
    QVERIFY(bottomRight->y >= 0.0 && bottomRight->y < 1620.0);
    QVERIFY(std::abs(bottomRight->x - 2160.0) < 1e-9);
    QVERIFY(std::abs(bottomRight->y - 1620.0) < 1e-9);
}

void TstEvdev::calibrationSwapInvertScaleOffset()
{
    DigitizerInfo info;
    info.x = {0, 1000};
    info.y = {0, 2000};
    info.pressure = {0, 4095};
    info.tiltX = {-6400, 6400};
    info.tiltY = {-6400, 6400};

    // 1. swapXY + invertX (landscape orientation from rotated sensor).
    Calibration rotCal;
    rotCal.swapXY = true;
    rotCal.invertX = true;
    rotCal.invertY = false;
    rotCal.screenWidth = 2160;
    rotCal.screenHeight = 1620;

    EvdevParser rotParser(info, rotCal);
    // rawX=250 -> nx_raw=0.25; rawY=500 -> ny_raw=0.25
    // swapXY -> nx=0.25, ny=0.25; invertX -> nx=0.75, ny=0.25
    rotParser.feed({10, kEvAbs, kAbsX, 250});
    rotParser.feed({10, kEvAbs, kAbsY, 500});
    auto rotSample = rotParser.feed({11, kEvSyn, kSynReport, 0});
    QVERIFY(rotSample.has_value());
    QVERIFY(std::abs(rotSample->x - 0.75 * 2160.0) < kEps);
    QVERIFY(std::abs(rotSample->y - 0.25 * 1620.0) < kEps);

    // 2. invertY + scale + offset.
    Calibration affineCal;
    affineCal.swapXY = false;
    affineCal.invertX = false;
    affineCal.invertY = true;
    affineCal.scaleX = 0.8;
    affineCal.scaleY = 0.5;
    affineCal.offsetX = 0.1;
    affineCal.offsetY = 0.25;
    affineCal.screenWidth = 2160;
    affineCal.screenHeight = 1620;

    EvdevParser affineParser(info, affineCal);
    // rawX=500 (0.5) -> (0.5*0.8 + 0.1)*2160 = 1080
    // rawY=500 (0.25) -> invertY -> 0.75 -> (0.75*0.5 + 0.25)*1620 = 0.625*1620 = 1012.5
    affineParser.feed({20, kEvAbs, kAbsX, 500});
    affineParser.feed({20, kEvAbs, kAbsY, 500});
    auto s = affineParser.feed({21, kEvSyn, kSynReport, 0});
    QVERIFY(s.has_value());
    QVERIFY(std::abs(s->x - 1080.0) < kEps);
    QVERIFY(std::abs(s->y - 1012.5) < kEps);

    // 3. Offset pushing past screen bounds clamps cleanly to [0, W) x [0, H).
    Calibration clampCal;
    clampCal.offsetX = -0.2;
    clampCal.offsetY = 0.3;
    EvdevParser clampParser(info, clampCal);
    clampParser.feed({30, kEvAbs, kAbsX, 0});
    clampParser.feed({30, kEvAbs, kAbsY, 2000});
    auto clamped = clampParser.feed({31, kEvSyn, kSynReport, 0});
    QVERIFY(clamped.has_value());
    QCOMPARE(clamped->x, 0.0);
    QVERIFY(clamped->y >= 0.0 && clamped->y < 1620.0);
    QVERIFY(std::abs(clamped->y - 1620.0) < 1e-9);
}

void TstEvdev::pressureAndTiltNormalisation()
{
    DigitizerInfo info;
    info.x = {0, 2160};
    info.y = {0, 1620};
    info.pressure = {100, 4100};
    info.tiltX = {-6400, 6400};
    info.tiltY = {0, 180}; // asymmetric unsigned range around 90

    EvdevParser parser(info);

    // Exact midpoint values.
    parser.feed({1, kEvAbs, kAbsPressure, 2100});
    parser.feed({1, kEvAbs, kAbsTiltX, -3200});
    parser.feed({1, kEvAbs, kAbsTiltY, 135});
    auto mid = parser.feed({2, kEvSyn, kSynReport, 0});
    QVERIFY(mid.has_value());
    QVERIFY(std::abs(mid->pressure - 0.5) < kEps);
    QVERIFY(std::abs(mid->tiltX - (-0.5)) < kEps);
    QVERIFY(std::abs(mid->tiltY - 0.5) < kEps);

    // Out-of-bounds positive values clamp to +1.0.
    parser.feed({3, kEvAbs, kAbsPressure, 9999});
    parser.feed({3, kEvAbs, kAbsTiltX, 20000});
    parser.feed({3, kEvAbs, kAbsTiltY, 500});
    auto high = parser.feed({4, kEvSyn, kSynReport, 0});
    QVERIFY(high.has_value());
    QCOMPARE(high->pressure, 1.0);
    QCOMPARE(high->tiltX, 1.0);
    QCOMPARE(high->tiltY, 1.0);

    // Out-of-bounds negative values clamp pressure to 0.0 and tilt to -1.0.
    parser.feed({5, kEvAbs, kAbsPressure, -50});
    parser.feed({5, kEvAbs, kAbsTiltX, -20000});
    parser.feed({5, kEvAbs, kAbsTiltY, -90});
    auto low = parser.feed({6, kEvSyn, kSynReport, 0});
    QVERIFY(low.has_value());
    QCOMPARE(low->pressure, 0.0);
    QCOMPARE(low->tiltX, -1.0);
    QCOMPARE(low->tiltY, -1.0);
}

void TstEvdev::invalidRangeSafety()
{
    // Degenerate min == max and min > max ranges must fall back safely without NaN/Inf.
    DigitizerInfo bad;
    bad.x = {0, 0};
    bad.y = {500, 100};
    bad.pressure = {42, 42};
    bad.tiltX = {100, -100};
    bad.tiltY = {0, 0};

    Calibration badCal;
    badCal.screenWidth = 0;
    badCal.screenHeight = -50;

    EvdevParser parser(bad, badCal);
    parser.feed({1, kEvAbs, kAbsX, 20967});
    parser.feed({1, kEvAbs, kAbsY, 15725});
    parser.feed({1, kEvAbs, kAbsPressure, 4095});
    parser.feed({1, kEvAbs, kAbsTiltX, 3200});
    parser.feed({1, kEvAbs, kAbsTiltY, -6400});
    auto s = parser.feed({2, kEvSyn, kSynReport, 0});
    QVERIFY(s.has_value());
    QVERIFY(std::isfinite(s->x));
    QVERIFY(std::isfinite(s->y));
    QVERIFY(std::isfinite(s->pressure));
    QVERIFY(std::isfinite(s->tiltX));
    QVERIFY(std::isfinite(s->tiltY));

    QVERIFY(s->x >= 0.0 && s->x < 2160.0);
    QVERIFY(s->y >= 0.0 && s->y < 1620.0);
    QVERIFY(std::abs(s->x - 2160.0) < 1e-9);
    QVERIFY(std::abs(s->y - 1620.0) < 1e-9);
    QCOMPARE(s->pressure, 1.0);
    QVERIFY(std::abs(s->tiltX - 0.5) < kEps);
    QCOMPARE(s->tiltY, -1.0);
}

void TstEvdev::calibrationJsonRoundTrip()
{
    // 1. Missing file returns defaults (2160x1620).
    const Calibration missing = Calibration::load(QStringLiteral("/nonexistent/dir/calibration.json"));
    QVERIFY(!missing.swapXY);
    QVERIFY(!missing.invertX);
    QVERIFY(!missing.invertY);
    QCOMPARE(missing.scaleX, 1.0);
    QCOMPARE(missing.scaleY, 1.0);
    QCOMPARE(missing.offsetX, 0.0);
    QCOMPARE(missing.offsetY, 0.0);
    QCOMPARE(missing.screenWidth, 2160);
    QCOMPARE(missing.screenHeight, 1620);

    // 2. Full save + load round-trip (including automatic parent dir creation).
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString jsonPath = tmpDir.filePath(QStringLiteral("nested/config/stylus.json"));

    Calibration saved;
    saved.swapXY = true;
    saved.invertX = true;
    saved.invertY = false;
    saved.scaleX = 0.985;
    saved.scaleY = 1.015;
    saved.offsetX = -0.0125;
    saved.offsetY = 0.0075;
    saved.screenWidth = 1872;
    saved.screenHeight = 1404;
    QVERIFY(saved.save(jsonPath));

    const Calibration loaded = Calibration::load(jsonPath);
    QCOMPARE(loaded.swapXY, saved.swapXY);
    QCOMPARE(loaded.invertX, saved.invertX);
    QCOMPARE(loaded.invertY, saved.invertY);
    QVERIFY(std::abs(loaded.scaleX - saved.scaleX) < 1e-12);
    QVERIFY(std::abs(loaded.scaleY - saved.scaleY) < 1e-12);
    QVERIFY(std::abs(loaded.offsetX - saved.offsetX) < 1e-12);
    QVERIFY(std::abs(loaded.offsetY - saved.offsetY) < 1e-12);
    QCOMPARE(loaded.screenWidth, 1872);
    QCOMPARE(loaded.screenHeight, 1404);

    // 3. Partial JSON populates present keys and keeps defaults for omitted/invalid keys.
    const QString partialPath = tmpDir.filePath(QStringLiteral("partial.json"));
    {
        QFile f(partialPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(R"({"swapXY": true, "offsetX": 0.05, "screenWidth": -100, "invertY": "bad"})");
    }
    const Calibration partial = Calibration::load(partialPath);
    QVERIFY(partial.swapXY);
    QVERIFY(!partial.invertX);
    QVERIFY(!partial.invertY);
    QCOMPARE(partial.scaleX, 1.0);
    QCOMPARE(partial.scaleY, 1.0);
    QVERIFY(std::abs(partial.offsetX - 0.05) < 1e-12);
    QCOMPARE(partial.offsetY, 0.0);
    QCOMPARE(partial.screenWidth, 2160);
    QCOMPARE(partial.screenHeight, 1620);

    // 4. Corrupt JSON returns defaults safely.
    const QString badPath = tmpDir.filePath(QStringLiteral("corrupt.json"));
    {
        QFile f(badPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{ broken json");
    }
    const Calibration corrupt = Calibration::load(badPath);
    QCOMPARE(corrupt.screenWidth, 2160);
    QCOMPARE(corrupt.screenHeight, 1620);
    QVERIFY(!corrupt.swapXY);
}

void TstEvdev::stylusThreadLifecycleAndLiveStream()
{
    StylusInputThread thread;
    QVERIFY(QMetaType::fromType<StylusSample>().isValid());
    QVERIFY(QMetaType::fromName("fab::input::StylusSample").isValid());

#ifdef Q_OS_LINUX
    QVERIFY(StylusInputThread::isSupported());

    // 1. Verify instant self-pipe wake when retrying a missing device node.
    {
        StylusInputThread missingThread;
        QSignalSpy failedSpy(&missingThread, &StylusInputThread::failed);
        missingThread.setDevicePath(QStringLiteral("/dev/input/nonexistent_fabcad_pen_node"));
        missingThread.start();
        QTRY_VERIFY_WITH_TIMEOUT(failedSpy.count() >= 1, 500);

        QElapsedTimer stopTimer;
        stopTimer.start();
        missingThread.stop();
        QVERIFY(missingThread.wait(500));
        QVERIFY(stopTimer.elapsed() < 500);
    }

    // 2. End-to-end live input_event decoding over a FIFO without root/uinput.
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString fifoPath = tmpDir.filePath(QStringLiteral("mock_pen.fifo"));
    const QByteArray encodedFifo = QFile::encodeName(fifoPath);
    QCOMPARE(::mkfifo(encodedFifo.constData(), 0600), 0);

    const int writerFd = ::open(encodedFifo.constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    QVERIFY(writerFd >= 0);

    QSignalSpy openedSpy(&thread, &StylusInputThread::deviceOpened);
    QSignalSpy sampleSpy(&thread, &StylusInputThread::sample);

    Calibration cal;
    cal.invertX = true;
    thread.setCalibration(cal);
    thread.setDevicePath(fifoPath);
    thread.start();

    QTRY_COMPARE_WITH_TIMEOUT(openedSpy.count(), 1, 500);

    const auto sendEv = [&](quint16 type, quint16 code, qint32 value, long usec) {
        struct input_event ie{};
        ie.input_event_sec = 42;
        ie.input_event_usec = usec;
        ie.type = type;
        ie.code = code;
        ie.value = value;
        QCOMPARE(::write(writerFd, &ie, sizeof(ie)), static_cast<ssize_t>(sizeof(ie)));
    };

    sendEv(EV_KEY, BTN_TOOL_PEN, 1, 100);
    sendEv(EV_KEY, BTN_TOUCH, 1, 100);
    sendEv(EV_ABS, ABS_X, 0, 100);
    sendEv(EV_ABS, ABS_Y, 15725, 100);
    sendEv(EV_ABS, ABS_PRESSURE, 4095, 100);
    sendEv(EV_SYN, SYN_REPORT, 0, 250);

    QTRY_COMPARE_WITH_TIMEOUT(sampleSpy.count(), 1, 500);
    const StylusSample received = sampleSpy.at(0).at(0).value<StylusSample>();
    QVERIFY(received.inProximity);
    QVERIFY(received.touching);
    QVERIFY(!received.eraser);
    QVERIFY(std::abs(received.x - 2160.0) < 1e-6); // rawX=0 with invertX=true -> ~2160
    QVERIFY(std::abs(received.y - 1620.0) < 1e-6);
    QCOMPARE(received.pressure, 1.0);
    QCOMPARE(received.timeUs, 42'000'250LL);

    thread.stop();
    QVERIFY(thread.wait(500));
    ::close(writerFd);
#else
    QVERIFY(!StylusInputThread::isSupported());
    QString name;
    DigitizerInfo info;
    QVERIFY(StylusInputThread::findPenDevice(&name, &info).isEmpty());

    Calibration cal;
    cal.swapXY = true;
    thread.setCalibration(cal);
    thread.start();
    QVERIFY(thread.wait(500));
    thread.stop();
#endif
}

QTEST_GUILESS_MAIN(TstEvdev)
#include "tst_evdev.moc"
