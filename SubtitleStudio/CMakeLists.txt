cmake_minimum_required(VERSION 3.16)

project(SubtitleStudio VERSION 1.2.0 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Multimedia MultimediaWidgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Multimedia MultimediaWidgets)

set(PROJECT_SOURCES
        main.cpp
        mainwindow.cpp
        timelinewidget.cpp timelinewidget.h
        mainwindow.h
        mainwindow.ui
        subtitlelookup.hpp subtitleitem.hpp subtitleitem.cpp srtfilehandler.hpp srtfilehandler.cpp
)

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(SubtitleStudio
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )
# Define target properties for Android with Qt 6 as:
#    set_property(TARGET SubtitleStudio APPEND PROPERTY QT_ANDROID_PACKAGE_SOURCE_DIR
#                 ${CMAKE_CURRENT_SOURCE_DIR}/android)
# For more information, see https://doc.qt.io/qt-6/qt-add-executable.html#target-creation
else()
    if(ANDROID)
        add_library(SubtitleStudio SHARED
            ${PROJECT_SOURCES}
        )
# Define properties for Android with Qt 5 after find_package() calls as:
#    set(ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android")
    else()
        add_executable(SubtitleStudio
            ${PROJECT_SOURCES}
        )
    endif()
endif()

target_include_directories(SubtitleStudio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(SubtitleStudio PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Multimedia Qt${QT_VERSION_MAJOR}::MultimediaWidgets


)

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.SubtitleStudio)
endif()
set_target_properties(SubtitleStudio PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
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
