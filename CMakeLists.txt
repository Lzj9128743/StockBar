cmake_minimum_required(VERSION 3.13)
project(StockBar VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    add_compile_options(
        $<$<COMPILE_LANGUAGE:CXX>:/utf-8>
        $<$<COMPILE_LANGUAGE:CXX>:/W3>
        $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
    )
    add_definitions(-DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN)
else()
    add_compile_options(-Wall -Wextra)
endif()

# ======================== 跨平台核心引擎库 (stock_core) ========================
set(CORE_SOURCES
    src/core/ConfigManager.cpp
    src/core/HttpClient.cpp
    src/core/QuoteProvider.cpp
    src/core/AlertEngine.cpp
    src/core/StockService.cpp
    src/core/Sha256.cpp
    src/core/UpdateManager.cpp
)

add_library(stock_core STATIC ${CORE_SOURCES})
target_include_directories(stock_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

if(WIN32)
    target_link_libraries(stock_core PUBLIC winhttp)
else()
    find_package(Threads REQUIRED)
    find_package(CURL REQUIRED)
    target_link_libraries(stock_core PUBLIC CURL::libcurl Threads::Threads)
    # 兼容 GCC 8 (Debian 10 / Deepin 20 早期版本) 需要显式链接 stdc++fs
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.0)
        target_link_libraries(stock_core PUBLIC stdc++fs)
    endif()
endif()

# ======================== 核心单元测试 (test_core) ========================
option(BUILD_TESTS "Build core unit tests" ON)
if(BUILD_TESTS)
    enable_testing()
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE stock_core)
    add_test(NAME core_unit_tests COMMAND test_core)
endif()

# ======================== 跨平台 Qt5 UI 与各系统宿主 ========================
option(BUILD_QT_TARGETS "Build Qt5 UI and platform taskbar targets" ON)

if(BUILD_QT_TARGETS)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    set(CMAKE_AUTOUIC ON)

    find_package(Qt5 COMPONENTS Core Gui Widgets REQUIRED)

    # 双端共用的 Qt5 UI 静态库
    add_library(stock_ui STATIC
        src/ui/StockTickerWidget.h
        src/ui/StockTickerWidget.cpp
        src/ui/StockTooltipWidget.h
        src/ui/StockTooltipWidget.cpp
        src/ui/SettingsDialog.h
        src/ui/SettingsDialog.cpp
        src/ui/UpdateDialog.h
        src/ui/UpdateDialog.cpp
    )
    target_include_directories(stock_ui PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(stock_ui PUBLIC
        stock_core
        Qt5::Core
        Qt5::Gui
        Qt5::Widgets
    )

    if(WIN32)
        # ---------------- Windows 10/11 原生独立任务栏程序 (StockBar.exe) ----------------
        add_executable(StockBar WIN32
            src/platform/windows/WinThemeHelper.h
            src/platform/windows/WinThemeHelper.cpp
            src/platform/windows/WinTaskbarHost.h
            src/platform/windows/WinTaskbarHost.cpp
            src/platform/windows/main_win.cpp
            packaging/windows/StockBar.rc
        )
        target_include_directories(StockBar PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
        )
        target_link_libraries(StockBar PRIVATE
            stock_ui
            Qt5::Core
            Qt5::Gui
            Qt5::Widgets
            dwmapi
            shell32
            advapi32
            user32
        )
        install(TARGETS StockBar RUNTIME DESTINATION .)
    elseif(UNIX AND NOT APPLE)
        # ---------------- Deepin 20 / UOS 20 原生任务栏模块 + Linux 独立悬浮条 ----------------
        set(DDE_DOCK_INCLUDE_DIR "" CACHE PATH "Path to dde-dock interface headers")
        if(NOT DDE_DOCK_INCLUDE_DIR)
            if(EXISTS "/usr/include/dde-dock/pluginsiteminterface.h")
                set(DDE_DOCK_INCLUDE_DIR "/usr/include/dde-dock")
            else()
                set(DDE_DOCK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dde-dock")
                message(STATUS "System /usr/include/dde-dock not found, using bundled Deepin 20 fallback headers: ${DDE_DOCK_INCLUDE_DIR}")
            endif()
        endif()

        set(DDE_DOCK_API_VERSION "" CACHE STRING "Override dde-dock plugin API version string (e.g. 1.2.3 or 1.1.1)")
        if(NOT DDE_DOCK_API_VERSION)
            if(EXISTS "${DDE_DOCK_INCLUDE_DIR}/constants.h")
                file(READ "${DDE_DOCK_INCLUDE_DIR}/constants.h" _dock_constants_content)
                string(REGEX MATCH "DOCK_PLUGIN_API_VERSION[ \t]+\"([^\"]+)\"" _api_match "${_dock_constants_content}")
                if(CMAKE_MATCH_1)
                    set(DDE_DOCK_API_VERSION "${CMAKE_MATCH_1}")
                endif()
            endif()
        endif()
        if(NOT DDE_DOCK_API_VERSION)
            set(DDE_DOCK_API_VERSION "1.2.3")
        endif()
        message(STATUS "Using dde-dock headers: ${DDE_DOCK_INCLUDE_DIR} (API version: ${DDE_DOCK_API_VERSION})")

        configure_file(
            ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/deepin_dock/stockbar.json.in
            ${CMAKE_CURRENT_BINARY_DIR}/dock_gen/stockbar.json
            @ONLY
        )
        configure_file(
            ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/deepin_dock/StockDockPlugin.h.in
            ${CMAKE_CURRENT_BINARY_DIR}/dock_gen/StockDockPlugin.h
            COPYONLY
        )

        # 1. Deepin 20 / UOS 20 原生底部任务栏模块 (libstockbar-dock.so)
        add_library(stockbar-dock SHARED
            ${CMAKE_CURRENT_BINARY_DIR}/dock_gen/StockDockPlugin.h
            src/platform/deepin_dock/StockDockPlugin.cpp
        )
        target_include_directories(stockbar-dock PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/dock_gen
            ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${DDE_DOCK_INCLUDE_DIR}
        )
        target_link_libraries(stockbar-dock PRIVATE
            stock_ui
            Qt5::Core
            Qt5::Gui
            Qt5::Widgets
        )

        # 2. Linux 独立桌面悬浮条与设置入口 (stockbar)
        add_executable(stockbar
            src/platform/linux_app/main_linux.cpp
        )
        target_link_libraries(stockbar PRIVATE
            stock_ui
            Qt5::Core
            Qt5::Gui
            Qt5::Widgets
        )

        install(TARGETS stockbar-dock LIBRARY DESTINATION lib/dde-dock/plugins)
        install(TARGETS stockbar RUNTIME DESTINATION bin)
        install(FILES packaging/linux/stockbar.desktop DESTINATION share/applications)
        install(FILES packaging/linux/stockbar.svg DESTINATION share/icons/hicolor/scalable/apps)
    endif()
endif()
