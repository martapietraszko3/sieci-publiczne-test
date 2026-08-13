#ifndef SERWERTCP_H
#define SERWERTCP_H

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonObject>
#include <QJsonDocument>
#include "config.h"
class SerwerTCP : public QObject
{
    Q_OBJECT
public:
    explicit SerwerTCP(QObject *parent = nullptr);
    void startServer(quint16 port);
    void stopServer();
    void sendConfig(const QJsonObject& configJson);
    bool isConnected() const;
    //wysylanie
    template <typename T>
    void wyslijKonfiguracje(QTcpSocket* socket, typ_konfiguracji typ, const T& config) {
        QByteArray block;
        QDataStream out(&block, QIODevice::WriteOnly);

        out << static_cast<quint32>(0);       // Miejsce na rozmiar
        out << static_cast<quint16>(typ);     // Typ konfiguracji
        out << config;                        // Właściwe dane

        out.device()->seek(0);                // Powrót i zapisanie rozmiaru
        out << static_cast<quint32>(block.size() - sizeof(quint32));

        socket->write(block);
        socket->flush();
    }
    QTcpSocket* getClientSocket() const { return clientSocket; }

signals:
    void clientConnected(QString ip);
    void clientDisconnected();
    void configReceived(QJsonObject config);
    void arxConfigReceived(ARXConfig config);
    void pidConfigReceived(PIDConfig config);
    void simFrameReceived(SIMFrame config);

private slots:
    void onNewConnection();
    void onReadyRead();
    void onDisconnected();

private:
    QTcpServer *server;
    QTcpSocket *clientSocket;
};

#endif // SERWERTCP_H
