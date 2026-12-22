cmake_minimum_required(VERSION 3.16)

project(SubtitleStudio VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Multimedia MultimediaWidgets)
set(QT_VERSION_MAJOR 6)
set(QT_VERSION ${Qt6_VERSION})

set(PROJECT_SOURCES
        videoexporter.cpp videoexporter.h
        main.cpp
        mainwindow.cpp
        timelinewidget.cpp timelinewidget.h
        mainwindow.h
        mainwindow.ui
        trackcolor.hpp subtitletrack.hpp aspectratiowidget.h editcommand.hpp projectfile.hpp subtitletimepolicy.hpp version.hpp subtitlelookup.hpp subtitleitem.hpp subtitleitem.cpp srtfilehandler.hpp srtfilehandler.cpp
)

qt_add_executable(SubtitleStudio MANUAL_FINALIZATION ${PROJECT_SOURCES})

target_include_directories(SubtitleStudio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(SubtitleStudio PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Multimedia Qt${QT_VERSION_MAJOR}::MultimediaWidgets


)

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


include(CTest)
if(BUILD_TESTING)
    add_executable(week1_tests tests/week1_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui timelinewidget.cpp timelinewidget.h
        subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(week1_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(week1_tests PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Multimedia Qt${QT_VERSION_MAJOR}::MultimediaWidgets)
    add_test(NAME week1_tests COMMAND week1_tests -platform offscreen)
endif()

if(BUILD_TESTING AND QT_VERSION_MAJOR EQUAL 6)
    add_executable(week2_tests tests/week2_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui timelinewidget.cpp timelinewidget.h subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(week2_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(week2_tests PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets)
    add_test(NAME week2_tests COMMAND week2_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/week2_fixture.mp4)
    set_tests_properties(week2_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()


if(BUILD_TESTING AND QT_VERSION_MAJOR EQUAL 6)
    add_executable(week3_tests tests/week3_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui timelinewidget.cpp timelinewidget.h subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(week3_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(week3_tests PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets)
    add_test(NAME week3_tests COMMAND week3_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/week2_fixture.mp4)
    set_tests_properties(week3_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

if(BUILD_TESTING)
    add_executable(week4_tests tests/week4_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui timelinewidget.cpp timelinewidget.h subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(week4_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(week4_tests PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Multimedia Qt${QT_VERSION_MAJOR}::MultimediaWidgets)
    add_test(NAME week4_tests COMMAND week4_tests -platform offscreen)
    set_tests_properties(week4_tests PROPERTIES TIMEOUT 60)
endif()

if(BUILD_TESTING)
    add_executable(gui_layout_tests tests/gui_layout_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui
        aspectratiowidget.h timelinewidget.cpp timelinewidget.h subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(gui_layout_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(gui_layout_tests PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Multimedia Qt${QT_VERSION_MAJOR}::MultimediaWidgets)
    add_test(NAME gui_layout_tests COMMAND gui_layout_tests -platform offscreen)
endif()

if(BUILD_TESTING AND QT_VERSION_MAJOR EQUAL 6)
    add_executable(player_tests tests/player_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui timelinewidget.cpp timelinewidget.h subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(player_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(player_tests PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets)
    add_test(NAME player_tests COMMAND player_tests -platform offscreen)
    set_tests_properties(player_tests PROPERTIES TIMEOUT 30)
endif()

if(BUILD_TESTING)
    foreach(test_target week1_tests week2_tests week3_tests week4_tests gui_layout_tests player_tests)
        target_compile_definitions(${test_target} PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    endforeach()
endif()

if(BUILD_TESTING)
    add_executable(track_tests tests/track_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui timelinewidget.cpp timelinewidget.h subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(track_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(track_tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(track_tests PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets)
    add_test(NAME track_tests COMMAND track_tests -platform offscreen)
    set_tests_properties(track_tests PROPERTIES TIMEOUT 60)
endif()

if(BUILD_TESTING)
    add_executable(project_tests tests/project_tests.cpp subtitleitem.cpp)
    target_include_directories(project_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(project_tests PRIVATE Qt6::Core)
    add_test(NAME project_tests COMMAND project_tests)
endif()

if(BUILD_TESTING)
    add_executable(undo_tests tests/undo_tests.cpp mainwindow.cpp mainwindow.h mainwindow.ui timelinewidget.cpp timelinewidget.h subtitleitem.cpp srtfilehandler.cpp)
    target_include_directories(undo_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(undo_tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(undo_tests PRIVATE Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets)
    add_test(NAME undo_tests COMMAND undo_tests -platform offscreen)
    set_tests_properties(undo_tests PROPERTIES TIMEOUT 60)
endif()

if(BUILD_TESTING)
 foreach(t week1_tests week2_tests week3_tests week4_tests gui_layout_tests player_tests track_tests undo_tests)
  target_sources(${t} PRIVATE videoexporter.cpp videoexporter.h)
 endforeach()
 add_executable(export_tests tests/export_tests.cpp videoexporter.cpp videoexporter.h)
 target_include_directories(export_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
 target_link_libraries(export_tests PRIVATE Qt6::Widgets)
 add_test(NAME export_tests COMMAND export_tests -platform offscreen)
endif()
