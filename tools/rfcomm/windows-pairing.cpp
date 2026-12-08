// SPDX-License-Identifier: GPL-2.0-only

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// clang-format off
#include <winsock2.h>
#include <windows.h>
#include <bluetoothapis.h>
// clang-format on

#include <array>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

bool bonded(const BLUETOOTH_DEVICE_INFO &device)
{
  return device.fAuthenticated && device.fRemembered;
}

std::string deviceName(const BLUETOOTH_DEVICE_INFO &device)
{
  const auto length = static_cast<int>(wcsnlen_s(device.szName, BLUETOOTH_MAX_NAME_SIZE));
  const auto size = WideCharToMultiByte(CP_UTF8, 0, device.szName, length, nullptr, 0, nullptr, nullptr);
  std::string name(size, '\0');
  WideCharToMultiByte(CP_UTF8, 0, device.szName, length, name.data(), size, nullptr, nullptr);
  for (char &character : name)
    if (static_cast<unsigned char>(character) < 0x20)
      character = ' ';
  return name;
}

} // namespace

void scanBluetoothDevices()
{
  BLUETOOTH_DEVICE_SEARCH_PARAMS search{};
  search.dwSize = sizeof(search);
  search.fReturnAuthenticated = TRUE;
  search.fReturnUnknown = TRUE;
  search.fIssueInquiry = TRUE;
  search.cTimeoutMultiplier = 5;

  BLUETOOTH_DEVICE_INFO device{};
  device.dwSize = sizeof(device);
  auto inquiry = BluetoothFindFirstDevice(&search, &device);
  if (!inquiry) {
    const auto error = GetLastError();
    if (error == ERROR_NO_MORE_ITEMS)
      return;
    throw std::runtime_error("Bluetooth search failed: " + std::to_string(error));
  }
  do {
    const auto majorClass = device.ulClassofDevice & 0x1f00;
    if (majorClass != 0 && majorClass != 0x0100)
      continue;
    char address[18]{};
    const auto &bytes = device.Address.rgBytes;
    std::snprintf(
        address, sizeof(address), "%02X:%02X:%02X:%02X:%02X:%02X", static_cast<unsigned>(bytes[5]),
        static_cast<unsigned>(bytes[4]), static_cast<unsigned>(bytes[3]), static_cast<unsigned>(bytes[2]),
        static_cast<unsigned>(bytes[1]), static_cast<unsigned>(bytes[0])
    );
    std::cout << address << '\t' << bonded(device) << '\t' << deviceName(device) << '\n';
  } while (BluetoothFindNextDevice(inquiry, &device));
  BluetoothFindDeviceClose(inquiry);
}

void pairBluetoothDevice(const std::array<unsigned char, 6> &peer)
{
  BLUETOOTH_DEVICE_INFO device{};
  device.dwSize = sizeof(device);
  for (const auto byte : peer)
    device.Address.ullLong = (device.Address.ullLong << 8) | byte;

  const auto lookup = BluetoothGetDeviceInfo(nullptr, &device);
  if (lookup != ERROR_SUCCESS)
    throw std::runtime_error("Bluetooth device lookup failed: " + std::to_string(lookup));
  if (bonded(device))
    return;

  std::wstring pin;
  if (!std::getline(std::wcin, pin) || pin.size() != 16 || pin.find_first_not_of(L"0123456789") != std::wstring::npos)
    throw std::runtime_error("Expected the 16-digit PIN from the Waynergy panel");

  // BlueZ's explicit PIN request uses legacy BR/EDR authentication.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4995)
#endif
  const auto result =
      BluetoothAuthenticateDevice(nullptr, nullptr, &device, pin.data(), static_cast<ULONG>(pin.size()));
#ifdef _MSC_VER
#pragma warning(pop)
#endif
  SecureZeroMemory(pin.data(), pin.size() * sizeof(wchar_t));
  if (result != ERROR_SUCCESS && result != ERROR_NO_MORE_ITEMS)
    throw std::runtime_error("Bluetooth authentication failed: " + std::to_string(result));
  if (BluetoothGetDeviceInfo(nullptr, &device) != ERROR_SUCCESS || !bonded(device))
    throw std::runtime_error("Windows did not register the Bluetooth bond");
}
