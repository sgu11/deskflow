/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "server/RfcommClipboard.h"

#include "deskflow/Clipboard.h"

#include <QByteArrayView>
#include <QtEndian>

namespace {

bool isPlainText(std::string_view text)
{
  return !text.empty() && text.size() <= RfcommClipboard::TextBytes && text.find('\0') == std::string_view::npos &&
         QByteArrayView(text.data(), text.size()).isValidUtf8();
}

} // namespace

std::string RfcommClipboard::encode(const IClipboard &clipboard)
{
  if (!clipboard.open(0))
    return {};
  const auto format = IClipboard::Format::Text;
  const auto text = clipboard.has(format) ? clipboard.get(format) : std::string();
  clipboard.close();
  if (!isPlainText(text))
    return {};

  Clipboard plain;
  plain.open(0);
  plain.add(format, text);
  plain.close();
  return plain.marshall();
}

bool RfcommClipboard::isPermitted(std::string_view data)
{
  return data.size() >= HeaderBytes && data.size() <= WireBytes && qFromBigEndian<quint32>(data.data()) == 1 &&
         qFromBigEndian<quint32>(data.data() + 4) == static_cast<quint32>(IClipboard::Format::Text) &&
         qFromBigEndian<quint32>(data.data() + 8) == data.size() - HeaderBytes && isPlainText(data.substr(HeaderBytes));
}
