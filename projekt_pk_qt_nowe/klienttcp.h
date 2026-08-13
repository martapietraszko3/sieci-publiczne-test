#ifndef KLIENTTCP_H
#define KLIENTTCP_H

#include <QObject>
#include <QTcpSocket>
#include <QJsonObject>
#include <QJsonDocument>
#include "config.h"
#include <QTimer>
class KlientTCP : public QObject
{
    Q_OBJECT
public:
    explicit KlientTCP(QObject *parent = nullptr);
    void connectToServer(const QString& ip, quint16 port);
    void disconnectFromServer();
    void sendConfig(const QJsonObject& configJson);
    bool isConnected() const;
    //wysylanie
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
    QTcpSocket* getServerSocket() const {return socket;};



signals:
    void connectedToServer(QString ip);
    void disconnectedFromServer();
    void configReceived(QJsonObject config);
    void arxConfigReceived(ARXConfig config);
    void pidConfigReceived(PIDConfig config);
    void simFrameReceived(SIMFrame config);
    void connectionError(QString errorMsg);

private slots:
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onConnectionTimeout();

private:
    QTcpSocket *socket;
    QTimer *connectionTimer;
};

#endif // KLIENTTCP_H
