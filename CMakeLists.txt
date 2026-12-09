cmake_minimum_required(VERSION 3.13)
project(stock-deepin VERSION 1.1.1 LANGUAGES CXX)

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

# ======================== 核心引擎库 (stock_core) ========================
set(CORE_SOURCES
    src/core/ConfigManager.cpp
    src/core/HttpClient.cpp
    src/core/QuoteProvider.cpp
    src/core/AlertEngine.cpp
    src/core/StockService.cpp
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

# ======================== Linux Qt5 任务栏模块 + 独立小工具 ========================
if(UNIX AND NOT APPLE)
    option(BUILD_QT_TARGETS "Build Deepin 20 dde-dock plugin and standalone app" ON)
else()
    option(BUILD_QT_TARGETS "Build Deepin 20 dde-dock plugin and standalone app" OFF)
endif()

if(BUILD_QT_TARGETS)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    set(CMAKE_AUTOUIC ON)

    find_package(Qt5 COMPONENTS Core Gui Widgets REQUIRED)

    # 优先使用本机安装的 /usr/include/dde-dock，缺失时回退到仓库自带的 Deepin 20 5.4.47 兼容头
    set(DDE_DOCK_INCLUDE_DIR "" CACHE PATH "Path to dde-dock interface headers")
    if(NOT DDE_DOCK_INCLUDE_DIR)
        if(EXISTS "/usr/include/dde-dock/pluginsiteminterface.h")
            set(DDE_DOCK_INCLUDE_DIR "/usr/include/dde-dock")
        else()
            set(DDE_DOCK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dde-dock")
            message(STATUS "System /usr/include/dde-dock not found, using bundled Deepin 20 fallback headers: ${DDE_DOCK_INCLUDE_DIR}")
        endif()
    endif()

    # 自动从本机 constants.h 提取精确的 DOCK_PLUGIN_API_VERSION，确保与 Deepin 20 / UOS 20 宿主 100% 匹配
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
        ${CMAKE_CURRENT_SOURCE_DIR}/src/dock/stock-deepin.json.in
        ${CMAKE_CURRENT_BINARY_DIR}/dock_gen/stock-deepin.json
        @ONLY
    )
    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/src/dock/StockDockPlugin.h.in
        ${CMAKE_CURRENT_BINARY_DIR}/dock_gen/StockDockPlugin.h
        COPYONLY
    )

    # 共用 Qt5 UI 静态库
    add_library(stock_ui STATIC
        src/ui/StockTickerWidget.h
        src/ui/StockTickerWidget.cpp
        src/ui/StockTooltipWidget.h
        src/ui/StockTooltipWidget.cpp
        src/ui/SettingsDialog.h
        src/ui/SettingsDialog.cpp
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

    # 1. Deepin 20 / UOS 20 原生底部任务栏模块 (libstock-deepin-dock.so)
    add_library(stock-deepin-dock SHARED
        ${CMAKE_CURRENT_BINARY_DIR}/dock_gen/StockDockPlugin.h
        src/dock/StockDockPlugin.cpp
    )
    target_include_directories(stock-deepin-dock PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}/dock_gen
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${DDE_DOCK_INCLUDE_DIR}
    )
    target_link_libraries(stock-deepin-dock PRIVATE
        stock_ui
        Qt5::Core
        Qt5::Gui
        Qt5::Widgets
    )

    # 2. 独立桌面小工具与设置入口 (stock-deepin)
    add_executable(stock-deepin
        src/app/main.cpp
    )
    target_link_libraries(stock-deepin PRIVATE
        stock_ui
        Qt5::Core
        Qt5::Gui
        Qt5::Widgets
    )

    # 安装规则（标准 /usr 前缀）
    install(TARGETS stock-deepin-dock LIBRARY DESTINATION lib/dde-dock/plugins)
    install(TARGETS stock-deepin RUNTIME DESTINATION bin)
    install(FILES packaging/stock-deepin.desktop DESTINATION share/applications)
    install(FILES packaging/stock-deepin.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()
