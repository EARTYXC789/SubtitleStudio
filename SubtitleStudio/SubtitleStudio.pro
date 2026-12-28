QT += widgets multimedia
CONFIG += c++17
TEMPLATE = app
TARGET = SubtitleStudio
VERSION = 3.0.0
lessThan(QT_MAJOR_VERSION, 6): error("SubtitleStudio requires Qt 6.5 or newer")
equals(QT_MAJOR_VERSION, 6):lessThan(QT_MINOR_VERSION, 5): error("SubtitleStudio requires Qt 6.5 or newer")
SOURCES += main.cpp mainwindow.cpp subtitleeditor.cpp videopreviewwidget.cpp timelinewidget.cpp studiotheme.cpp subtitlemodel.cpp subtitlerenderer.cpp projectfile.cpp videoexporter.cpp
HEADERS += mainwindow.h subtitleeditor.h videopreviewwidget.h timelinewidget.h studiotheme.h subtitlemodel.h subtitlerenderer.h projectfile.h videoexporter.h
SOURCES += autosubtitle.cpp
HEADERS += autosubtitle.h
FORMS += mainwindow.ui subtitlestyledialog.ui subtitleplacementdialog.ui exportvideodialog.ui ffmpegconfigdialog.ui shifttimedialog.ui
# Avoid preserved, stale source-directory uic headers during out-of-source builds.
DEFINES += SUBTITLESTUDIO_QMAKE_BUILD
UI_DIR = generated-ui
