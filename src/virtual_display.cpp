/**
 * @file src/virtual_display.cpp
 * @brief Definitions for virtual display selection.
 */
// header include
#include "virtual_display.h"

// standard includes
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <string_view>
#include <vector>

// platform includes
// clang-format off
#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <setupapi.h>
  #include <shellapi.h>
#endif
// clang-format on

// local includes
#include "config.h"
#include "display_device.h"
#include "platform/common.h"

namespace virtual_display {
  namespace {
    /**
     * @brief Convert an ASCII string to lowercase for case-insensitive matching.
     * @param value String to convert.
     * @return Lowercase copy of the string.
     */
    std::string lower_copy(std::string value) {
      std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
      });
      return value;
    }

    /**
     * @brief Check whether a display name contains a virtual display marker.
     * @param haystack Lowercase display name.
     * @param needle Lowercase marker to search for.
     * @return True when the marker is present.
     */
    bool contains_marker(const std::string &haystack, const std::string_view needle) {
      return haystack.find(needle) != std::string::npos;
    }

#ifdef _WIN32
    constexpr GUID display_class_guid {0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};  ///< GUID_DEVCLASS_DISPLAY.
    std::atomic_bool installer_running {false};  ///< True while the elevated installer process is expected to be running.
    std::atomic<std::int64_t> installer_started_at_ms {0};  ///< Start time used to time out a hung installer.

    /**
     * @brief Get the directory that contains the running Sunshine executable.
     * @return Executable directory, or an empty path when it cannot be determined.
     */
    std::filesystem::path executable_dir() {
      std::wstring buffer(MAX_PATH, L'\0');
      auto length {GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()))};
      if (length == 0) {
        return {};
      }

      if (length >= buffer.size()) {
        buffer.resize(length + 1);
        length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0 || length >= buffer.size()) {
          return {};
        }
      }

      buffer.resize(length);
      return std::filesystem::path {buffer}.parent_path();
    }

    /**
     * @brief Check whether a device reports the Virtual Display Driver hardware id.
     * @param devices Device information set.
     * @param info Device to inspect.
     * @return True when the device is a VDD root device.
     */
    bool has_vdd_hardware_id(const HDEVINFO devices, const SP_DEVINFO_DATA &info) {
      DWORD type {};
      DWORD size {};
      SetupDiGetDeviceRegistryPropertyW(devices, const_cast<SP_DEVINFO_DATA *>(&info), SPDRP_HARDWAREID, &type, nullptr, 0, &size);
      if (size == 0) {
        return false;
      }

      std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1);
      if (!SetupDiGetDeviceRegistryPropertyW(devices, const_cast<SP_DEVINFO_DATA *>(&info), SPDRP_HARDWAREID, &type, reinterpret_cast<PBYTE>(buffer.data()), size, &size)) {
        return false;
      }

      for (const wchar_t *id = buffer.data(); *id; id += std::wcslen(id) + 1) {
        if (_wcsicmp(id, L"Root\\MttVDD") == 0) {
          return true;
        }
      }

      return false;
    }
#endif
  }  // namespace

  bool enabled() {
    return config::video.virtual_display;
  }

  bool is_virtual_device(const display_device::EnumeratedDevice &device) {
    // Virtual Display Driver rewrites the EDID product code to 0x1337 by default.
    if (device.m_edid && device.m_edid->m_product_code == "1337") {
      return true;
    }

    const auto names = lower_copy(device.m_friendly_name + ' ' + device.m_display_name + ' ' + device.m_device_id);
    return contains_marker(names, "vdd") ||
           contains_marker(names, "virtual display") ||
           contains_marker(names, "virtualdisplay") ||
           contains_marker(names, "mtt");
  }

  std::optional<std::string> find_device_id(const std::string_view configured_device) {
    if (!configured_device.empty()) {
      return std::string {configured_device};
    }

    const auto devices {display_device::enumerate_devices()};

    // Prefer the Virtual Display Driver EDID signature over generic name matches.
    for (const auto &device : devices) {
      if (device.m_edid && device.m_edid->m_product_code == "1337") {
        return device.m_device_id;
      }
    }

    for (const auto &device : devices) {
      if (is_virtual_device(device)) {
        return device.m_device_id;
      }
    }

    return std::nullopt;
  }

  bool bundle_available() {
#ifdef _WIN32
    const auto bundle_dir {executable_dir() / "vdd"};
    return std::filesystem::exists(bundle_dir / "driver" / "MttVDD.inf") &&
           std::filesystem::exists(bundle_dir / "nefconc.exe") &&
           std::filesystem::exists(bundle_dir / "install_vdd.ps1");
#else
    return false;
#endif
  }

  bool driver_installed() {
#ifdef _WIN32
    const auto devices {SetupDiGetClassDevsW(&display_class_guid, nullptr, nullptr, DIGCF_PRESENT)};
    if (devices == INVALID_HANDLE_VALUE) {
      return false;
    }

    SP_DEVINFO_DATA info {sizeof(SP_DEVINFO_DATA)};
    bool found {false};
    for (DWORD index = 0; SetupDiEnumDeviceInfo(devices, index, &info); ++index) {
      if (has_vdd_hardware_id(devices, info)) {
        found = true;
        break;
      }
    }

    SetupDiDestroyDeviceInfoList(devices);
    return found;
#else
    return false;
#endif
  }

  bool start_installer(std::string &error) {
#ifdef _WIN32
    if (!bundle_available()) {
      error = "The bundled Virtual Display Driver package is not available.";
      return false;
    }

    if (install_status().running) {
      error = "The Virtual Display Driver installer is already running.";
      return false;
    }

    const auto bundle_dir {executable_dir() / "vdd"};
    const auto script {bundle_dir / "install_vdd.ps1"};
    const auto result_path {std::filesystem::path {platf::appdata()} / "vdd_install_result.txt"};
    std::error_code remove_error;
    std::filesystem::remove(result_path, remove_error);
    std::filesystem::remove(result_path.string() + ".log", remove_error);

    const auto parameters {
      L"-NoProfile -ExecutionPolicy Bypass -File \"" + script.wstring() +
      L"\" -VddDir \"" + bundle_dir.wstring() +
      L"\" -ResultPath \"" + result_path.wstring() + L"\""
    };

    SHELLEXECUTEINFOW execute_info {};
    execute_info.cbSize = sizeof(execute_info);
    execute_info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    execute_info.lpVerb = L"runas";
    execute_info.lpFile = L"powershell.exe";
    execute_info.lpParameters = parameters.c_str();
    execute_info.lpDirectory = bundle_dir.c_str();
    execute_info.nShow = SW_HIDE;

    if (!ShellExecuteExW(&execute_info)) {
      const auto code {GetLastError()};
      error = code == ERROR_CANCELLED ? "Driver installation was cancelled." : std::format("Failed to start the driver installer (error {}).", code);
      return false;
    }

    if (execute_info.hProcess) {
      CloseHandle(execute_info.hProcess);
    }

    installer_started_at_ms.store(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    installer_running.store(true);
    return true;
#else
    error = "Virtual display driver installation is only supported on Windows.";
    return false;
#endif
  }

  install_status_t install_status() {
    install_status_t status;
#ifdef _WIN32
    const auto result_path {std::filesystem::path {platf::appdata()} / "vdd_install_result.txt"};
    std::error_code size_error;
    const auto result_size {std::filesystem::file_size(result_path, size_error)};
    if (!size_error && result_size > 0) {
      std::ifstream input {result_path};
      std::string first_line;
      std::string message;
      std::getline(input, first_line);
      std::getline(input, message);

      status.success = first_line == "OK";
      status.failed = first_line == "FAIL";
      status.message = message.empty() ? first_line : message;
      if (status.success || status.failed) {
        installer_running.store(false);
      }
    }

    if (!status.success && !status.failed && installer_running.load()) {
      const auto started_at {std::chrono::steady_clock::time_point {std::chrono::milliseconds {installer_started_at_ms.load()}}};
      if (std::chrono::steady_clock::now() - started_at > std::chrono::minutes {5}) {
        installer_running.store(false);
        status.failed = true;
        status.message = "The driver installer did not finish. Check the Windows administrator prompt and try again.";
      } else {
        status.running = true;
        status.message = "Installer is running. Approve the Windows administrator prompt.";
      }
    }
#endif
    return status;
  }
}  // namespace virtual_display
