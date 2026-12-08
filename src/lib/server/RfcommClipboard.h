/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

class IClipboard;

namespace RfcommClipboard {

inline constexpr size_t TextBytes = 1024;
inline constexpr size_t HeaderBytes = 12;
inline constexpr size_t WireBytes = TextBytes + HeaderBytes;
// CLSZ is in KiB and includes the format header. Updated clients use the exact byte limit.
inline constexpr int32_t CompatibilityKiB = (WireBytes + 1023) / 1024;

std::string encode(const IClipboard &clipboard);
bool isPermitted(std::string_view data);

} // namespace RfcommClipboard
