/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2015 - 2016 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "server/ClientProxy1_6.h"

#include "base/Log.h"
#include "deskflow/ClipboardChunk.h"
#include "deskflow/ProtocolUtil.h"
#include "deskflow/StreamChunker.h"
#include "io/IStream.h"
#include "server/RfcommClipboard.h"
#include "server/Server.h"

#include <algorithm>
#include <utility>

//
// ClientProxy1_6
//

ClientProxy1_6::ClientProxy1_6(const std::string &name, deskflow::IStream *stream, Server *server, IEventQueue *events)
    : ClientProxy1_5(name, stream, server, events),
      m_events(events)
{
  m_events->addHandler(EventTypes::ClipboardSending, this, [this](const auto &e) {
    ClipboardChunk::send(getStream(), e.getDataObject());
  });
}

ClientProxy1_6::~ClientProxy1_6()
{
  m_events->removeHandler(EventTypes::ClipboardSending, this);
}

void ClientProxy1_6::setClipboard(ClipboardID id, const IClipboard *clipboard)
{
  if (!m_clipboard[id].m_dirty)
    return;
  m_clipboard[id].m_dirty = false;

  std::string data;
  if (usesRfcomm()) {
    data = RfcommClipboard::encode(*clipboard);
    if (data.empty() || data.size() > m_server->getMaximumClipboardSizeBytes())
      return;
    ProtocolUtil::writef(getStream(), kMsgCClipboard, id, 0);
  } else {
    Clipboard::copy(&m_clipboard[id].m_clipboard, clipboard);
    data = m_clipboard[id].m_clipboard.marshall();
  }

  LOG_DEBUG("sending clipboard %d to \"%s\"", id, getName().c_str());
  StreamChunker::sendClipboard(data, id, 0, m_events, this);
}

bool ClientProxy1_6::recvClipboard()
{
  // parse message
  ClipboardID id;
  uint32_t seq;

  const bool rfcomm = usesRfcomm();
  const auto globalLimit = m_server->getMaximumClipboardSizeBytes();
  const auto limit = rfcomm ? std::min(globalLimit, RfcommClipboard::WireBytes) : globalLimit;
  const auto r = ClipboardChunk::assemble(getStream(), m_clipboardDataCached, id, seq, m_clipboardChunkState, limit);

  if (r == TransferState::Started) {
    size_t size = ClipboardChunk::getExpectedSize(m_clipboardChunkState);
    LOG_DEBUG("receiving clipboard %d size=%zu", id, size);
  } else if (r == TransferState::Finished) {
    const auto data = std::exchange(m_clipboardDataCached, {});
    if (rfcomm && !RfcommClipboard::isPermitted(data))
      return true;
    LOG(
        (CLOG_DEBUG "received client \"%s\" clipboard %d seqnum=%d, size=%zu", getName().c_str(), id, seq, data.size())
    );
    m_clipboard[id].m_clipboard.unmarshall(data, 0);
    m_clipboard[id].m_sequenceNumber = seq;

    // notify
    if (rfcomm)
      notifyClipboardGrabbed(id, seq);
    auto *info = new ClipboardInfo;
    info->m_id = id;
    info->m_sequenceNumber = seq;
    m_events->addEvent(Event(EventTypes::ClipboardChanged, getEventTarget(), info));
  } else if (r == TransferState::Error) {
    return false;
  }

  return true;
}
