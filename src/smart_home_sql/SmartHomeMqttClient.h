#pragma once

#include <QObject>

class QMqttClient;

#include <QMqttTopicName>

class SmartHomeMqttClient : public QObject {
  Q_OBJECT

public:
  explicit SmartHomeMqttClient(QObject *parent = nullptr);

private slots:
  void onMessageReceived(const QByteArray &, const QMqttTopicName &);

private:
  QMqttClient *client = nullptr;
};
