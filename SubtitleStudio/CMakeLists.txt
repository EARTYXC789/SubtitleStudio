cmake_minimum_required(VERSION 3.16)

project(SubtitleStudio VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Multimedia)
set(QT_VERSION_MAJOR 6)
set(QT_VERSION ${Qt6_VERSION})

# 核心資料與檔案持久化層（僅依賴 QtCore / QtGui，不耦合視窗元件）
set(STUDIO_CORE_SOURCES
    subtitlemodel.cpp
    subtitlemodel.h
    projectfile.cpp
    projectfile.h
)

# 共用字幕排版與匯出圖層渲染
set(STUDIO_RENDER_SOURCES
    subtitlerenderer.cpp
    subtitlerenderer.h
)

# 視窗、主題、預覽、時間軸、視覺編輯器、影音匯出與 Qt Designer 表單
set(STUDIO_WINDOW_SOURCES
    ${STUDIO_RENDER_SOURCES}
    studiotheme.cpp
    studiotheme.h
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    subtitlestyledialog.ui
    subtitleplacementdialog.ui
    exportvideodialog.ui
    ffmpegconfigdialog.ui
    shifttimedialog.ui
    subtitleeditor.cpp
    subtitleeditor.h
    videopreviewwidget.cpp
    videopreviewwidget.h
    timelinewidget.cpp
    timelinewidget.h
    videoexporter.cpp
    videoexporter.h
    autosubtitle.cpp
    autosubtitle.h
)

# 以共用靜態程式庫編譯核心與視窗模組，避免主程式與多組測試重複編譯相同翻譯單元
add_library(studio_core STATIC ${STUDIO_CORE_SOURCES})
target_include_directories(studio_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(studio_core PUBLIC Qt${QT_VERSION_MAJOR}::Gui)

add_library(studio_window STATIC ${STUDIO_WINDOW_SOURCES})
target_include_directories(studio_window PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(studio_window PUBLIC
    studio_core
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Multimedia
)

qt_add_executable(SubtitleStudio MANUAL_FINALIZATION main.cpp)
target_link_libraries(SubtitleStudio PRIVATE studio_window)

set_target_properties(SubtitleStudio PROPERTIES
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS SubtitleStudio
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(SubtitleStudio)
endif()

# 自動化回歸測試套件
include(CTest)
if(BUILD_TESTING)
    add_executable(week1_tests tests/week1_tests.cpp)
    target_link_libraries(week1_tests PRIVATE studio_window)
    add_test(NAME week1_tests COMMAND week1_tests -platform offscreen)

    if(QT_VERSION_MAJOR EQUAL 6)
        add_executable(week2_tests tests/week2_tests.cpp)
        target_link_libraries(week2_tests PRIVATE studio_window)
        add_test(NAME week2_tests COMMAND week2_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/week2_fixture.mp4)
        set_tests_properties(week2_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)

        add_executable(week3_tests tests/week3_tests.cpp)
        target_link_libraries(week3_tests PRIVATE studio_window)
        add_test(NAME week3_tests COMMAND week3_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/week2_fixture.mp4)
        set_tests_properties(week3_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    endif()

    add_executable(week4_tests tests/week4_tests.cpp)
    target_link_libraries(week4_tests PRIVATE studio_window)
    add_test(NAME week4_tests COMMAND week4_tests -platform offscreen)
    set_tests_properties(week4_tests PROPERTIES TIMEOUT 60)

    add_executable(gui_layout_tests tests/gui_layout_tests.cpp)
    target_link_libraries(gui_layout_tests PRIVATE studio_window)
    add_test(NAME gui_layout_tests COMMAND gui_layout_tests -platform offscreen)

    if(QT_VERSION_MAJOR EQUAL 6)
        add_executable(player_tests tests/player_tests.cpp)
        target_link_libraries(player_tests PRIVATE studio_window)
        add_test(NAME player_tests COMMAND player_tests -platform offscreen)
        set_tests_properties(player_tests PROPERTIES TIMEOUT 30)
    endif()

    foreach(test_target week1_tests week2_tests week3_tests week4_tests gui_layout_tests player_tests)
        target_compile_definitions(${test_target} PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    endforeach()

    add_executable(track_tests tests/track_tests.cpp)
    target_compile_definitions(track_tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(track_tests PRIVATE studio_window)
    add_test(NAME track_tests COMMAND track_tests -platform offscreen)
    set_tests_properties(track_tests PROPERTIES TIMEOUT 60)

    add_executable(project_tests tests/project_tests.cpp)
    target_link_libraries(project_tests PRIVATE studio_core)
    add_test(NAME project_tests COMMAND project_tests)

    add_executable(undo_tests tests/undo_tests.cpp)
    target_compile_definitions(undo_tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(undo_tests PRIVATE studio_window)
    add_test(NAME undo_tests COMMAND undo_tests -platform offscreen)
    set_tests_properties(undo_tests PROPERTIES TIMEOUT 60)

    add_executable(export_tests tests/export_tests.cpp)
    target_link_libraries(export_tests PRIVATE studio_window)
    add_test(NAME export_tests COMMAND export_tests -platform offscreen)
endif()
