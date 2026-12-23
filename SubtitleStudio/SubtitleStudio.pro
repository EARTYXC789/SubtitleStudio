QT += widgets multimedia
CONFIG += c++17
TEMPLATE = app
TARGET = SubtitleStudio
VERSION = 2.2.0
lessThan(QT_MAJOR_VERSION, 6): error("SubtitleStudio requires Qt 6.5 or newer")
equals(QT_MAJOR_VERSION, 6):lessThan(QT_MINOR_VERSION, 5): error("SubtitleStudio requires Qt 6.5 or newer")
SOURCES += videopreviewwidget.cpp timelinewidget.cpp main.cpp mainwindow.cpp subtitlemodel.cpp srtfilehandler.cpp studiotheme.cpp studioicons.cpp
HEADERS += videopreviewwidget.h trackcolor.h subtitlemodel.h version.h projectfile.h aspectratiowidget.h timelinewidget.h subtitlelookup.h mainwindow.h srtfilehandler.h studiotheme.h studioicons.h
FORMS += mainwindow.ui subtitlestyledialog.ui subtitleplacementdialog.ui exportvideodialog.ui ffmpegconfigdialog.ui shifttimedialog.ui
# Avoid preserved, stale source-directory uic headers during out-of-source builds.
DEFINES += SUBTITLESTUDIO_QMAKE_BUILD
UI_DIR = generated-ui

SOURCES += videoexporter.cpp
HEADERS += videoexporter.h

SOURCES += subtitlelookup.cpp projectfile.cpp subtitlestyle.cpp

SOURCES += subtitlerenderer.cpp subtitleoverlay.cpp
HEADERS += subtitlestyle.h subtitlerenderer.h subtitleoverlay.h
SOURCES += subtitleeditor.cpp
HEADERS += subtitleeditor.h
