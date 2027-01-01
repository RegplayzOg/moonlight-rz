DEFINES += HAVE_USB

USB_PARTS = \
    usb \
    usbaccess \
    usbdesk \
    usbengine \
    usbhands \
    usbpipe \
    usbport \
    usbrelease \
    usbscout \
    usbshape \
    usbshare \
    usbshares \
    usbtls \
    usbwire \
    usbwords

for(part, USB_PARTS) {
    SOURCES += $$PWD/$${part}.cpp
    HEADERS += $$PWD/$${part}.h
}
