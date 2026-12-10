/**
 * @file src/virtual_display.h
 * @brief Declarations for selecting a virtual display for second-screen streaming.
 */
#pragma once

// standard includes
#include <optional>
#include <string>
#include <string_view>

namespace display_device {
  struct EnumeratedDevice;
}  // namespace display_device

namespace virtual_display {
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
