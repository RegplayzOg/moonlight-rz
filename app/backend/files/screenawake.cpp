#include "screenawake.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(HAVE_DBUS)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#endif

ScreenAwake::~ScreenAwake()
{
    set(false);
}

void ScreenAwake::set(bool awake)
{
    if (awake == m_Awake) {
        return;
    }
    m_Awake = awake;
#ifdef Q_OS_WIN
    SetThreadExecutionState(awake ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
#elif defined(HAVE_DBUS)
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"),
                                                       QStringLiteral("/org/freedesktop/ScreenSaver"),
                                                       QStringLiteral("org.freedesktop.ScreenSaver"),
                                                       awake ? QStringLiteral("Inhibit") : QStringLiteral("UnInhibit"));
    call.setAutoStartService(false);
    if (!awake) {
        if (m_Cookie != 0) {
            call << m_Cookie;
            bus.asyncCall(call);
            m_Cookie = 0;
        }
        return;
    }
    call << QStringLiteral("rzgc") << QStringLiteral("Playing a video");
    QDBusPendingReply<uint> reply = bus.asyncCall(call, 1000);
    reply.waitForFinished();
    if (reply.isValid()) {
        m_Cookie = reply.value();
    }
#endif
}
