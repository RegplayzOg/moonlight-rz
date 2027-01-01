QT = core network dbus testlib
CONFIG += c++17 console testcase link_pkgconfig sanitizer sanitize_address sanitize_undefined
CONFIG -= app_bundle debug_and_release
TARGET = usbtest
PKGCONFIG += openssl
DEFINES += HAVE_DBUS
LIBS += -lpthread

USB = $$PWD/../../app/backend/usb
FILES = $$PWD/../../app/backend/files
INCLUDEPATH += $$USB $$FILES $$PWD

HEADERS += \
    $$FILES/filelinks.h \
    $$USB/usbaccess.h \
    $$USB/usbdesk.h \
    $$USB/usbshares.h

SOURCES += \
    usbtest.cpp \
    $$FILES/filelinks.cpp \
    $$USB/usbaccess.cpp \
    $$USB/usbdesk.cpp \
    $$USB/usbengine.cpp \
    $$USB/usbpipe.cpp \
    $$USB/usbport.cpp \
    $$USB/usbrelease.cpp \
    $$USB/usbscout.cpp \
    $$USB/usbshape.cpp \
    $$USB/usbshare.cpp \
    $$USB/usbshares.cpp \
    $$USB/usbtls.cpp \
    $$USB/usbwire.cpp \
    $$USB/usbwords.cpp

RESOURCES += rule.qrc
