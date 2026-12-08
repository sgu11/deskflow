/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ClientProxyTests.h"

#include "../deskflow/MockEventQueue.h"
#include "arch/Arch.h"
#include "base/EventQueue.h"
#include "deskflow/AppUtil.h"
#include "io/IStream.h"
#include "server/ClientProxy1_0.h"
#include "server/ClientProxy1_1.h"
#include "server/ClientProxy1_6.h"
#include "server/ClientProxy1_7.h"
#include "server/ClientProxy1_8.h"
#include "server/RfcommClipboard.h"
#include "server/RfcommPacketStream.h"

#include <memory>
#include <string>
#include <vector>

#include <QByteArray>
#include <QTest>

namespace {

class TestAppUtil : public AppUtil
{
public:
  int run() override
  {
    return 0;
  }

  std::vector<std::string> getKeyboardLayoutList() override
  {
    return {"en"};
  }

  std::string getCurrentLanguageCode() override
  {
    return "en";
  }
};

class CapturingStream : public deskflow::IStream
{
public:
  QByteArray take()
  {
    auto bytes = m_buffer;
    m_buffer.clear();
    return bytes;
  }

  void write(const void *buffer, uint32_t n) override
  {
    m_buffer.append(static_cast<const char *>(buffer), n);
  }

  void close() override
  {
  }

  uint32_t read(void *, uint32_t) override
  {
    return 0;
  }

  void flush() override
  {
  }

  void shutdownInput() override
  {
  }

  void shutdownOutput() override
  {
  }

  void *getEventTarget() const override
  {
    return const_cast<CapturingStream *>(this);
  }

  bool isReady() const override
  {
    return false;
  }

  uint32_t getSize() const override
  {
    return 0;
  }

private:
  QByteArray m_buffer;
};

std::unique_ptr<ClientProxy> makeProxy(int minor, deskflow::IStream *stream, IEventQueue *events)
{
  // the 1.4 and later constructors assert the server pointer is non-null but only store it
  auto *server = reinterpret_cast<Server *>(0x1);

  std::unique_ptr<ClientProxy> proxy;
  switch (minor) {
  case 0:
    proxy = std::make_unique<ClientProxy1_0>("client", stream, events);
    break;
  case 1:
    proxy = std::make_unique<ClientProxy1_1>("client", stream, events);
    break;
  case 6:
    proxy = std::make_unique<ClientProxy1_6>("client", stream, server, events);
    break;
  case 7:
    proxy = std::make_unique<ClientProxy1_7>("client", stream, server, events);
    break;
  case 8:
    proxy = std::make_unique<ClientProxy1_8>("client", stream, server, events);
    break;
  default:
    break;
  }
  return proxy;
}

struct ProxyUnderTest
{
  MockEventQueue events;
  CapturingStream *stream = new CapturingStream;
  std::unique_ptr<ClientProxy> proxy;

  explicit ProxyUnderTest(int minor) : proxy(makeProxy(minor, stream, &events))
  {
    // drop the query-info and layout-sync messages the constructors send
    stream->take();
  }
};

const KeyID kKey = 0x61;
const KeyModifierMask kMask = 0;
const KeyButton kButton = 0x1e;
const int32_t kCount = 3;
const std::string kLang = "en";

} // namespace

void ClientProxyTests::initTestCase()
{
  // the 1.8 constructor reads the keyboard layouts through AppUtil::instance()
  static TestAppUtil appUtil;
}

// These formats are frozen because shipped third-party clients parse them byte
// for byte: Synergy 1.4 through 1.14.1 negotiate 1.4 through 1.7, Barrier and
// Input Leap negotiate 1.6, and Synergy 1.14.2 onwards and Deskflow negotiate 1.8.
void ClientProxyTests::keyDown_data()
{
  QTest::addColumn<int>("minor");
  QTest::addColumn<QByteArray>("expected");

  QTest::newRow("1.0") << 0 << "DKDN" + QByteArray::fromHex("0061 0000");
  QTest::newRow("1.1") << 1 << "DKDN" + QByteArray::fromHex("0061 0000 001e");
  QTest::newRow("1.6") << 6 << "DKDN" + QByteArray::fromHex("0061 0000 001e");
  QTest::newRow("1.7") << 7 << "DKDN" + QByteArray::fromHex("0061 0000 001e");
  QTest::newRow("1.8") << 8 << "DKDL" + QByteArray::fromHex("0061 0000 001e 00000002") + "en";
}

void ClientProxyTests::keyDown()
{
  QFETCH(int, minor);
  QFETCH(QByteArray, expected);

  ProxyUnderTest test(minor);
  test.proxy->keyDown(kKey, kMask, kButton, kLang);
  QCOMPARE(test.stream->take(), expected);
}

void ClientProxyTests::keyRepeat_data()
{
  QTest::addColumn<int>("minor");
  QTest::addColumn<QByteArray>("expected");

  QTest::newRow("1.0") << 0 << "DKRP" + QByteArray::fromHex("0061 0000 0003");
  QTest::newRow("1.1") << 1 << "DKRP" + QByteArray::fromHex("0061 0000 0003 001e");
  QTest::newRow("1.6") << 6 << "DKRP" + QByteArray::fromHex("0061 0000 0003 001e");
  QTest::newRow("1.7") << 7 << "DKRP" + QByteArray::fromHex("0061 0000 0003 001e");
  QTest::newRow("1.8") << 8 << "DKRP" + QByteArray::fromHex("0061 0000 0003 001e 00000002") + "en";
}

void ClientProxyTests::keyRepeat()
{
  QFETCH(int, minor);
  QFETCH(QByteArray, expected);

  ProxyUnderTest test(minor);
  test.proxy->keyRepeat(kKey, kMask, kCount, kButton, kLang);
  QCOMPARE(test.stream->take(), expected);
}

void ClientProxyTests::keyUp_data()
{
  QTest::addColumn<int>("minor");
  QTest::addColumn<QByteArray>("expected");

  QTest::newRow("1.0") << 0 << "DKUP" + QByteArray::fromHex("0061 0000");
  QTest::newRow("1.1") << 1 << "DKUP" + QByteArray::fromHex("0061 0000 001e");
  QTest::newRow("1.6") << 6 << "DKUP" + QByteArray::fromHex("0061 0000 001e");
  QTest::newRow("1.7") << 7 << "DKUP" + QByteArray::fromHex("0061 0000 001e");
  QTest::newRow("1.8") << 8 << "DKUP" + QByteArray::fromHex("0061 0000 001e");
}

void ClientProxyTests::keyUp()
{
  QFETCH(int, minor);
  QFETCH(QByteArray, expected);

  ProxyUnderTest test(minor);
  test.proxy->keyUp(kKey, kMask, kButton);
  QCOMPARE(test.stream->take(), expected);
}

void ClientProxyTests::rfcommMotionKeepsLatestPositionAndInputOrder()
{
  Arch arch;
  arch.init();
  EventQueue events;
  CapturingStream wire;
  RfcommPacketStream stream(&events, &wire, std::chrono::milliseconds(500));
  const auto frame = [](const QByteArray &packet) {
    return QByteArray::fromHex("000000") + char(packet.size()) + packet;
  };
  const auto send = [&](const QByteArray &packet) { stream.write(packet.constData(), uint32_t(packet.size())); };
  const auto first = "DMMV" + QByteArray::fromHex("0010 0020");
  const auto middle = "DMMV" + QByteArray::fromHex("0011 0020");
  const auto latest = "DMMV" + QByteArray::fromHex("0012 0020");
  const auto click = "DMDN" + QByteArray::fromHex("01");
  const auto wheel = "DMWM" + QByteArray::fromHex("0000 0078");
  const auto relative = "DMRM" + QByteArray::fromHex("0002 ffff");
  const auto key = "DKUP" + QByteArray::fromHex("0061 0000");

  send(first);
  QCOMPARE(wire.take(), frame(first));
  send(middle);
  send(latest);
  QCOMPARE(wire.take(), QByteArray());
  send(click);
  send(wheel);
  send(relative);
  send(key);
  QCOMPARE(wire.take(), frame(latest) + frame(click) + frame(wheel) + frame(relative) + frame(key));

  send(middle);
  send(latest);
  Event timer;
  QVERIFY(events.getEvent(timer, 2.0));
  QCOMPARE(timer.getType(), EventTypes::Timer);
  QVERIFY(events.dispatchEvent(timer));
  QCOMPARE(wire.take(), frame(latest));

  send(middle);
  stream.close();
  QVERIFY(!events.getEvent(timer, 0.01));
  QCOMPARE(wire.take(), QByteArray());
}

void ClientProxyTests::rfcommClipboardAcceptsOnlyBoundedPlainText()
{
  using Format = IClipboard::Format;
  Clipboard mixed;
  const auto offer = [&mixed](std::string_view text) -> const Clipboard & {
    auto &clipboard = mixed;
    clipboard.open(0);
    clipboard.empty();
    clipboard.add(Format::HTML, "<a>example</a>");
    clipboard.add(Format::Bitmap, "image");
    if (!text.empty())
      clipboard.add(Format::Text, std::string(text));
    clipboard.close();
    return clipboard;
  };

  const auto text = std::string("https://example.org/\xe2\x9c\x93");
  const auto wire = RfcommClipboard::encode(offer(text));
  QVERIFY(RfcommClipboard::isPermitted(wire));
  QVERIFY(!RfcommClipboard::isPermitted(mixed.marshall()));
  Clipboard decoded;
  decoded.unmarshall(wire, 0);
  QVERIFY(decoded.open(0));
  QCOMPARE(decoded.get(Format::Text), text);
  QVERIFY(!decoded.has(Format::Bitmap));
  QVERIFY(!decoded.has(Format::HTML));
  decoded.close();

  const auto boundary = RfcommClipboard::encode(offer(std::string(1021, 'a') + "\xe2\x9c\x93"));
  QCOMPARE(boundary.size(), size_t(1036));
  QVERIFY(RfcommClipboard::isPermitted(boundary));
  QVERIFY(RfcommClipboard::encode(offer(std::string(1022, 'a') + "\xe2\x9c\x93")).empty());
  QVERIFY(RfcommClipboard::encode(offer("")).empty());
  QVERIFY(RfcommClipboard::encode(offer("\xed\xa0\x80")).empty());
  QVERIFY(!RfcommClipboard::isPermitted(wire + "x"));
  auto invalid = wire;
  invalid.back() = '\0';
  QVERIFY(!RfcommClipboard::isPermitted(invalid));
}

QTEST_MAIN(ClientProxyTests)
