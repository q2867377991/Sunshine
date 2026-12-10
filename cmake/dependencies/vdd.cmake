# Optional Windows virtual-display driver bundle used by the Web UI installer.
if(NOT WIN32)
    return()
endif()

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|x86_64)$")
    message(STATUS "Virtual Display Driver bundling is only available for x64.")
    return()
endif()

option(SUNSHINE_BUNDLE_VDD "Bundle the Virtual Display Driver for the Web UI installer" ON)
if(NOT SUNSHINE_BUNDLE_VDD)
    return()
endif()

set(VDD_VERSION "26.12.3")
string(CONCAT VDD_URL
        "https://github.com/VirtualDrivers/Virtual-Display-Driver/releases/download/"
        "${VDD_VERSION}/VirtualDisplayDriver-x64.Driver.Only.zip")
set(VDD_SHA256 "9238068C6288E05445381E7BFB111D71E1A554D44F5F9293D5156D181C83C066")

set(NEFCON_VERSION "1.17.40")
set(NEFCON_URL "https://github.com/nefarius/nefcon/releases/download/v${NEFCON_VERSION}/nefcon_v${NEFCON_VERSION}.zip")
set(NEFCON_SHA256 "812BAE7ED7DFB7D6D2284BC7DE2F8CCEBC92ED2A0B1AE893C53B337096E50C1A")

set(VDD_BUNDLE_DIR "${CMAKE_BINARY_DIR}/vdd")
set(VDD_DOWNLOAD_DIR "${CMAKE_BINARY_DIR}/third-party/vdd")
set(VDD_SOURCE_DIR "${CMAKE_SOURCE_DIR}/packaging/windows/vdd")
file(MAKE_DIRECTORY "${VDD_BUNDLE_DIR}")

add_custom_command(
        OUTPUT "${VDD_BUNDLE_DIR}/.stamp"
        COMMAND "${CMAKE_COMMAND}"
                -DVDD_VERSION=${VDD_VERSION}
                -DVDD_URL=${VDD_URL}
                -DVDD_SHA256=${VDD_SHA256}
                -DNEFCON_VERSION=${NEFCON_VERSION}
                -DNEFCON_URL=${NEFCON_URL}
                -DNEFCON_SHA256=${NEFCON_SHA256}
                -DVDD_BUNDLE_DIR=${VDD_BUNDLE_DIR}
                -DVDD_DOWNLOAD_DIR=${VDD_DOWNLOAD_DIR}
                -DVDD_SOURCE_DIR=${VDD_SOURCE_DIR}
                -P "${CMAKE_SOURCE_DIR}/cmake/scripts/download_vdd.cmake"
        DEPENDS "${CMAKE_SOURCE_DIR}/cmake/scripts/download_vdd.cmake"
        COMMENT "Downloading and bundling Virtual Display Driver ${VDD_VERSION}"
        VERBATIM)

add_custom_target(vdd_driver ALL
        DEPENDS "${VDD_BUNDLE_DIR}/.stamp"
        COMMENT "Preparing bundled Virtual Display Driver")
list(APPEND SUNSHINE_TARGET_DEPENDENCIES vdd_driver)

# install(DIRECTORY) does not support COMMENT, but cmake-lint expects one for install commands.
# cmake-lint: disable=C0113
install(DIRECTORY "${VDD_BUNDLE_DIR}/"
        DESTINATION "vdd"
        COMPONENT application
        PATTERN ".stamp" EXCLUDE)
