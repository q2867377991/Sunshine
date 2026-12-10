# Downloads the pinned Virtual Display Driver and nefcon packages used by the optional
# Windows virtual-display installer. Invoked at build time so the binaries are not
# committed to the repository.
if(NOT DEFINED VDD_BUNDLE_DIR OR NOT DEFINED VDD_DOWNLOAD_DIR OR NOT DEFINED VDD_SOURCE_DIR)
    message(FATAL_ERROR "download_vdd.cmake requires VDD_BUNDLE_DIR, VDD_DOWNLOAD_DIR and VDD_SOURCE_DIR")
endif()

file(MAKE_DIRECTORY "${VDD_DOWNLOAD_DIR}")
file(MAKE_DIRECTORY "${VDD_BUNDLE_DIR}/driver")

#
# @brief Download and extract a pinned archive when it is not already cached.
#
# @param NAME Human-readable package name used in errors.
# @param URL Download URL.
# @param EXPECTED_SHA256 Expected SHA-256 digest.
# @param ARCHIVE_PATH Cached archive path.
# @param EXTRACT_DIR Directory receiving the extracted files.
#
function(download_and_extract NAME URL EXPECTED_SHA256 ARCHIVE_PATH EXTRACT_DIR)
    if(NOT EXISTS "${ARCHIVE_PATH}")
        file(DOWNLOAD "${URL}" "${ARCHIVE_PATH}"
                EXPECTED_HASH "SHA256=${EXPECTED_SHA256}"
                TLS_VERIFY ON
                STATUS download_status)
        list(GET download_status 0 download_code)
        list(GET download_status 1 download_message)
        if(NOT download_code EQUAL 0)
            message(FATAL_ERROR "Failed to download ${NAME}: ${download_message}")
        endif()
    endif()

    file(MAKE_DIRECTORY "${EXTRACT_DIR}")
    execute_process(
            COMMAND "${CMAKE_COMMAND}" -E tar xf "${ARCHIVE_PATH}"
            WORKING_DIRECTORY "${EXTRACT_DIR}"
            RESULT_VARIABLE extract_result)
    if(NOT extract_result EQUAL 0)
        message(FATAL_ERROR "Failed to extract ${NAME}.")
    endif()
endfunction()

set(VDD_ARCHIVE "${VDD_DOWNLOAD_DIR}/VirtualDisplayDriver-x64.Driver.Only.zip")
set(NEFCON_ARCHIVE "${VDD_DOWNLOAD_DIR}/nefcon_v${NEFCON_VERSION}.zip")
set(VDD_EXTRACT "${VDD_DOWNLOAD_DIR}/vdd")
set(NEFCON_EXTRACT "${VDD_DOWNLOAD_DIR}/nefcon")

download_and_extract("Virtual Display Driver ${VDD_VERSION}" "${VDD_URL}" "${VDD_SHA256}" "${VDD_ARCHIVE}" "${VDD_EXTRACT}")
download_and_extract("nefcon ${NEFCON_VERSION}" "${NEFCON_URL}" "${NEFCON_SHA256}" "${NEFCON_ARCHIVE}" "${NEFCON_EXTRACT}")

file(COPY
        "${VDD_EXTRACT}/MttVDD.inf"
        "${VDD_EXTRACT}/MttVDD.dll"
        "${VDD_EXTRACT}/MttVDD.cat"
        "${VDD_EXTRACT}/vdd_settings.xml"
        DESTINATION "${VDD_BUNDLE_DIR}/driver")
file(COPY "${NEFCON_EXTRACT}/x64/nefconc.exe" DESTINATION "${VDD_BUNDLE_DIR}")
file(COPY "${VDD_SOURCE_DIR}/" DESTINATION "${VDD_BUNDLE_DIR}")

file(WRITE "${VDD_BUNDLE_DIR}/version.txt"
        "Virtual Display Driver ${VDD_VERSION}\nnefcon ${NEFCON_VERSION}\n")
file(WRITE "${VDD_BUNDLE_DIR}/README.txt"
        "Virtual Display Driver ${VDD_VERSION}\n"
        "https://github.com/VirtualDrivers/Virtual-Display-Driver\n"
        "MIT License. See LICENSE-VDD.txt.\n\n"
        "nefcon ${NEFCON_VERSION}\n"
        "https://github.com/nefarius/nefcon\n"
        "MIT License. See LICENSE-NEFCON.txt.\n")
file(TOUCH "${VDD_BUNDLE_DIR}/.stamp")
