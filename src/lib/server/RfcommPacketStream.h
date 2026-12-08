/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/PacketStreamFilter.h"

#include <array>
#include <chrono>

class EventQueueTimer;

class RfcommPacketStream final : public PacketStreamFilter
{
public:
  RfcommPacketStream(IEventQueue *events, deskflow::IStream *stream, std::chrono::microseconds motionInterval);
  ~RfcommPacketStream() override;

  void write(const void *packet, uint32_t size) override;
  void flush() override;
  void shutdownOutput() override;
  void close() override;

private:
  void clearTimer();
  void sendPendingMotion();
  void sendMotion(const void *packet);

  using Clock = std::chrono::steady_clock;
  IEventQueue *const m_events;
  const std::chrono::microseconds m_motionInterval;
  EventQueueTimer *m_motionTimer = nullptr;
  Clock::time_point m_nextMotion = (Clock::time_point::min)();
  // DMMV consists of the four-byte command and two 16-bit absolute coordinates.
  std::array<uint8_t, 8> m_pendingMotion{};
};
