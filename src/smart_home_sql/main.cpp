#include <QCoreApplication>

#include "SmartHomeMqttClient.h"

int main(int argc, char *argv[]) {
  QCoreApplication a(argc, argv);

  SmartHomeMqttClient mqtt(&a);

  return a.exec();
}
