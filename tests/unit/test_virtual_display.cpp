/**
 * @file tests/unit/test_virtual_display.cpp
 * @brief Tests for virtual display selection and configuration.
 */

// test includes
#include "../tests_common.h"

// standard includes
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// local includes
#include <src/config.h>
#include <src/display_device.h>
#include <src/rtsp.h>
#include <src/virtual_display.h>

namespace {
  /**
   * @brief Build an enumerated device for virtual display detection tests.
   *
   * @param friendly_name Human-readable monitor name.
   * @param product_code Optional EDID product code.
   * @return Device populated with the requested name and EDID data.
   */
  display_device::EnumeratedDevice make_device(std::string friendly_name, std::string product_code = {}) {
    display_device::EnumeratedDevice device {};
    device.m_friendly_name = std::move(friendly_name);
    device.m_device_id = "{device-id}";
    device.m_display_name = "\\\\.\\DISPLAY2";

    if (!product_code.empty()) {
      display_device::EdidData edid {};
      edid.m_product_code = std::move(product_code);
      device.m_edid = edid;
    }

    return device;
  }

  /**
   * @brief Check whether a parsed mode list contains an exact mode.
   *
   * @param modes Parsed mode list.
   * @param width Horizontal resolution.
   * @param height Vertical resolution.
   * @param refresh_rate Refresh rate in Hz.
   * @return True when the mode is present.
   */
  bool has_mode(const std::vector<virtual_display::display_mode_t> &modes, unsigned int width, unsigned int height, unsigned int refresh_rate) {
    for (const auto &mode : modes) {
      if (mode.width == width && mode.height == height && mode.refresh_rate == refresh_rate) {
        return true;
      }
    }

    return false;
  }
}  // namespace

TEST(VirtualDisplayTest, DetectsVddEdidProductCode) {
  EXPECT_TRUE(virtual_display::is_virtual_device(make_device("Generic monitor", "1337")));
}

TEST(VirtualDisplayTest, DetectsVddNames) {
  EXPECT_TRUE(virtual_display::is_virtual_device(make_device("VDD by MTT")));
  EXPECT_TRUE(virtual_display::is_virtual_device(make_device("Virtual Display Driver")));
  EXPECT_TRUE(virtual_display::is_virtual_device(make_device("MttVDD virtual monitor")));
}

TEST(VirtualDisplayTest, IgnoresPhysicalDisplays) {
  EXPECT_FALSE(virtual_display::is_virtual_device(make_device("DELL U2720Q", "A0B1")));
  EXPECT_FALSE(virtual_display::is_virtual_device(make_device("LG UltraGear")));
}

TEST(VirtualDisplayTest, UsesConfiguredDeviceIdWithoutEnumerating) {
  const auto device_id = virtual_display::find_device_id("{configured-device}");
  ASSERT_TRUE(device_id.has_value());
  EXPECT_EQ(*device_id, "{configured-device}");
}

TEST(VirtualDisplayTest, EffectiveOutputNameUsesConfiguredVirtualDevice) {
  const auto previous_video_config = config::video;
  config::video.virtual_display = true;
  config::video.virtual_display_device = "{virtual-device}";

  EXPECT_EQ(display_device::effective_output_name(), "{virtual-device}");

  config::video = previous_video_config;
}

TEST(VirtualDisplayTest, EffectiveOutputNameFallsBackToConfiguredOutput) {
  const auto previous_video_config = config::video;
  config::video.virtual_display = false;
  config::video.output_name = "{physical-device}";

  EXPECT_EQ(display_device::effective_output_name(), "{physical-device}");

  config::video = previous_video_config;
}

TEST(VirtualDisplayTest, UsesVirtualScreenRespectsTarget) {
  const auto previous_video_config = config::video;

  config::video.virtual_display = true;
  config::video.virtual_display_target = config::video_t::virtual_display_target_e::virtual_screen;
  EXPECT_TRUE(virtual_display::uses_virtual_screen());

  config::video.virtual_display_target = config::video_t::virtual_display_target_e::physical_screen;
  EXPECT_FALSE(virtual_display::uses_virtual_screen());

  config::video.virtual_display = false;
  config::video.virtual_display_target = config::video_t::virtual_display_target_e::virtual_screen;
  EXPECT_FALSE(virtual_display::uses_virtual_screen());

  config::video = previous_video_config;
}

TEST(VirtualDisplayTest, EffectiveOutputNameUsesPhysicalTarget) {
  const auto previous_video_config = config::video;
  config::video.virtual_display = true;
  config::video.virtual_display_target = config::video_t::virtual_display_target_e::physical_screen;
  config::video.output_name = "{physical-device}";
  config::video.virtual_display_device = "{virtual-device}";

  EXPECT_EQ(display_device::effective_output_name(), "{physical-device}");

  config::video = previous_video_config;
}

TEST(VirtualDisplayTest, PhysicalTargetKeepsPhysicalDisplayMode) {
  config::video_t video_config {};
  video_config.virtual_display = true;
  video_config.virtual_display_target = config::video_t::virtual_display_target_e::physical_screen;
  video_config.output_name = "{physical-device}";
  video_config.dd.configuration_option = config::video_t::dd_t::config_option_e::verify_only;
  video_config.dd.resolution_option = config::video_t::dd_t::resolution_option_e::disabled;
  video_config.dd.refresh_rate_option = config::video_t::dd_t::refresh_rate_option_e::disabled;
  video_config.dd.hdr_option = config::video_t::dd_t::hdr_option_e::disabled;

  rtsp_stream::launch_session_t session {};
  session.width = 3200;
  session.height = 1440;
  session.fps = 120;

  const auto result = display_device::parse_configuration(video_config, session);
  const auto *parsed = std::get_if<display_device::SingleDisplayConfiguration>(&result);
  ASSERT_NE(parsed, nullptr);

  EXPECT_EQ(parsed->m_device_id, "{physical-device}");
  EXPECT_FALSE(parsed->m_resolution.has_value());
  EXPECT_FALSE(parsed->m_refresh_rate.has_value());
}

TEST(VirtualDisplayTest, ParseConfigurationForcesVirtualDisplayMode) {
  config::video_t video_config {};
  video_config.virtual_display = true;
  video_config.virtual_display_device = "{virtual-device}";
  video_config.dd.configuration_option = config::video_t::dd_t::config_option_e::disabled;
  video_config.dd.resolution_option = config::video_t::dd_t::resolution_option_e::disabled;
  video_config.dd.refresh_rate_option = config::video_t::dd_t::refresh_rate_option_e::disabled;
  video_config.dd.hdr_option = config::video_t::dd_t::hdr_option_e::disabled;

  rtsp_stream::launch_session_t session {};
  session.width = 2560;
  session.height = 1440;
  session.fps = 120;

  const auto result = display_device::parse_configuration(video_config, session);
  const auto *parsed = std::get_if<display_device::SingleDisplayConfiguration>(&result);
  ASSERT_NE(parsed, nullptr);

  EXPECT_EQ(parsed->m_device_id, "{virtual-device}");
  EXPECT_EQ(parsed->m_device_prep, display_device::SingleDisplayConfiguration::DevicePreparation::EnsureActive);
  ASSERT_TRUE(parsed->m_resolution.has_value());
  EXPECT_EQ(parsed->m_resolution->m_width, 2560u);
  EXPECT_EQ(parsed->m_resolution->m_height, 1440u);
  ASSERT_TRUE(parsed->m_refresh_rate.has_value());
  EXPECT_EQ(std::get<display_device::Rational>(*parsed->m_refresh_rate).m_numerator, 120u);
}

TEST(VirtualDisplayTest, ParsesVirtualDisplayConfiguration) {
  const auto previous_video_config = config::video;
  const auto previous_apps_file = config::stream.file_apps;
  const auto temporary_apps = std::filesystem::temp_directory_path() / "sunshine_test_virtual_display_apps.json";

  {
    std::ofstream output {temporary_apps};
    output << R"({"apps":[]})";
  }
  config::stream.file_apps = temporary_apps.string();

  config::apply_config_for_test("virtual_display = enabled\nvirtual_display_target = physical\nvirtual_display_device = {configured-device}\n");

  EXPECT_TRUE(config::video.virtual_display);
  EXPECT_EQ(config::video.virtual_display_target, config::video_t::virtual_display_target_e::physical_screen);
  EXPECT_EQ(config::video.virtual_display_device, "{configured-device}");

  config::video = previous_video_config;
  config::stream.file_apps = previous_apps_file;
  config::modified_config_settings.clear();
  std::filesystem::remove(temporary_apps);
}

TEST(VirtualDisplaySettingsTest, ParsesPerResolutionAndGlobalRefreshRates) {
  const std::string xml {R"(<?xml version="1.0" encoding="UTF-8"?>
<vdd_settings>
  <global>
    <g_refresh_rate>60</g_refresh_rate>
    <g_refresh_rate>120</g_refresh_rate>
  </global>
  <resolutions>
    <resolution>
      <width>3200</width>
      <height>1440</height>
      <refresh_rate>60</refresh_rate>
    </resolution>
  </resolutions>
</vdd_settings>)"};

  std::vector<virtual_display::display_mode_t> modes;
  ASSERT_TRUE(virtual_display::parse_settings(xml, modes));

  EXPECT_EQ(modes.size(), 2u);
  EXPECT_TRUE(has_mode(modes, 3200, 1440, 60));
  EXPECT_TRUE(has_mode(modes, 3200, 1440, 120));
  EXPECT_FALSE(has_mode(modes, 3200, 1440, 90));
}

TEST(VirtualDisplaySettingsTest, ParsesMultipleResolutions) {
  const std::string xml {R"(<vdd_settings>
  <global><g_refresh_rate>90</g_refresh_rate></global>
  <resolutions>
    <resolution><width>1920</width><height>1080</height><refresh_rate>60</refresh_rate></resolution>
    <resolution><width>2560</width><height>1440</height><refresh_rate>144</refresh_rate></resolution>
  </resolutions>
</vdd_settings>)"};

  std::vector<virtual_display::display_mode_t> modes;
  ASSERT_TRUE(virtual_display::parse_settings(xml, modes));

  EXPECT_TRUE(has_mode(modes, 1920, 1080, 60));
  EXPECT_TRUE(has_mode(modes, 1920, 1080, 90));
  EXPECT_TRUE(has_mode(modes, 2560, 1440, 144));
  EXPECT_TRUE(has_mode(modes, 2560, 1440, 90));
  EXPECT_FALSE(has_mode(modes, 2560, 1440, 60));
}

TEST(VirtualDisplaySettingsTest, IgnoresIncompleteResolutions) {
  const std::string xml {R"(<vdd_settings>
  <resolutions>
    <resolution><width>1920</width></resolution>
    <resolution><height>1080</height></resolution>
    <resolution><width>2560</width><height>1440</height><refresh_rate>120</refresh_rate></resolution>
  </resolutions>
</vdd_settings>)"};

  std::vector<virtual_display::display_mode_t> modes;
  ASSERT_TRUE(virtual_display::parse_settings(xml, modes));

  EXPECT_EQ(modes.size(), 1u);
  EXPECT_TRUE(has_mode(modes, 2560, 1440, 120));
}

TEST(VirtualDisplaySettingsTest, RejectsDocumentsWithoutModes) {
  std::vector<virtual_display::display_mode_t> modes;
  EXPECT_FALSE(virtual_display::parse_settings("<vdd_settings></vdd_settings>", modes));
  EXPECT_TRUE(modes.empty());

  EXPECT_FALSE(virtual_display::parse_settings("", modes));
  EXPECT_TRUE(modes.empty());
}

TEST(VirtualDisplaySettingsTest, ChecksModesInSettingsFile) {
  const auto settings_file = std::filesystem::temp_directory_path() / "sunshine_test_vdd_settings.xml";

  {
    std::ofstream output {settings_file};
    output << R"(<vdd_settings>
  <global><g_refresh_rate>120</g_refresh_rate></global>
  <resolutions>
    <resolution><width>3200</width><height>1440</height><refresh_rate>120</refresh_rate></resolution>
  </resolutions>
</vdd_settings>)";
  }

  const auto available = virtual_display::mode_available_in_file(settings_file, 3200, 1440, 120);
  ASSERT_TRUE(available.has_value());
  EXPECT_TRUE(*available);

  const auto missing_rate = virtual_display::mode_available_in_file(settings_file, 3200, 1440, 90);
  ASSERT_TRUE(missing_rate.has_value());
  EXPECT_FALSE(*missing_rate);

  const auto missing_resolution = virtual_display::mode_available_in_file(settings_file, 1920, 1080, 120);
  ASSERT_TRUE(missing_resolution.has_value());
  EXPECT_FALSE(*missing_resolution);

  std::filesystem::remove(settings_file);

  EXPECT_FALSE(virtual_display::mode_available_in_file(settings_file, 3200, 1440, 120).has_value());
  EXPECT_FALSE(virtual_display::mode_available_in_file({}, 3200, 1440, 120).has_value());
}
