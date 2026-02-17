#include "SmartHomeMqttClient.h"

#include <QMqttClient>

SmartHomeMqttClient::SmartHomeMqttClient(QObject *parent)
    : QObject{parent}, client(new QMqttClient(this)) {
  client->setHostname("orangepipc.local");
  client->setPort(1883);
  client->setClientId("KSqlDatabase");

  connect(client, &QMqttClient::messageReceived, this,
          &SmartHomeMqttClient::onMessageReceived);
  connect(client, &QMqttClient::connected, [&]() {
    qDebug() << "Connected to MQTT broker.";
    client->subscribe(QStringLiteral("/#"));
  });

  client->connectToHost();
  qDebug() << "Connecting to MQTT broker.";
}

void SmartHomeMqttClient::onMessageReceived(const QByteArray &message,
                                            const QMqttTopicName &topic) {
  qDebug() << topic.name() << Qt::endl;
  qDebug() << message << Qt::endl;
}