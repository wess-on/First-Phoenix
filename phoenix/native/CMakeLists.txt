cmake_minimum_required(VERSION 3.16)
project(wess_phoenix_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED wayland-client)
pkg_check_modules(CAIRO REQUIRED cairo)
pkg_check_modules(LIBJPEG REQUIRED libjpeg)
pkg_check_modules(LIBPNG REQUIRED libpng)
pkg_check_modules(PLUGIN_DEPS REQUIRED IMPORTED_TARGET lua5.4 glib-2.0 gio-2.0 pangocairo)
pkg_check_modules(CRYPTO REQUIRED IMPORTED_TARGET libcrypto)

# Вшитый SHA-256 модуля RPC (работает даже при удалении переменной окружения).
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/message_rpc.mjs" WESS_RPC_SHA256)

# В авторской копии собираем ядро, в публичной используем готовый архив.
set(core_dir "${CMAKE_CURRENT_SOURCE_DIR}/core")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/private/gpui_hook.cpp")
    find_program(PYTHON3_BIN python3 REQUIRED)
    set(WESS_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/gen")
    execute_process(
        COMMAND "${PYTHON3_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/private/gen_brand_blobs.py"
                "${WESS_GEN_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/../.."
        RESULT_VARIABLE gen_status)
    if(NOT gen_status EQUAL 0)
        message(FATAL_ERROR "Не удалось сгенерировать зашифрованные авторские метки")
    endif()
    add_library(wess_core STATIC private/gpui_hook.cpp private/fx_overlay.cpp)
    target_include_directories(wess_core PRIVATE . "${WESS_GEN_DIR}" ${WAYLAND_CLIENT_INCLUDE_DIRS} ${CAIRO_INCLUDE_DIRS})
    target_link_libraries(wess_core PRIVATE PkgConfig::PLUGIN_DEPS PkgConfig::CRYPTO dl)
    target_compile_options(wess_core PRIVATE -O3 -Wall -Wextra -Wno-unused-parameter -fvisibility=hidden -fvisibility-inlines-hidden -fno-ident -fstack-protector-strong)
elseif(EXISTS "${core_dir}/libwess_core.a" AND EXISTS "${core_dir}/SHA256SUMS")
    set(WESS_SHA256SUM "/usr/bin/sha256sum")
    if(NOT EXISTS "${WESS_SHA256SUM}")
        find_program(WESS_SHA256SUM sha256sum REQUIRED NO_DEFAULT_PATH PATHS /bin /usr/bin)
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${core_dir}/libwess_core.a" "${core_dir}/SHA256SUMS"
        branding.hpp fx_overlay.hpp gpui_hook.hpp plugins.hpp theme_presets.hpp)
    execute_process(COMMAND "${WESS_SHA256SUM}" --check --strict --quiet core/SHA256SUMS
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" RESULT_VARIABLE checksum_status)
    if(NOT checksum_status EQUAL 0)
        message(FATAL_ERROR "Ядро Phoenix повреждено или не соответствует версии заголовков")
    endif()
    add_custom_target(wess_core_verify ALL
        COMMAND "${WESS_SHA256SUM}" --check --strict --quiet core/SHA256SUMS
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Проверка целостности ядра Phoenix (SHA-256)")
    add_library(wess_core STATIC IMPORTED)
    set_target_properties(wess_core PROPERTIES IMPORTED_LOCATION "${core_dir}/libwess_core.a")
else()
    message(FATAL_ERROR "Нет ядра Phoenix. Распакуйте полный архив с каталогом phoenix/native/core")
endif()

add_library(wess_phoenix_native SHARED
    theme_presets.cpp
    elf_scanner.cpp
    theme_patcher.cpp
    font_patcher.cpp
    wallpaper.cpp
    plugins.cpp
    chat_tools.cpp
    message_log.cpp
    wayland_ui.cpp
    loader.cpp
)

target_include_directories(wess_phoenix_native PRIVATE
    ${WAYLAND_CLIENT_INCLUDE_DIRS}
    ${CAIRO_INCLUDE_DIRS}
    ${LIBJPEG_INCLUDE_DIRS}
    ${LIBPNG_INCLUDE_DIRS}
)

target_compile_options(wess_phoenix_native PRIVATE
    -O3
    -Wall
    -Wextra
    -Wno-unused-parameter
    -fvisibility=hidden
    -fvisibility-inlines-hidden
    -fno-ident
    -fstack-protector-strong
    -U_FORTIFY_SOURCE
    -D_FORTIFY_SOURCE=2
)

target_compile_definitions(wess_phoenix_native PRIVATE
    WESS_EXPECTED_RPC_SHA256="${WESS_RPC_SHA256}"
)

target_link_options(wess_phoenix_native PRIVATE
    "LINKER:-z,defs"
    "LINKER:-z,relro"
    "LINKER:-z,now"
    "LINKER:--exclude-libs,libwess_core.a"
)
if(TARGET wess_core_verify)
    add_dependencies(wess_phoenix_native wess_core_verify)
endif()
target_link_libraries(wess_phoenix_native PRIVATE
    wess_core
    PkgConfig::PLUGIN_DEPS
    PkgConfig::CRYPTO
    ${WAYLAND_CLIENT_LIBRARIES}
    ${CAIRO_LIBRARIES}
    ${LIBJPEG_LIBRARIES}
    ${LIBPNG_LIBRARIES}
    dl
    pthread
    m
)

option(WESS_PLUGIN_TESTS "Build standalone Phoenix plugin tests" OFF)
if(WESS_PLUGIN_TESTS)
    enable_testing()
    add_executable(plugins_test plugins_test.cpp plugins.cpp chat_tools.cpp theme_presets.cpp)
    target_compile_definitions(plugins_test PRIVATE WESS_MOCK_CLIPBOARD)
    target_compile_options(plugins_test PRIVATE -UNDEBUG)
    target_include_directories(plugins_test PRIVATE ${CAIRO_INCLUDE_DIRS})
    target_link_libraries(plugins_test PRIVATE PkgConfig::PLUGIN_DEPS ${CAIRO_LIBRARIES})
    add_test(NAME phoenix_plugins COMMAND plugins_test ${CMAKE_CURRENT_SOURCE_DIR}/../plugins)
    set_tests_properties(phoenix_plugins PROPERTIES TIMEOUT 8)
endif()
