DEFINES += HAVE_FILES
QT += qml quick network

!disable-player:qtHaveModule(multimedia) {
    message(Video and music player enabled)

    QT += multimedia
    DEFINES += HAVE_MULTIMEDIA
}

unix:!macx:qtHaveModule(dbus) {
    QT += dbus
    DEFINES += HAVE_DBUS
}

FILE_PARTS = \
    filebrowser \
    filecaller \
    filecrew \
    fileengine \
    fileitem \
    filejobs \
    filelinks \
    filelistmodel \
    filememory \
    fileopener \
    fileparts \
    filepaths \
    fileplayer \
    filerange \
    files \
    filespans \
    filestream \
    filetext \
    filethumbs \
    filetransfers \
    filewire \
    filewords \
    screenawake \
    subtitles

for(part, FILE_PARTS) {
    SOURCES += $$PWD/$${part}.cpp
    HEADERS += $$PWD/$${part}.h
}
