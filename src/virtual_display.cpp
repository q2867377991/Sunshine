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
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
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
#include "logging.h"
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

    /**
     * @brief Collect the contents of every element with a given tag pair.
     * @param text Document to search.
     * @param open_tag Opening tag including angle brackets.
     * @param close_tag Closing tag including angle brackets.
     * @return Raw contents of each matching element, in document order.
     */
    std::vector<std::string_view> element_blocks(const std::string_view text, const std::string_view open_tag, const std::string_view close_tag) {
      std::vector<std::string_view> blocks;
      std::size_t position {0};
      while (true) {
        const auto opening {text.find(open_tag, position)};
        if (opening == std::string_view::npos) {
          break;
        }

        const auto content_start {opening + open_tag.size()};
        const auto closing {text.find(close_tag, content_start)};
        if (closing == std::string_view::npos) {
          break;
        }

        blocks.emplace_back(text.substr(content_start, closing - content_start));
        position = closing + close_tag.size();
      }

      return blocks;
    }

    /**
     * @brief Parse a trimmed non-negative integer.
     * @param text Text to parse.
     * @return Parsed value, or no value when the text is not a plain integer.
     */
    std::optional<unsigned int> parse_unsigned(std::string_view text) {
      while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
      }
      while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
      }

      if (text.empty()) {
        return std::nullopt;
      }

      unsigned int value {0};
      const auto [end, error] {std::from_chars(text.data(), text.data() + text.size(), value)};
      if (error != std::errc {} || end != text.data() + text.size()) {
        return std::nullopt;
      }

      return value;
    }

    /**
     * @brief Read every integer value of a repeated element.
     * @param text Document to search.
     * @param tag Element name without angle brackets.
     * @return Parsed values, ignoring elements that are not plain integers.
     */
    std::vector<unsigned int> element_numbers(const std::string_view text, const std::string_view tag) {
      const std::string open_tag {std::format("<{}>", tag)};
      const std::string close_tag {std::format("</{}>", tag)};

      std::vector<unsigned int> values;
      for (const auto block : element_blocks(text, open_tag, close_tag)) {
        if (const auto value {parse_unsigned(block)}; value) {
          values.emplace_back(*value);
        }
      }

      return values;
    }

    /**
     * @brief Sort and remove duplicate refresh rates.
     * @param rates Rates to normalize.
     * @return Normalized rates.
     */
    std::vector<unsigned int> unique_rates(std::vector<unsigned int> rates) {
      std::sort(rates.begin(), rates.end());
      rates.erase(std::unique(rates.begin(), rates.end()), rates.end());
      return rates;
    }

    /**
     * @brief Read a Virtual Display Driver settings file.
     * @param settings_file File to read.
     * @return File contents, or no value when the file does not exist or cannot be read.
     */
    std::optional<std::string> read_settings_file(const std::filesystem::path &settings_file) {
      std::error_code exists_error;
      if (settings_file.empty() || !std::filesystem::exists(settings_file, exists_error)) {
        return std::nullopt;
      }

      std::ifstream input {settings_file};
      if (!input) {
        return std::nullopt;
      }

      return std::string {std::istreambuf_iterator<char> {input}, std::istreambuf_iterator<char> {}};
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

    /**
     * @brief Enable or disable the Virtual Display Driver device.
     *
     * Requires administrator privileges. The device is enumerated without the
     * present-only flag so that a disabled device can be found and re-enabled.
     *
     * @param enable True to enable the device, false to disable it.
     * @return True when the device state was changed.
     */
    bool set_vdd_device_enabled(const bool enable) {
      const auto devices {SetupDiGetClassDevsW(&display_class_guid, nullptr, nullptr, 0)};
      if (devices == INVALID_HANDLE_VALUE) {
        return false;
      }

      bool found {false};
      bool success {false};
      SP_DEVINFO_DATA info {sizeof(SP_DEVINFO_DATA)};
      for (DWORD index = 0; SetupDiEnumDeviceInfo(devices, index, &info); ++index) {
        if (!has_vdd_hardware_id(devices, info)) {
          continue;
        }

        found = true;
        SP_PROPCHANGE_PARAMS params {};
        params.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
        params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
        params.StateChange = enable ? DICS_ENABLE : DICS_DISABLE;
        params.Scope = DICS_FLAG_GLOBAL;
        params.HwProfile = 0;

        success = SetupDiSetClassInstallParamsW(devices, &info, &params.ClassInstallHeader, sizeof(params)) &&
                  SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, devices, &info);
        break;
      }

      SetupDiDestroyDeviceInfoList(devices);

      // Nothing to disable is fine, but a missing device cannot be enabled.
      return found ? success : !enable;
    }
#endif
  }  // namespace

  bool enabled() {
    return config::video.virtual_display;
  }

  bool uses_virtual_screen() {
    return enabled() && config::video.virtual_display_target != config::video_t::virtual_display_target_e::physical_screen;
  }

  bool is_elevated() {
#ifdef _WIN32
    HANDLE token {nullptr};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
      return false;
    }

    TOKEN_ELEVATION elevation {};
    DWORD size {0};
    const auto queried {GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size)};
    CloseHandle(token);
    return queried && elevation.TokenIsElevated != 0;
#else
    return false;
#endif
  }

  bool ensure_device_enabled() {
#ifdef _WIN32
    {
      const auto devices {display_device::enumerate_devices()};
      const auto configured {config::video.virtual_display_device};
      auto present {std::any_of(devices.begin(), devices.end(), [&configured](const display_device::EnumeratedDevice &device) {
        if (!configured.empty()) {
          return device.m_device_id == configured;
        }
        return device.m_edid && device.m_edid->m_product_code == "1337";
      })};

      if (!present) {
        // Fall back to name-based detection for other virtual display drivers.
        present = std::any_of(devices.begin(), devices.end(), [](const display_device::EnumeratedDevice &device) {
          return is_virtual_device(device);
        });
      }

      if (present) {
        return true;
      }
    }

    if (!is_elevated()) {
      BOOST_LOG(warning) << "The virtual display is disabled, but Sunshine is not running as administrator, so it cannot be enabled automatically.";
      return false;
    }

    BOOST_LOG(info) << "Enabling the virtual display device...";
    if (!set_vdd_device_enabled(true)) {
      BOOST_LOG(error) << "Failed to enable the Virtual Display Driver device.";
      return false;
    }

    return true;
#else
    return true;
#endif
  }

  bool disable_device() {
#ifdef _WIN32
    if (!enabled()) {
      return true;
    }

    if (!is_elevated()) {
      BOOST_LOG(warning) << "Skipping virtual display teardown because Sunshine is not running as administrator.";
      return false;
    }

    BOOST_LOG(info) << "Disabling the virtual display device so it disappears while idle...";
    if (!set_vdd_device_enabled(false)) {
      BOOST_LOG(error) << "Failed to disable the Virtual Display Driver device.";
      return false;
    }

    return true;
#else
    return true;
#endif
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

  std::filesystem::path settings_path() {
#ifdef _WIN32
    // The driver reads its configuration from a fixed directory that is not configurable.
    return std::filesystem::path {L"C:\\VirtualDisplayDriver\\vdd_settings.xml"};
#else
    return {};
#endif
  }

  bool parse_settings(const std::string_view xml, std::vector<display_mode_t> &modes) {
    modes.clear();

    std::vector<unsigned int> global_rates;
    for (const auto global : element_blocks(xml, "<global>", "</global>")) {
      const auto rates {element_numbers(global, "g_refresh_rate")};
      global_rates.insert(global_rates.end(), rates.begin(), rates.end());
    }
    global_rates = unique_rates(std::move(global_rates));

    for (const auto block : element_blocks(xml, "<resolution>", "</resolution>")) {
      const auto widths {element_numbers(block, "width")};
      const auto heights {element_numbers(block, "height")};
      if (widths.empty() || heights.empty()) {
        continue;
      }

      // The driver adds the per-resolution refresh rate and then repeats every
      // resolution for each global refresh rate, so mirror that behaviour here.
      auto rates {element_numbers(block, "refresh_rate")};
      rates.insert(rates.end(), global_rates.begin(), global_rates.end());
      rates = unique_rates(std::move(rates));

      for (const auto rate : rates) {
        if (widths.front() > 0 && heights.front() > 0 && rate > 0) {
          modes.push_back(display_mode_t {widths.front(), heights.front(), rate});
        }
      }
    }

    return !modes.empty();
  }

  std::optional<bool> mode_available_in_file(const std::filesystem::path &settings_file, const unsigned int width, const unsigned int height, const unsigned int refresh_rate) {
    const auto xml {read_settings_file(settings_file)};
    if (!xml) {
      return std::nullopt;
    }

    std::vector<display_mode_t> modes;
    parse_settings(*xml, modes);

    return std::any_of(modes.begin(), modes.end(), [width, height, refresh_rate](const display_mode_t &mode) {
      return mode.width == width && mode.height == height && mode.refresh_rate == refresh_rate;
    });
  }

  std::optional<bool> mode_available(const unsigned int width, const unsigned int height, const unsigned int refresh_rate) {
#ifdef _WIN32
    return mode_available_in_file(settings_path(), width, height, refresh_rate);
#else
    static_cast<void>(width);
    static_cast<void>(height);
    static_cast<void>(refresh_rate);
    return std::nullopt;
#endif
  }

  std::vector<display_mode_t> installed_modes() {
    const auto xml {read_settings_file(settings_path())};
    if (!xml) {
      return {};
    }

    std::vector<display_mode_t> modes;
    parse_settings(*xml, modes);
    return modes;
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

        // Report the result once so the Web UI falls back to the regular driver
        // status on the next request instead of showing the old message forever.
        std::error_code remove_error;
        std::filesystem::remove(result_path, remove_error);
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
