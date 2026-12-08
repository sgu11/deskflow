/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "server/RfcommPacketStream.h"

#include "base/IEventQueue.h"
#include "deskflow/ProtocolTypes.h"

#include <cstring>

RfcommPacketStream::RfcommPacketStream(
    IEventQueue *events, deskflow::IStream *stream, std::chrono::microseconds motionInterval
)
    : PacketStreamFilter(events, stream, false),
      m_events(events),
      m_motionInterval(motionInterval)
{
  m_events->addHandler(EventTypes::Timer, this, [this](const auto &) { sendPendingMotion(); });
}

RfcommPacketStream::~RfcommPacketStream()
{
  clearTimer();
  m_events->removeHandler(EventTypes::Timer, this);
}

void RfcommPacketStream::write(const void *packet, uint32_t size)
{
  if (size != m_pendingMotion.size() || std::memcmp(packet, kMsgDMouseMove, 4) != 0) {
    // A click, a wheel tick or another command must see the preceding position.
    sendPendingMotion();
    PacketStreamFilter::write(packet, size);
    return;
  }

  const auto now = Clock::now();
  if (now >= m_nextMotion) {
    // A newer absolute position also replaces a pending position whose timer hasn't run yet.
    clearTimer();
    sendMotion(packet);
    return;
  }

  std::memcpy(m_pendingMotion.data(), packet, size);
  if (!m_motionTimer) {
    m_motionTimer = m_events->newOneShotTimer(std::chrono::duration<double>(m_nextMotion - now).count(), this);
  }
}

void RfcommPacketStream::flush()
{
  sendPendingMotion();
  PacketStreamFilter::flush();
}

void RfcommPacketStream::shutdownOutput()
{
  sendPendingMotion();
  PacketStreamFilter::shutdownOutput();
}

void RfcommPacketStream::close()
{
  clearTimer();
  PacketStreamFilter::close();
}

void RfcommPacketStream::clearTimer()
{
  if (m_motionTimer) {
    m_events->deleteTimer(m_motionTimer);
    m_motionTimer = nullptr;
  }
}

void RfcommPacketStream::sendPendingMotion()
{
  if (m_motionTimer) {
    clearTimer();
    sendMotion(m_pendingMotion.data());
  }
}

void RfcommPacketStream::sendMotion(const void *packet)
{
  m_nextMotion = Clock::now() + m_motionInterval;
  PacketStreamFilter::write(packet, static_cast<uint32_t>(m_pendingMotion.size()));
}
