#include "usbdesk.h"

#include "../files/filelinks.h"
#include "usbaccess.h"

#include <algorithm>
#include <tuple>

bool UsbDesk::Row::operator==(const Row &other) const
{
    auto all = [](const Row &row) {
        return std::tie(row.port, row.name, row.detail, row.icon, row.state, row.active, row.busy, row.action, row.actionText,
                        row.canAlways, row.always, row.hint, row.problem, row.offer);
    };
    return all(*this) == all(other);
}

UsbDesk::UsbDesk(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(UsbShares::get(), &UsbShares::changed, this, &UsbDesk::refresh, Qt::QueuedConnection);
    connect(FileLinks::get(), &FileLinks::changed, this, &UsbDesk::refresh, Qt::QueuedConnection);
    connect(UsbAccess::get(), &UsbAccess::changed, this, &UsbDesk::refresh, Qt::QueuedConnection);
    refresh();
}

UsbDesk::~UsbDesk()
{
    if (!m_Uuid.isEmpty()) {
        UsbShares::get()->unwatch(m_Uuid);
    }
}

void UsbDesk::setUuid(const QString &uuid)
{
    if (uuid == m_Uuid) {
        return;
    }
    QString before = m_Uuid;
    m_Uuid = uuid;
    if (!uuid.isEmpty()) {
        UsbShares::get()->watch(uuid);
    }
    if (!before.isEmpty()) {
        UsbShares::get()->unwatch(before);
    }
    emit uuidChanged();
    refresh();
}

QString UsbDesk::pcName() const
{
    QString name = FileLinks::get()->link(m_Uuid).name;
    return name.isEmpty() ? tr("the PC") : name;
}

void UsbDesk::setShowOthers(bool show)
{
    if (show != m_ShowOthers) {
        m_ShowOthers = show;
        refresh();
    }
}

QString UsbDesk::stateTitle() const
{
    return UsbWords::title(m_Trouble, pcName());
}

QString UsbDesk::stateText() const
{
    return UsbWords::text(m_Trouble, QString(), pcName(), {});
}

UsbDesk::Row UsbDesk::describe(const UsbShares::Device &device, const QString &uuid, const QString &pc, const QString &otherPc, bool always)
{
    const UsbFound &found = device.found;
    Row row;
    row.port = QString::fromStdString(found.port);
    row.name = QString::fromStdString(found.name);
    row.icon = found.kind == UsbFound::Storage ? QStringLiteral("usb") : found.kind == UsbFound::Phone ? QStringLiteral("phone") : QStringLiteral("plug");
    row.always = always;

    QStringList detail;
    QString label = QString::fromStdString(found.label);
    if (!label.isEmpty() && label.compare(row.name, Qt::CaseInsensitive) != 0) {
        detail << label;
    }
    if (found.kind == UsbFound::Storage) {
        detail << (found.bytes > 0 ? UsbWords::size(found.bytes) : tr("Nothing inside"));
    }
    else {
        detail << (found.kind == UsbFound::Phone ? tr("Phone or camera") : tr("USB device"));
    }

    QString name = row.name;
    bool here = device.shared && device.uuid == uuid;
    QString target = device.shared && !here ? otherPc : pc;
    if (device.shared) {
        row.canAlways = here;
        switch (device.view.phase) {
        case UsbShare::Starting:
            row.state = tr("Getting it ready...");
            row.busy = true;
            row.action = QStringLiteral("giveBack");
            row.actionText = tr("Stop");
            break;
        case UsbShare::Ready:
            row.state = tr("On %1").arg(target);
            row.active = true;
            row.action = QStringLiteral("giveBack");
            row.actionText = tr("Give back");
            break;
        case UsbShare::Ejecting:
            row.state = tr("Ejecting safely...");
            row.active = true;
            row.busy = true;
            row.actionText = tr("Give back");
            break;
        case UsbShare::Waiting:
            row.state = tr("Waiting for %1").arg(target);
            row.busy = device.trouble == UsbTrouble::None || device.trouble == UsbTrouble::Unreachable;
            row.action = QStringLiteral("giveBack");
            row.actionText = device.view.wasReady ? tr("Give back") : tr("Stop");
            break;
        case UsbShare::Over:
            row.state = tr("Giving it back...");
            row.busy = true;
            row.actionText = tr("Give back");
            break;
        }
        if (here && device.view.phase == UsbShare::Ready && found.kind == UsbFound::Phone) {
            row.hint = tr("Nothing in Windows? Unlock the phone and choose File transfer.");
        }
    }
    else if (found.live) {
        row.state = tr("Not supported");
        row.hint = tr("Webcams, headsets and other live devices cannot be used this way.");
    }
    else if (found.charging) {
        row.state = tr("Only charging");
        row.hint = tr("On the phone, tap the USB message and choose File transfer.");
    }
    else if (found.tethering) {
        row.state = tr("Gives this laptop internet");
        row.hint = tr("Turn off USB tethering on the phone first.");
    }
    else {
        row.state = tr("On this laptop");
        row.canAlways = always;
        if (found.allowed) {
            row.action = QStringLiteral("use");
            row.actionText = tr("Use on PC");
        }
        else if (found.kind == UsbFound::Other) {
            row.action = QStringLiteral("allow");
            row.actionText = tr("Allow");
            row.hint = tr("Your laptop does not let apps use this device yet. Allow asks for your password once.");
        }
    }

    if (here && device.view.phase == UsbShare::Waiting && device.trouble == UsbTrouble::Unreachable) {
        row.hint = tr("%1 does not answer right now. This goes on by itself when it does.").arg(pc);
    }
    else if (device.trouble != UsbTrouble::None && device.troubleUuid == uuid
            && !(device.trouble == UsbTrouble::NoAccess && !found.allowed)) {
        row.problem = UsbWords::title(device.trouble, pc) + QStringLiteral(". ") + UsbWords::text(device.trouble, name, pc, device.users);
        row.hint.clear();
        if (device.shared && (device.trouble == UsbTrouble::OpenInWindows || device.trouble == UsbTrouble::EjectUnreachable
                || device.trouble == UsbTrouble::EjectFailed)) {
            row.offer = tr("Take back anyway");
        }
    }
    row.detail = detail.join(QStringLiteral("  \u00b7  "));
    return row;
}

static QString accessName(const UsbFound &found)
{
    return UsbAccess::oneRuleName(QString::fromStdString(found.vendor), QString::fromStdString(found.product));
}

static void addAccess(UsbDesk::Row &row, const QString &name)
{
    UsbAccess *access = UsbAccess::get();
    if (access->busy()) {
        row.action.clear();
    }
    if (access->askingFor(name)) {
        row.state = UsbDesk::tr("Waiting for your password...");
        row.busy = true;
    }
    else if (!access->problemFor(name).isEmpty()) {
        row.problem = access->problemFor(name);
        row.hint.clear();
    }
}

void UsbDesk::refresh()
{
    UsbShares *shares = UsbShares::get();
    const QList<UsbShares::Device> devices = shares->devices();
    UsbShares::Pc pc = shares->pc(m_Uuid);
    QString name = pcName();
    QVector<Row> rows;
    QSet<QString> locked;
    m_Found.clear();
    m_Others = 0;
    m_NeedsAccess = false;
    m_AnyHere = false;
    m_Looked = shares->looked();
    m_Trouble = pc.known ? pc.trouble : UsbTrouble::None;
    for (const UsbShares::Device &device : devices) {
        bool other = device.found.kind == UsbFound::Other;
        m_Others += other ? 1 : 0;
        m_AnyHere |= device.shared;
        if (other && !device.found.allowed && !device.shared) {
            locked.insert(accessName(device.found));
        }
        m_NeedsAccess |= !other && !device.found.allowed && !device.shared;
        if (other && !m_ShowOthers && !device.shared) {
            continue;
        }
        QString otherPc = device.shared ? FileLinks::get()->link(device.uuid).name : QString();
        rows << describe(device, m_Uuid, name, otherPc.isEmpty() ? tr("another PC") : otherPc, shares->always(m_Uuid, device.key));
        m_Found.insert(rows.last().port, device.found);
        if (rows.last().action == QLatin1String("allow")) {
            addAccess(rows.last(), accessName(device.found));
        }
    }
    if (m_NeedsAccess) {
        locked.insert(UsbAccess::ruleName());
    }
    UsbAccess::get()->keepOnly(locked);
    arrange(rows);
    emit changed();
}

void UsbDesk::arrange(const QVector<Row> &rows)
{
    auto holds = [](const QVector<Row> &all, const QString &port) {
        return std::any_of(all.begin(), all.end(), [&](const Row &row) { return row.port == port; });
    };
    for (int i = int(m_Rows.size()) - 1; i >= 0; i--) {
        if (!holds(rows, m_Rows[i].port)) {
            beginRemoveRows({}, i, i);
            m_Rows.removeAt(i);
            endRemoveRows();
        }
    }
    for (int i = 0; i < rows.size(); i++) {
        int old = i;
        while (old < m_Rows.size() && m_Rows[old].port != rows[i].port) {
            old++;
        }
        if (old == m_Rows.size()) {
            beginInsertRows({}, i, i);
            m_Rows.insert(i, rows[i]);
            endInsertRows();
            continue;
        }
        if (old != i) {
            beginMoveRows({}, old, old, {}, i);
            m_Rows.move(old, i);
            endMoveRows();
        }
        if (!(m_Rows[i] == rows[i])) {
            m_Rows[i] = rows[i];
            emit dataChanged(index(i), index(i));
        }
    }
}

int UsbDesk::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_Rows.size());
}

QVariant UsbDesk::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_Rows.size()) {
        return {};
    }
    const Row &row = m_Rows[index.row()];
    switch (role) {
    case PortRole:
        return row.port;
    case NameRole:
        return row.name;
    case DetailRole:
        return row.detail;
    case IconRole:
        return row.icon;
    case StateRole:
        return row.state;
    case ActiveRole:
        return row.active;
    case BusyRole:
        return row.busy;
    case ActionRole:
        return row.action;
    case ActionTextRole:
        return row.actionText;
    case CanAlwaysRole:
        return row.canAlways;
    case AlwaysRole:
        return row.always;
    case HintRole:
        return row.hint;
    case ProblemRole:
        return row.problem;
    case OfferRole:
        return row.offer;
    default:
        return {};
    }
}

QHash<int, QByteArray> UsbDesk::roleNames() const
{
    return {
        { PortRole, "port" },
        { NameRole, "name" },
        { DetailRole, "detail" },
        { IconRole, "glyph" },
        { StateRole, "stateText" },
        { ActiveRole, "active" },
        { BusyRole, "busy" },
        { ActionRole, "action" },
        { ActionTextRole, "actionText" },
        { CanAlwaysRole, "canAlways" },
        { AlwaysRole, "always" },
        { HintRole, "hint" },
        { ProblemRole, "problem" },
        { OfferRole, "offer" },
    };
}

void UsbDesk::use(const QString &port)
{
    UsbShares::get()->use(port, m_Uuid);
}

void UsbDesk::giveBack(const QString &port, bool force)
{
    UsbShares::get()->giveBack(port, force);
}

void UsbDesk::setAlways(const QString &port, bool on)
{
    UsbShares::get()->setAlways(port, m_Uuid, on);
}

void UsbDesk::allow(const QString &port)
{
    auto found = m_Found.constFind(port);
    if (found != m_Found.constEnd()) {
        UsbAccess::get()->allowOne(QString::fromStdString(found->vendor), QString::fromStdString(found->product));
    }
}

void UsbDesk::retry()
{
    UsbShares::get()->wake(m_Uuid);
    UsbShares::get()->lookAgain();
}
