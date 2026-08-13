#include "serwertcp.h"
#include <QHostAddress>

SerwerTCP::SerwerTCP(QObject *parent) : QObject(parent), server(new QTcpServer(this)), clientSocket(nullptr) {}

void SerwerTCP::startServer(quint16 port) {
    if(!server->listen(QHostAddress::Any, port)) {
        return; // Opcjonalnie: obsługa błędów
    }
    connect(server, &QTcpServer::newConnection, this, &SerwerTCP::onNewConnection);
}

void SerwerTCP::stopServer() {
    if(clientSocket) {
        clientSocket->disconnectFromHost();
    }
    server->close();
}

void SerwerTCP::sendConfig(const QJsonObject& configJson) {
    if(clientSocket && clientSocket->state() == QAbstractSocket::ConnectedState) {
        QJsonDocument doc(configJson);
        // Dodajemy znak nowej linii jako separator pakietów
        clientSocket->write(doc.toJson(QJsonDocument::Compact) + '\n');
    }
}

void SerwerTCP::onNewConnection() {
    if(clientSocket) {
        // Mamy już klienta, odrzucamy kolejne połączenia (albo podmieniamy)
        QTcpSocket* newSocket = server->nextPendingConnection();
        newSocket->disconnectFromHost();
        newSocket->deleteLater();
        return;
    }
    clientSocket = server->nextPendingConnection();
    connect(clientSocket, &QTcpSocket::readyRead, this, &SerwerTCP::onReadyRead);
    connect(clientSocket, &QTcpSocket::disconnected, this, &SerwerTCP::onDisconnected);

    QString ipStr = clientSocket->peerAddress().toString();
    ipStr.remove("::ffff:");
    emit clientConnected(ipStr);
}

void SerwerTCP::onReadyRead() {
    while (clientSocket->bytesAvailable() > 0) {

        // Podejrzyj pierwszy bajt żeby zdecydować o typie danych
        char firstByte = 0;
        clientSocket->peek(&firstByte, 1);

        if (firstByte == '{') {
            // JSON — czekamy na pełną linię
            if (!clientSocket->canReadLine()) break;
            QByteArray line = clientSocket->readLine().trimmed();
            QJsonDocument doc = QJsonDocument::fromJson(line);
            if (!doc.isNull()) emit configReceived(doc.object());

        } else {
            // Binarny pakiet
            if (clientSocket->bytesAvailable() < (int)sizeof(quint32)) break;

            QDataStream in(clientSocket);
            in.startTransaction();

            quint32 rozmiar;
            in >> rozmiar;

            if (clientSocket->bytesAvailable() < (int)rozmiar) {
                in.rollbackTransaction();
                break;
            }

            quint16 typ;
            in >> typ;

            if (typ == SimFrame) {
                SIMFrame frame;
                in >> frame;
                in.commitTransaction();
                emit simFrameReceived(frame);
            } else {
                in.rollbackTransaction();
                break;
            }
        }
    }

}

void SerwerTCP::onDisconnected() {
    clientSocket->deleteLater();
    clientSocket = nullptr;
    emit clientDisconnected();
}

bool SerwerTCP::isConnected() const {
    return clientSocket && clientSocket->state() == QAbstractSocket::ConnectedState;
}

