#pragma once

#include "usbshares.h"

#include <QAbstractListModel>
#include <QString>
#include <QVector>

class UsbDesk : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString uuid READ uuid WRITE setUuid NOTIFY uuidChanged)
    Q_PROPERTY(QString pcName READ pcName NOTIFY changed)
    Q_PROPERTY(bool looked READ looked NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int others READ others NOTIFY changed)
    Q_PROPERTY(bool showOthers READ showOthers WRITE setShowOthers NOTIFY changed)
    Q_PROPERTY(bool needsAccess READ needsAccess NOTIFY changed)
    Q_PROPERTY(bool blocked READ blocked NOTIFY changed)
    Q_PROPERTY(QString stateTitle READ stateTitle NOTIFY changed)
    Q_PROPERTY(QString stateText READ stateText NOTIFY changed)

public:
    enum Role
    {
        PortRole = Qt::UserRole + 1,
        NameRole,
        DetailRole,
        IconRole,
        StateRole,
        ActiveRole,
        BusyRole,
        ActionRole,
        ActionTextRole,
        CanAlwaysRole,
        AlwaysRole,
        HintRole,
        ProblemRole,
        OfferRole,
    };

    struct Row
    {
        QString port;
        QString name;
        QString detail;
        QString icon;
        QString state;
        bool active = false;
        bool busy = false;
        QString action;
        QString actionText;
        bool canAlways = false;
        bool always = false;
        QString hint;
        QString problem;
        QString offer;

        bool operator==(const Row &other) const;
    };

    explicit UsbDesk(QObject *parent = nullptr);
    ~UsbDesk() override;

    QString uuid() const { return m_Uuid; }
    void setUuid(const QString &uuid);
    QString pcName() const;
    bool looked() const { return m_Looked; }
    int count() const { return int(m_Rows.size()); }
    int others() const { return m_Others; }
    bool showOthers() const { return m_ShowOthers; }
    void setShowOthers(bool show);
    bool needsAccess() const { return m_NeedsAccess; }
    bool blocked() const { return m_Trouble != UsbTrouble::None && !m_AnyHere; }
    QString stateTitle() const;
    QString stateText() const;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void use(const QString &port);
    Q_INVOKABLE void giveBack(const QString &port, bool force);
    Q_INVOKABLE void setAlways(const QString &port, bool on);
    Q_INVOKABLE void allow(const QString &port);
    Q_INVOKABLE void retry();

    static Row describe(const UsbShares::Device &device, const QString &uuid, const QString &pc, const QString &otherPc, bool always);

signals:
    void uuidChanged();
    void changed();

private:
    void refresh();
    void arrange(const QVector<Row> &rows);

    QString m_Uuid;
    QVector<Row> m_Rows;
    QHash<QString, UsbFound> m_Found;
    int m_Others = 0;
    bool m_Looked = false;
    bool m_ShowOthers = false;
    bool m_NeedsAccess = false;
    bool m_AnyHere = false;
    UsbTrouble m_Trouble = UsbTrouble::None;
};
