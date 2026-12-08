/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsSessionLock.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <Wtsapi32.h>

std::optional<bool> MSWindowsSessionLock::querySession()
{
  // Use the core's session, including when it is launched by the service.
  DWORD sessionId;
  if (!ProcessIdToSessionId(GetCurrentProcessId(), &sessionId)) {
    return std::nullopt;
  }

  LPWSTR buffer = nullptr;
  DWORD size = 0;
  if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, sessionId, WTSSessionInfoEx, &buffer, &size)) {
    return std::nullopt;
  }

  std::optional<bool> locked;
  if (buffer != nullptr && size >= sizeof(WTSINFOEXW)) {
    const auto *info = reinterpret_cast<const WTSINFOEXW *>(buffer);
    if (info->Level == 1) {
      const auto flags = info->Data.WTSInfoExLevel1.SessionFlags;
      if (flags == WTS_SESSIONSTATE_LOCK || flags == WTS_SESSIONSTATE_UNLOCK) {
        locked = flags == WTS_SESSIONSTATE_LOCK;
      }
    }
  }
  WTSFreeMemory(buffer);
  return locked;
}
