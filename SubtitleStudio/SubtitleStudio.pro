QT += widgets multimedia multimediawidgets
CONFIG += c++17
TEMPLATE = app
TARGET = SubtitleStudio
VERSION = 2.0.0
lessThan(QT_MAJOR_VERSION, 6): error("SubtitleStudio requires Qt 6.5 or newer")
equals(QT_MAJOR_VERSION, 6):lessThan(QT_MINOR_VERSION, 5): error("SubtitleStudio requires Qt 6.5 or newer")
SOURCES += timelinewidget.cpp main.cpp mainwindow.cpp subtitleitem.cpp srtfilehandler.cpp
HEADERS += trackcolor.hpp editcommand.hpp subtitletimepolicy.hpp version.hpp projectfile.hpp aspectratiowidget.h timelinewidget.h subtitlelookup.hpp subtitletrack.hpp mainwindow.h subtitleitem.hpp srtfilehandler.hpp
FORMS += mainwindow.ui
# Avoid preserved, stale source-directory uic headers during out-of-source builds.
DEFINES += SUBTITLESTUDIO_QMAKE_BUILD
UI_DIR = generated-ui

SOURCES += videoexporter.cpp
HEADERS += videoexporter.h
