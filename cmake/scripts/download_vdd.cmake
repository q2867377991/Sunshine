# Downloads the pinned Virtual Display Driver and nefcon packages used by the optional
# Windows virtual-display installer. Invoked at build time so the binaries are not
# committed to the repository.
if(NOT DEFINED VDD_BUNDLE_DIR OR NOT DEFINED VDD_DOWNLOAD_DIR OR NOT DEFINED VDD_SOURCE_DIR)
    message(FATAL_ERROR "download_vdd.cmake requires VDD_BUNDLE_DIR, VDD_DOWNLOAD_DIR and VDD_SOURCE_DIR")
endif()

file(MAKE_DIRECTORY "${VDD_DOWNLOAD_DIR}")
file(MAKE_DIRECTORY "${VDD_BUNDLE_DIR}/driver")

function(download_and_extract name url expected_sha256 archive_path extract_dir)
    if(NOT EXISTS "${archive_path}")
        file(DOWNLOAD "${url}" "${archive_path}"
                EXPECTED_HASH "SHA256=${expected_sha256}"
                TLS_VERIFY ON
                STATUS download_status)
        list(GET download_status 0 download_code)
        list(GET download_status 1 download_message)
        if(NOT download_code EQUAL 0)
            message(FATAL_ERROR "Failed to download ${name}: ${download_message}")
        endif()
    endif()

    file(ARCHIVE_EXTRACT INPUT "${archive_path}" DESTINATION "${extract_dir}")
endfunction()

set(vdd_archive "${VDD_DOWNLOAD_DIR}/VirtualDisplayDriver-x64.Driver.Only.zip")
set(nefcon_archive "${VDD_DOWNLOAD_DIR}/nefcon_v${NEFCON_VERSION}.zip")
set(vdd_extract "${VDD_DOWNLOAD_DIR}/vdd")
set(nefcon_extract "${VDD_DOWNLOAD_DIR}/nefcon")

download_and_extract("Virtual Display Driver ${VDD_VERSION}" "${VDD_URL}" "${VDD_SHA256}" "${vdd_archive}" "${vdd_extract}")
download_and_extract("nefcon ${NEFCON_VERSION}" "${NEFCON_URL}" "${NEFCON_SHA256}" "${nefcon_archive}" "${nefcon_extract}")

file(COPY
        "${vdd_extract}/MttVDD.inf"
        "${vdd_extract}/MttVDD.dll"
        "${vdd_extract}/MttVDD.cat"
        "${vdd_extract}/vdd_settings.xml"
        DESTINATION "${VDD_BUNDLE_DIR}/driver")
file(COPY "${nefcon_extract}/x64/nefconc.exe" DESTINATION "${VDD_BUNDLE_DIR}")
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
