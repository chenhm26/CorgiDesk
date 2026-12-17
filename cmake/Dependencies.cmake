# Pinned static packages for Mac account login, record encryption and compression.
if(NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use a 64-bit MinGW-w64 UCRT compiler with POSIX threads")
endif()

set(archives "${CMAKE_BINARY_DIR}/downloads")
if(IS_DIRECTORY "${CMAKE_SOURCE_DIR}/vendor-cache")
    set(archives "${CMAKE_SOURCE_DIR}/vendor-cache")
    set(offline TRUE)
endif()
set(deps "${CMAKE_BINARY_DIR}/_deps")
file(MAKE_DIRECTORY "${archives}" "${deps}")

function(fetch_archive name url sha256)
    set(path "${archives}/${name}")
    if(NOT EXISTS "${path}")
        if(offline)
            message(FATAL_ERROR "Missing offline dependency: ${path}")
        endif()
        message(STATUS "Fetching ${name}")
        # Windows curl uses the system certificate store, including enterprise roots.
        find_program(CURL_EXE curl.exe HINTS "$ENV{SystemRoot}/System32" REQUIRED)
        execute_process(COMMAND "${CURL_EXE}" --fail --silent --show-error --location
                        --proto "=https" --max-time 120 --retry 2 --output "${path}.part" "${url}"
                        COMMAND_ERROR_IS_FATAL ANY)
        file(SHA256 "${path}.part" downloaded)
        if(NOT downloaded STREQUAL sha256)
            message(FATAL_ERROR "SHA256 mismatch for ${name} from ${url}")
        endif()
        file(RENAME "${path}.part" "${path}")
    endif()
    file(SHA256 "${path}" actual)
    if(NOT actual STREQUAL sha256)
        message(FATAL_ERROR "SHA256 mismatch for ${path}")
    endif()
    if(NOT EXISTS "${deps}/${actual}.stamp")
        file(ARCHIVE_EXTRACT INPUT "${path}" DESTINATION "${deps}")
        file(TOUCH "${deps}/${actual}.stamp")
    endif()
endfunction()

function(msys_package package hash)
    set(name "mingw-w64-ucrt-x86_64-${package}-any.pkg.tar.zst")
    fetch_archive("${name}" "https://repo.msys2.org/mingw/ucrt64/${name}" "${hash}")
endfunction()

msys_package(nettle-3.10.2-1 327faada434bf35a8201d750e806d5232fef62a21467c5822d6340ee7bcdfe2d)
msys_package(gmp-6.3.0-3 c9b9a57e997e450ce420adc8878aac8a5625b918f40eba399a38b0d2cbc5aa91)
msys_package(zlib-1.4-3 6fdf77245cf360cb487e5494178092fc6108fdc6271f8c058af84cf679be9356)

msys_package(webview2-loader-1.0.3912.50-1 2f4ef97e1ca018425df261ab3e63b738784315d9114cdfaab64340e62fb841fc)

set(ucrt "${deps}/ucrt64")
