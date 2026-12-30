#include "filebridge.h"

#include "filelinks.h"

#include "backend/computermanager.h"
#include "backend/identitymanager.h"

#include <QReadLocker>

static PcLink linkTo(NvComputer *computer)
{
    PcLink link;
    QReadLocker locker(&computer->lock);
    link.uuid = computer->uuid;
    link.name = computer->name;
    link.host = computer->activeAddress.address();
    link.port = computer->activeHttpsPort;
    link.certificate = computer->serverCert;
    link.online = computer->state == NvComputer::CS_ONLINE && computer->pairState == NvComputer::PS_PAIRED;
    return link;
}

void FileBridge::watch(ComputerManager *manager)
{
    FileLinks *links = FileLinks::get();
    links->setIdentity(IdentityManager::get()->getSslConfig());
    const QVector<NvComputer *> computers = manager->getComputers();
    for (NvComputer *computer : computers) {
        links->put(linkTo(computer));
    }
    QObject::connect(manager, &ComputerManager::computerStateChanged, links, [links](NvComputer *computer) {
        links->put(linkTo(computer));
    }, Qt::DirectConnection);
}
