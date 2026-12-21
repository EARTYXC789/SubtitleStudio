QT += widgets multimedia multimediawidgets
CONFIG += c++17
TEMPLATE = app
TARGET = SubtitleStudio
VERSION = 0.2.1
SOURCES += main.cpp mainwindow.cpp subtitleitem.cpp srtfilehandler.cpp
HEADERS += subtitlelookup.hpp mainwindow.h subtitleitem.hpp srtfilehandler.hpp
FORMS += mainwindow.ui

