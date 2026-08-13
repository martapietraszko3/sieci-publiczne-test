#include "klienttcp.h"
#include <QHostAddress>

KlientTCP::KlientTCP(QObject *parent) : QObject(parent), socket(new QTcpSocket(this)) {
    connectionTimer = new QTimer(this);
    connectionTimer->setSingleShot(true);
    connect(connectionTimer, &QTimer::timeout, this, &KlientTCP::onConnectionTimeout);

    connect(socket, &QTcpSocket::connected, this, &KlientTCP::onConnected);
    connect(socket, &QTcpSocket::disconnected, this, &KlientTCP::onDisconnected);
    connect(socket, &QTcpSocket::readyRead, this, &KlientTCP::onReadyRead);
    connect(socket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError socketError){
        emit connectionError(socket->errorString());
    });
}

void KlientTCP::connectToServer(const QString& ip, quint16 port) {
    socket->connectToHost(ip, port);
    connectionTimer->start(5000);

}

void KlientTCP::disconnectFromServer() {
    socket->disconnectFromHost();
}

void KlientTCP::sendConfig(const QJsonObject& configJson) {
    if(socket->state() == QAbstractSocket::ConnectedState) {
        QJsonDocument doc(configJson);
        // Znak nowej linii jako granica dla readLine() po stronie serwera
        socket->write(doc.toJson(QJsonDocument::Compact) + '\n');
    }
}

void KlientTCP::onConnected() {
    QString ipStr = socket->peerAddress().toString();
    ipStr.remove("::ffff:");
    emit connectedToServer(ipStr);

    connectionTimer->stop();
}

void KlientTCP::onConnectionTimeout() {
    socket->abort();
    emit connectionError("Przekroczono czas oczekiwania (5s) — serwer nie odpowiada.");
}
void KlientTCP::onReadyRead() {
   /* while (socket->canReadLine()) {
        QByteArray line = socket->readLine().trimmed();
        if (line.isEmpty()) continue;
        QJsonDocument doc = QJsonDocument::fromJson(line);
        if (!doc.isNull()) {
            emit configReceived(doc.object());
            continue;
        }
    }

    QDataStream in(socket);

    while (socket->bytesAvailable() >= sizeof(quint32)) {
        in.startTransaction();

        quint32 rozmiar;
        in >> rozmiar;

        // Sprawdzamy, czy w buforze jest już cała paczka
        if (socket->bytesAvailable() < rozmiar) {
            in.rollbackTransaction();
            break;
        }

        quint16 typ;
        in >> typ;

        if (typ == ArxConfig) {
            ARXConfig config;
            in >> config;
            emit arxConfigReceived(config);
        }
        else if (typ == PidConfig) {
            PIDConfig config;
            in >> config;
            emit pidConfigReceived(config);
        }
        else if(typ == SimFrame) {
            SIMFrame config;
            in >> config;
            emit simFrameReceived(config); // Uwaga: zmieniłem z 'Receiver' na 'Received' dla poprawności nazewnictwa sygnałów
        }

        in.commitTransaction();
    }*/
    while (socket->bytesAvailable() > 0) {

        // Podejrzyj pierwszy bajt żeby zdecydować o typie danych
        char firstByte = 0;
        socket->peek(&firstByte, 1);

        if (firstByte == '{') {
            // JSON — czekamy na pełną linię
            if (!socket->canReadLine()) break;
            QByteArray line = socket->readLine().trimmed();
            QJsonDocument doc = QJsonDocument::fromJson(line);
            if (!doc.isNull()) emit configReceived(doc.object());

        } else {
            // Binarny pakiet
            if (socket->bytesAvailable() < (int)sizeof(quint32)) break;

            QDataStream in(socket);
            in.startTransaction();

            quint32 rozmiar;
            in >> rozmiar;

            if (socket->bytesAvailable() < (int)rozmiar) {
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
            } else if (typ == ArxConfig) {
                ARXConfig config;
                in >> config;
                in.commitTransaction();
                emit arxConfigReceived(config);
            } else if (typ == PidConfig) {
                PIDConfig config;
                in >> config;
                in.commitTransaction();
                emit pidConfigReceived(config);
            } else {
                in.rollbackTransaction();
                break;
            }
        }
    }
}

void KlientTCP::onDisconnected() {
    emit disconnectedFromServer();
}

bool KlientTCP::isConnected() const {
    return socket->state() == QAbstractSocket::ConnectedState;
}
