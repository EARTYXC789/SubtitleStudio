QT += widgets multimedia multimediawidgets
CONFIG += c++17
TEMPLATE = app
TARGET = SubtitleStudio
VERSION = 1.2.0
SOURCES += timelinewidget.cpp  main.cpp mainwindow.cpp subtitleitem.cpp srtfilehandler.cpp
HEADERS += aspectratiowidget.h timelinewidget.h  subtitlelookup.hpp mainwindow.h subtitleitem.hpp srtfilehandler.hpp
FORMS += mainwindow.ui
