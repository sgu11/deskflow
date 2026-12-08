/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <functional>
#include <optional>

class MSWindowsSessionLock
{
public:
  using Query = std::function<std::optional<bool>()>;

  explicit MSWindowsSessionLock(Query query = querySession) : m_query(query)
  {
  }

  // Unknown state must never be interpreted as an unlock.
  std::optional<bool> poll()
  {
    const auto locked = m_query();
    if (!locked.has_value() || *locked == m_locked) {
      return std::nullopt;
    }
    m_locked = *locked;
    return locked;
  }

  static std::optional<bool> querySession();

private:
  Query m_query;
  bool m_locked = false;
};
