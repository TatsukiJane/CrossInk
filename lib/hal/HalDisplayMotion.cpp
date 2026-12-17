#include <HalDisplay.h>

#if FREEINK_DEVICE_X4PRO && !defined(SIMULATOR)
#include <../src/driver/Uc8179Driver.h>
#include <../src/driver/Uc8279X4Driver.h>
#include <BoardConfig.h>
#include <Logging.h>

#include <array>

#include "HalSpiBus.h"

// Motion frames for the X4 Pro. The stock fast refresh takes about half a second, most of it a waveform stored in
// the controller. Here the host supplies a waveform a few frames long and uploads one memory plane per frame. The
// waveform looks only at the new plane, so nothing depends on what the controller remembers of earlier frames.
//
// Each controller's sequence follows the SDK driver's own one-pass text refresh, which also loads a host waveform;
// only the table and the single plane differ. Voltages and frame rates are the ones that refresh uses.
//
// The panel moves ink for 200-450 ms to reach full black or white. A motion frame drives for a fraction of that, so
// a changed pixel shows as gray and reaches full contrast after it has kept its color for a few frames. A quick
// frame drives for less still: it is for an image moving too fast to show detail.
namespace {
using freeink::EpdBus;

// The SDK has no entry point for a host waveform on the UC controllers, and after a grayscale image it drops one
// passed for the SSD1677, so the bus, the driver and a few driver members are taken from its private section. Explicit
// template instantiation may name private members: the access is standard C++ and needs no SDK patch, and a renamed
// member breaks the build instead of misbehaving.
template <typename Tag, typename Tag::type Member>
struct Expose {
  friend typename Tag::type access(Tag) { return Member; }
};
#define EXPOSE(Tag, Type, Member) \
  struct Tag {                    \
    using type = Type;            \
    friend type access(Tag);      \
  };                              \
  template struct Expose<Tag, &Member>

EXPOSE(DisplayBus, EpdBus freeink::FreeInkDisplay::*, freeink::FreeInkDisplay::_bus);
EXPOSE(BusSpeed, SPISettings EpdBus::*, EpdBus::_spi);
EXPOSE(DisplayDriver, freeink::PanelDriver* freeink::FreeInkDisplay::*, freeink::FreeInkDisplay::_driver);
EXPOSE(Uc8179Stream, void (freeink::Uc8179Driver::*)(EpdBus&, uint8_t, const uint8_t*, bool),
       freeink::Uc8179Driver::streamPlane);
EXPOSE(Uc8179RestoreBw, void (freeink::Uc8179Driver::*)(EpdBus&), freeink::Uc8179Driver::restoreBwConfiguration);
EXPOSE(Uc8179ScreenOn, bool freeink::Uc8179Driver::*, freeink::Uc8179Driver::_isScreenOn);
EXPOSE(Uc8279Stream, void (freeink::Uc8279X4Driver::*)(EpdBus&, uint8_t, const uint8_t*, bool),
       freeink::Uc8279X4Driver::streamPlane);
EXPOSE(Uc8279ScreenOn, bool freeink::Uc8279X4Driver::*, freeink::Uc8279X4Driver::_isScreenOn);
EXPOSE(Uc8279TextVolts, bool freeink::Uc8279X4Driver::*, freeink::Uc8279X4Driver::_textVoltsSet);
#undef EXPOSE

// Sending the frame is the largest fixed cost of a motion frame: 48 000 bytes take 38 ms at the board's 10 MHz. The
// board uses that speed for all three controllers, but each is rated for 20 MHz serial writes, and the SDK drivers
// run at the speeds below on boards that do not set their own. Only the frame upload goes out faster; the waveform
// and refresh commands keep the board's speed. Bit errors would show as specks in the moving image only.
constexpr uint32_t SSD1677_PLANE_HZ = 20000000;
constexpr uint32_t UC_PLANE_HZ = 16000000;
class FastPlane {
 public:
  FastPlane(EpdBus& bus, const uint32_t hz) : spi(bus.*access(BusSpeed{})), boardSpeed(spi) {
    if (bus.spiHz() < hz) spi = SPISettings(hz, MSBFIRST, SPI_MODE0);
  }
  ~FastPlane() { spi = boardSpeed; }
  FastPlane(const FastPlane&) = delete;
  FastPlane& operator=(const FastPlane&) = delete;

 private:
  SPISettings& spi;
  const SPISettings boardSpeed;
};

// SSD1677 waveform, 110 bytes: five voltage rows of ten groups, ten 5-byte timing groups, five frame-rate bytes,
// then VGH, VSH1, VSH2, VSL and VCOM. A pixel uses row RED bit * 2 + BW bit; in a row, bits 01 drive black and 10
// white. Rows 0 and 2 (BW bit clear) drive black, rows 1 and 3 white, so RED memory does not matter.
constexpr uint8_t SSD1677_FRAMES = 5;  // stock text: 17 frames for black, 24 for white
constexpr uint8_t SSD1677_QUICK_FRAMES = 3;
constexpr std::array<uint8_t, 110> ssd1677Waveform(const uint8_t frames) {
  std::array<uint8_t, 110> lut{};
  lut[0] = lut[20] = 0x40;
  lut[10] = lut[30] = 0x80;
  lut[50] = frames;
  // Frame rate and voltages of kX4ProTextSsd1677, the stock one-pass text waveform.
  for (int i = 100; i < 105; ++i) lut[i] = 0x33;
  lut[105] = 0x17;
  lut[106] = 0x41;
  lut[107] = 0xA8;
  lut[108] = 0x32;
  lut[109] = 0x14;
  return lut;
}
constexpr auto SSD1677_WAVEFORM = ssd1677Waveform(SSD1677_FRAMES);
constexpr auto SSD1677_QUICK_WAVEFORM = ssd1677Waveform(SSD1677_QUICK_FRAMES);

// UC controllers: registers 0x20-0x24 hold the VCOM table and one table per old/new pixel pair: white-white,
// black-white, white-black, black-black. The new pixel is the DTM2 plane; both tables of a color drive toward it.
constexpr uint8_t UC_FRAMES = 4;  // stock text: 20 frames for black, 22 for white on UC8179; 15 and 20 on UC8279
constexpr uint8_t UC_QUICK_FRAMES = 2;
constexpr uint8_t UC_VCOM = 0x20;
constexpr uint8_t UC_NEW_PLANE = 0x13;

// UC8179 table, 42 bytes: groups of [rail per phase, four frame counts, repeats]; rail bits 01 black, 10 white.
constexpr std::array<uint8_t, 42> uc8179Table(const uint8_t rail, const uint8_t frames) {
  return {rail, frames, 0, 0, 0, 1};
}
constexpr std::array<std::array<uint8_t, 42>, 5> uc8179Tables(const uint8_t frames) {
  return {uc8179Table(0x00, frames), uc8179Table(0x80, frames), uc8179Table(0x80, frames), uc8179Table(0x40, frames),
          uc8179Table(0x40, frames)};
}
constexpr auto UC8179_TABLES = uc8179Tables(UC_FRAMES);
constexpr auto UC8179_QUICK_TABLES = uc8179Tables(UC_QUICK_FRAMES);

// UC8279 table, 49 bytes: groups of seven bytes, the middle four each rail << 6 | frames. The stock VCOM table is
// empty, and so is this one.
constexpr std::array<uint8_t, 49> uc8279Table(const uint8_t rail, const uint8_t frames) {
  return {1, static_cast<uint8_t>(rail | frames), 0, 0, 0, 1, 0};
}
constexpr std::array<std::array<uint8_t, 49>, 5> uc8279Tables(const uint8_t frames) {
  return {std::array<uint8_t, 49>{}, uc8279Table(0x80, frames), uc8279Table(0x80, frames), uc8279Table(0x40, frames),
          uc8279Table(0x40, frames)};
}
constexpr auto UC8279_TABLES = uc8279Tables(UC_FRAMES);
constexpr auto UC8279_QUICK_TABLES = uc8279Tables(UC_QUICK_FRAMES);

void sendTables(EpdBus& bus, const auto& tables) {
  for (uint8_t i = 0; i < 5; ++i) {
    bus.cmd(UC_VCOM + i);
    bus.data(tables[i].data(), static_cast<uint16_t>(tables[i].size()));
  }
}

// Uc8179Driver::displayGray, text branch.
void uc8179Frame(EpdBus& bus, const uint8_t* frame, const bool first, const bool quick) {
  auto& driver = static_cast<freeink::Uc8179Driver&>(freeink::uc8179Driver());
  const auto& config = freeink::uc8179DefaultConfig();
  // A grayscale image leaves its own voltages and frame rate in the controller.
  if (first) (driver.*access(Uc8179RestoreBw{}))(bus);
  bus.waitBusy("motion ready");
  {
    FastPlane fast(bus, UC_PLANE_HZ);
    (driver.*access(Uc8179Stream{}))(bus, UC_NEW_PLANE, frame, false);
  }
  bus.cmd(0x00);  // panel setting: waveform from the registers
  bus.data(config.psr0);
  bus.data(config.psr1);
  bus.cmd(0x03);
  bus.data(0x20);
  bus.cmd(0xE1);
  bus.data(2);
  sendTables(bus, quick ? UC8179_QUICK_TABLES : UC8179_TABLES);
  bus.cmd(0x50);
  bus.data(config.cdiActive);
  bus.data(7);
  bool& screenOn = driver.*access(Uc8179ScreenOn{});
  if (!screenOn) {
    bus.cmd(0x04);
    bus.waitBusy("motion power");
    screenOn = true;
  }
  bus.cmd(0x12);
  bus.waitRefreshComplete("motion");
}

// Uc8179Driver::displayFinish: the border setting between refreshes.
void uc8179End(EpdBus& bus) {
  bus.waitBusy("motion end");
  bus.cmd(0x50);
  bus.data(freeink::uc8179DefaultConfig().cdiIdle);
  bus.data(7);
}

// Uc8279X4Driver::displayGray, text branch.
void uc8279Frame(EpdBus& bus, const uint8_t* frame, const bool quick) {
  auto& driver = static_cast<freeink::Uc8279X4Driver&>(freeink::uc8279X4Driver());
  const auto& config = freeink::uc8279X4DefaultConfig();
  bool& screenOn = driver.*access(Uc8279ScreenOn{});
  bool& textVoltsSet = driver.*access(Uc8279TextVolts{});
  bus.waitBusy("motion ready");
  const uint8_t variant = BoardConfig::ACTIVE.displayControllerVariant;
  if ((variant == 2 || variant == 3) && !textVoltsSet) {
    if (screenOn) {
      bus.cmd(0x02);
      bus.waitBusy("motion volts");
      screenOn = false;
    }
    textVoltsSet = true;
    bus.cmd(0x01);
    const uint8_t volts[] = {0x43, 0, 0x78, 0x78, 0x17};
    bus.data(volts, sizeof(volts));
    bus.cmd(0x82);
    bus.data(0x26);
  }
  const auto panelSetting = [&] {
    bus.cmd(0x00);
    bus.data(config.psr0);
    bus.data(0x48);
  };
  panelSetting();
  bus.cmd(0x03);
  bus.data(0x20);
  bus.cmd(0xE1);
  bus.data(2);
  bus.cmd(0x30);
  bus.data(0x0F);
  bus.cmd(0x2A);
  const uint8_t zero[3] = {};
  bus.data(zero, sizeof(zero));
  sendTables(bus, quick ? UC8279_QUICK_TABLES : UC8279_TABLES);
  bus.cmd(0x50);
  bus.data(0xD7);
  {
    FastPlane fast(bus, UC_PLANE_HZ);
    (driver.*access(Uc8279Stream{}))(bus, UC_NEW_PLANE, frame, false);
  }
  bus.cmd(0x11);
  if (!screenOn) {
    bus.cmd(0x04);
    bus.waitBusy("motion power");
    screenOn = true;
  }
  panelSetting();  // power-on reloads the stored setting
  bus.cmd(0x12);
  bus.waitRefreshComplete("motion");
  bus.cmd(0x30);
  bus.data(config.pll);
}
}  // namespace

bool HalDisplay::displayMotionFrame(const uint8_t* frame, const bool quick) {
  // Night Mode inverts frames inside the SDK, which this path bypasses.
  if (!frame || !hardwareReady || einkDisplay.isInverted()) return false;
  HalSpiBus::Lock spiLock;
  einkDisplay.waitRefreshComplete();
  EpdBus& bus = einkDisplay.*access(DisplayBus{});
  freeink::PanelDriver* driver = einkDisplay.*access(DisplayDriver{});
  if (!driver) return false;
  // Drop what an unfinished grayscale pass left in the driver: staged text planes, inverted plane writes.
  if (!motionActive) einkDisplay.requestResync();
  switch (BoardConfig::ACTIVE.displayController) {
    case BoardConfig::DisplayController::SSD1677: {
      {
        FastPlane fast(bus, SSD1677_PLANE_HZ);
        driver->copyGrayscaleLsb(bus, frame);  // BW memory
      }
      driver->displayGray(bus, frame, false, (quick ? SSD1677_QUICK_WAVEFORM : SSD1677_WAVEFORM).data(), false);
      break;
    }
    case BoardConfig::DisplayController::UC8179:
      uc8179Frame(bus, frame, !motionActive, quick);
      break;
    case BoardConfig::DisplayController::UC8279:
      uc8279Frame(bus, frame, quick);
      break;
    default:
      return false;
  }
  if (!motionActive) LOG_INF("HAL", "Motion frames on %s", einkDisplay.getControllerName());
  motionActive = true;
  return true;
}

void HalDisplay::endMotion() {
  if (!motionActive) return;
  motionActive = false;
  HalSpiBus::Lock spiLock;
  if (BoardConfig::ACTIVE.displayController == BoardConfig::DisplayController::UC8179) {
    uc8179End(einkDisplay.*access(DisplayBus{}));
  }
  // Motion frames leave pale pixels and controller memory the driver did not write.
  einkDisplay.requestResync();
}
#else
bool HalDisplay::displayMotionFrame(const uint8_t*, bool) { return false; }
void HalDisplay::endMotion() {}
#endif
