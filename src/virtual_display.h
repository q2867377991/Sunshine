/**
 * @file src/virtual_display.h
 * @brief Declarations for selecting a virtual display for second-screen streaming.
 */
#pragma once

// standard includes
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace display_device {
  struct EnumeratedDevice;
}  // namespace display_device

namespace virtual_display {
  /**
   * @brief A display mode advertised by the Virtual Display Driver.
   */
  struct display_mode_t {
    unsigned int width {0};  ///< Horizontal resolution in pixels.
    unsigned int height {0};  ///< Vertical resolution in pixels.
    unsigned int refresh_rate {0};  ///< Refresh rate in Hz.
  };

  /**
   * @brief Status of the optional bundled driver installer.
   */
  struct install_status_t {
    bool running {false};  ///< True while the elevated installer is running.
    bool success {false};  ///< True when the last installation completed successfully.
    bool failed {false};  ///< True when the last installation failed.
    std::string message;  ///< Human-readable result or progress message.
  };

  /**
   * @brief Check whether the virtual-display streaming mode is enabled.
   * @return True when `virtual_display` is enabled in the configuration.
   */
  [[nodiscard]] bool enabled();

  /**
   * @brief Check whether the next stream should capture the virtual display.
   *
   * The feature must be enabled and the configured target must be the virtual screen.
   * When the target is the physical screen, Sunshine behaves like a build without
   * virtual display support and keeps the physical display's current mode.
   *
   * @return True when the virtual display is the capture target.
   */
  [[nodiscard]] bool uses_virtual_screen();

  /**
   * @brief Check whether Sunshine is running with administrator privileges.
   * @return True when the current process is elevated.
   */
  [[nodiscard]] bool is_elevated();

  /**
   * @brief Enable the Virtual Display Driver device when it is disabled.
   *
   * The device is disabled between streams so it does not occupy resources or show
   * up in Windows display settings. Enabling it requires administrator privileges.
   *
   * @return True when the device is enabled or was already enabled.
   */
  bool ensure_device_enabled();

  /**
   * @brief Disable the Virtual Display Driver device so it disappears from Windows.
   *
   * Requires administrator privileges. The call is ignored when the virtual display
   * feature is disabled.
   *
   * @return True when the device was disabled or is already disabled.
   */
  bool disable_device();

  /**
   * @brief Check whether an enumerated display belongs to a virtual display driver.
   *
   * Detection prefers the Virtual Display Driver EDID signature and falls back to
   * recognizable driver and monitor names.
   *
   * @param device Enumerated display device to inspect.
   * @return True when the device appears to be a virtual display.
   */
  [[nodiscard]] bool is_virtual_device(const display_device::EnumeratedDevice &device);

  /**
   * @brief Resolve the virtual display device ID used for streaming.
   *
   * @param configured_device Explicit device ID from configuration, or an empty view to auto-detect.
   * @return Device ID suitable for display configuration, or no value when unavailable.
   */
  [[nodiscard]] std::optional<std::string> find_device_id(std::string_view configured_device);

  /**
   * @brief Check whether the bundled Virtual Display Driver package is present.
   * @return True when the driver, nefcon and installer script are available.
   */
  [[nodiscard]] bool bundle_available();

  /**
   * @brief Get the location of the active Virtual Display Driver settings file.
   *
   * The driver always reads `vdd_settings.xml` from a fixed directory, so this
   * path is used both to validate client-requested modes and by the installer.
   *
   * @return Settings file path, or an empty path when the platform has no such file.
   */
  [[nodiscard]] std::filesystem::path settings_path();

  /**
   * @brief Parse the display modes advertised by a Virtual Display Driver settings document.
   *
   * Modes are collected from the per-resolution refresh rates and from the global
   * refresh rate list, mirroring how the driver builds its own mode list.
   *
   * @param xml Settings document contents.
   * @param modes Receives every mode found in the document. Cleared first.
   * @return True when at least one usable mode was found.
   */
  bool parse_settings(std::string_view xml, std::vector<display_mode_t> &modes);

  /**
   * @brief Check whether a settings file advertises a specific display mode.
   *
   * @param settings_file Settings document to inspect.
   * @param width Requested horizontal resolution in pixels.
   * @param height Requested vertical resolution in pixels.
   * @param refresh_rate Requested refresh rate in Hz.
   * @return True or false when the file could be read, no value when it is missing or unreadable.
   */
  [[nodiscard]] std::optional<bool> mode_available_in_file(const std::filesystem::path &settings_file, unsigned int width, unsigned int height, unsigned int refresh_rate);

  /**
   * @brief Check whether the installed driver advertises a specific display mode.
   *
   * @param width Requested horizontal resolution in pixels.
   * @param height Requested vertical resolution in pixels.
   * @param refresh_rate Requested refresh rate in Hz.
   * @return True or false when the settings file could be read, no value when it is unavailable.
   */
  [[nodiscard]] std::optional<bool> mode_available(unsigned int width, unsigned int height, unsigned int refresh_rate);

  /**
   * @brief Read the display modes advertised by the installed driver.
   *
   * @return Parsed modes, or an empty list when the settings file is unavailable.
   */
  [[nodiscard]] std::vector<display_mode_t> installed_modes();

  /**
   * @brief Check whether the Virtual Display Driver device is installed.
   * @return True when a present display device reports the VDD hardware id.
   */
  [[nodiscard]] bool driver_installed();

  /**
   * @brief Start the elevated bundled driver installer.
   *
   * @param error Receives a human-readable error when starting fails.
   * @return True when the elevated installer process was started.
   */
  [[nodiscard]] bool start_installer(std::string &error);

  /**
   * @brief Read the current installer status.
   * @return Installer state and the last result message.
   */
  [[nodiscard]] install_status_t install_status();
}  // namespace virtual_display
