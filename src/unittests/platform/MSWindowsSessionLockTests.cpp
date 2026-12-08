/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsSessionLock.h"

#include <QTest>

class MSWindowsSessionLockTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void startupUnlockedDoesNotSendUnlock()
  {
    MSWindowsSessionLock monitor([] { return false; });
    QVERIFY(!monitor.poll().has_value());
  }

  void startupLockedAndRepeatedPolls()
  {
    MSWindowsSessionLock monitor([] { return true; });
    QCOMPARE(monitor.poll(), std::optional<bool>(true));
    QVERIFY(!monitor.poll().has_value());
  }

  void unknownStatePreservesLockUntilConfirmedUnlock()
  {
    std::optional<bool> state = true;
    MSWindowsSessionLock monitor([&] { return state; });
    QCOMPARE(monitor.poll(), std::optional<bool>(true));
    state = std::nullopt;
    QVERIFY(!monitor.poll().has_value());
    state = true;
    QVERIFY(!monitor.poll().has_value());
    state = false;
    QCOMPARE(monitor.poll(), std::optional<bool>(false));
    QVERIFY(!monitor.poll().has_value());
    state = true;
    QCOMPARE(monitor.poll(), std::optional<bool>(true));
  }

  void initiallyUnavailableSessionRecoversWhileLocked()
  {
    std::optional<bool> state;
    MSWindowsSessionLock monitor([&] { return state; });
    QVERIFY(!monitor.poll().has_value());
    state = true;
    QCOMPARE(monitor.poll(), std::optional<bool>(true));
  }
};

QTEST_GUILESS_MAIN(MSWindowsSessionLockTests)
#include "MSWindowsSessionLockTests.moc"
