QT = core network testlib
CONFIG += c++17 console testcase
CONFIG -= app_bundle debug_and_release
TARGET = filestest

FILES = $$PWD/../../app/backend/files
INCLUDEPATH += $$FILES

HEADERS += \
    $$FILES/filecrew.h \
    $$FILES/fileengine.h \
    $$FILES/fileitem.h \
    $$FILES/filelinks.h \
    $$FILES/fileparts.h \
    $$FILES/filepaths.h \
    $$FILES/filerange.h \
    $$FILES/filespans.h \
    $$FILES/filestream.h \
    $$FILES/filewire.h \
    $$FILES/filewords.h \
    $$FILES/subtitles.h

SOURCES += \
    filestest.cpp \
    $$FILES/filecrew.cpp \
    $$FILES/fileengine.cpp \
    $$FILES/fileitem.cpp \
    $$FILES/filelinks.cpp \
    $$FILES/fileparts.cpp \
    $$FILES/filepaths.cpp \
    $$FILES/filerange.cpp \
    $$FILES/filespans.cpp \
    $$FILES/filestream.cpp \
    $$FILES/filewire.cpp \
    $$FILES/filewords.cpp \
    $$FILES/subtitles.cpp
