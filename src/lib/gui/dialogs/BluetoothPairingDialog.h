// SPDX-License-Identifier: GPL-2.0-only

#pragma once

#include <QDialog>
#include <QProcess>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

class BluetoothPairingDialog : public QDialog
{
  Q_OBJECT

public:
  explicit BluetoothPairingDialog(QWidget *parent);
  ~BluetoothPairingDialog() override;
  void setServerPort(int port);
  void stopListening();

private:
  enum class Operation
  {
    Idle,
    Scan,
    Pair
  };

  void scan();
  void pair();
  void finishOperation(int exitCode, QProcess::ExitStatus exitStatus);
  void toggleListening();
  void updateControls();

  QComboBox *m_hosts;
  QLineEdit *m_pin;
  QLabel *m_status;
  QPushButton *m_scan;
  QPushButton *m_pair;
  QPushButton *m_listen;
  QProcess m_operation;
  QProcess m_bridge;
  Operation m_pending = Operation::Idle;
  QString m_pairingAddress;
  QString m_listeningName;
  QByteArray m_bridgeOutput;
  int m_serverPort = 24800;
};
