// SPDX-License-Identifier: GPL-2.0-only

#include "BluetoothPairingDialog.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

namespace {

constexpr auto bondedRole = Qt::UserRole + 1;
const QRegularExpression addressPattern(QStringLiteral("^(?:[0-9A-F]{2}:){5}[0-9A-F]{2}$"));
const QRegularExpression pinPattern(QStringLiteral("^[0-9]{16}$"));

QString helperPath()
{
  return QCoreApplication::applicationDirPath() + QStringLiteral("/deskflow-rfcomm.exe");
}

} // namespace

BluetoothPairingDialog::BluetoothPairingDialog(QWidget *parent)
    : QDialog(parent),
      m_hosts(new QComboBox(this)),
      m_pin(new QLineEdit(this)),
      m_status(new QLabel(this)),
      m_scan(new QPushButton(tr("Find clients"), this)),
      m_pair(new QPushButton(tr("Pair"), this)),
      m_listen(new QPushButton(this))
{
  setWindowTitle(tr("Bluetooth clients"));
  setMinimumWidth(420);

  auto *instructions =
      new QLabel(tr("In the Waynergy panel, start Bluetooth pairing and copy the one-time PIN."), this);
  instructions->setWordWrap(true);
  auto *form = new QFormLayout;
  form->addRow(tr("Client"), m_hosts);
  form->addRow(tr("Pairing PIN"), m_pin);
  m_pin->setEchoMode(QLineEdit::Password);
  m_pin->setMaxLength(16);
  m_pin->setValidator(new QRegularExpressionValidator(pinPattern, m_pin));

  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  buttons->addButton(m_scan, QDialogButtonBox::ActionRole);
  buttons->addButton(m_pair, QDialogButtonBox::ActionRole);
  buttons->addButton(m_listen, QDialogButtonBox::ActionRole);

  auto *layout = new QVBoxLayout(this);
  layout->addWidget(instructions);
  layout->addLayout(form);
  m_status->setTextFormat(Qt::PlainText);
  m_status->setWordWrap(true);
  m_status->setText(tr("Find a client to pair or select a previously paired client."));
  layout->addWidget(m_status);
  layout->addWidget(buttons);

  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(m_scan, &QPushButton::clicked, this, &BluetoothPairingDialog::scan);
  connect(m_pair, &QPushButton::clicked, this, &BluetoothPairingDialog::pair);
  connect(m_listen, &QPushButton::clicked, this, &BluetoothPairingDialog::toggleListening);
  connect(m_hosts, &QComboBox::currentIndexChanged, this, &BluetoothPairingDialog::updateControls);
  connect(m_pin, &QLineEdit::textChanged, this, &BluetoothPairingDialog::updateControls);
  connect(&m_operation, &QProcess::finished, this, &BluetoothPairingDialog::finishOperation);
  connect(&m_operation, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart)
      finishOperation(-1, QProcess::CrashExit);
  });
  connect(&m_operation, &QProcess::started, this, [this] {
    if (m_pending == Operation::Pair) {
      m_operation.write(m_pin->text().toLatin1() + '\n');
      m_pin->clear();
      m_operation.closeWriteChannel();
    }
  });

  connect(&m_bridge, &QProcess::readyReadStandardOutput, this, [this] {
    m_bridgeOutput += m_bridge.readAllStandardOutput();
    for (auto newline = m_bridgeOutput.indexOf('\n'); newline >= 0; newline = m_bridgeOutput.indexOf('\n')) {
      const auto line = m_bridgeOutput.first(newline);
      m_bridgeOutput.remove(0, newline + 1);
      if (line.startsWith("RFCOMM ready") || line.startsWith("Session ended"))
        m_status->setText(tr("Waiting for %1").arg(m_listeningName));
      else if (line.startsWith("Accepted permitted RFCOMM peer"))
        m_status->setText(tr("Bluetooth connected to %1").arg(m_listeningName));
    }
  });
  connect(&m_bridge, &QProcess::readyReadStandardError, this, [this] {
    m_bridge.readAllStandardError();
    m_status->setText(tr("Bluetooth connection unavailable. Check that Deskflow is running in server mode."));
  });
  connect(&m_bridge, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exitStatus) {
    m_status->setText(
        code == 0 && exitStatus == QProcess::NormalExit ? tr("Bluetooth listener stopped.")
                                                        : tr("The Bluetooth listener could not run.")
    );
  });
  connect(&m_bridge, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart)
      m_status->setText(tr("The Deskflow RFCOMM helper could not start."));
  });
  connect(&m_bridge, &QProcess::stateChanged, this, &BluetoothPairingDialog::updateControls);

  updateControls();
}

BluetoothPairingDialog::~BluetoothPairingDialog()
{
  stopListening();
  if (m_bridge.state() != QProcess::NotRunning && !m_bridge.waitForFinished(1500)) {
    m_bridge.kill();
    m_bridge.waitForFinished();
  }
}

void BluetoothPairingDialog::setServerPort(int port)
{
  if (port != m_serverPort)
    stopListening();
  m_serverPort = port;
}

void BluetoothPairingDialog::stopListening()
{
  if (m_bridge.state() != QProcess::NotRunning) {
    m_bridge.write("stop\n");
    m_bridge.closeWriteChannel();
  }
}

void BluetoothPairingDialog::scan()
{
  m_pending = Operation::Scan;
  m_status->setText(tr("Finding Bluetooth clients…"));
  updateControls();
  m_operation.start(helperPath(), {QStringLiteral("--scan")});
}

void BluetoothPairingDialog::pair()
{
  m_pending = Operation::Pair;
  m_pairingAddress = m_hosts->currentData().toString();
  m_status->setText(tr("Pairing with %1…").arg(m_hosts->currentText()));
  updateControls();
  m_operation.start(helperPath(), {QStringLiteral("--pair"), m_pairingAddress});
}

void BluetoothPairingDialog::finishOperation(int exitCode, QProcess::ExitStatus exitStatus)
{
  const auto operation = m_pending;
  m_pending = Operation::Idle;
  const QByteArray output = m_operation.readAllStandardOutput();
  m_operation.readAllStandardError();
  if (exitStatus != QProcess::NormalExit || exitCode != 0) {
    m_pin->clear();
    m_status->setText(
        operation == Operation::Pair ? tr("Pairing failed. Start a new pairing session in Waynergy.")
                                     : tr("The Bluetooth client search failed.")
    );
  } else if (operation == Operation::Pair) {
    const int index = m_hosts->findData(m_pairingAddress);
    if (index >= 0)
      m_hosts->setItemData(index, true, bondedRole);
    m_status->setText(tr("Paired with %1. Start Bluetooth to accept this client.").arg(m_hosts->currentText()));
  } else {
    const auto previous = m_hosts->currentData();
    m_hosts->clear();
    QMap<QString, int> counts;
    for (const auto &line : output.split('\n')) {
      const auto fields = line.trimmed().split('\t');
      if (fields.size() < 2)
        continue;
      const auto address = QString::fromLatin1(fields[0]);
      if (!addressPattern.match(address).hasMatch() || m_hosts->findData(address) >= 0)
        continue;
      const QString name = fields.size() > 2 ? QString::fromUtf8(fields[2]).trimmed() : QString();
      const auto label = name.isEmpty() ? tr("Unnamed computer") : name;
      const int count = ++counts[label];
      m_hosts->addItem(count == 1 ? label : tr("%1 (%2)").arg(label).arg(count), address);
      m_hosts->setItemData(m_hosts->count() - 1, fields[1] == "1", bondedRole);
    }
    m_hosts->setCurrentIndex(m_hosts->findData(previous));
    m_status->setText(m_hosts->count() ? tr("Select a Bluetooth client.") : tr("No Bluetooth clients found."));
  }
  updateControls();
}

void BluetoothPairingDialog::toggleListening()
{
  if (m_bridge.state() != QProcess::NotRunning) {
    stopListening();
    return;
  }
  m_listeningName = m_hosts->currentText();
  m_bridgeOutput.clear();
  m_status->setText(tr("Starting Bluetooth for %1…").arg(m_listeningName));
  m_bridge.start(
      helperPath(), {m_hosts->currentData().toString(), QStringLiteral("--port"), QString::number(m_serverPort),
                     QStringLiteral("--control"), QStringLiteral("stdin")}
  );
}

void BluetoothPairingDialog::updateControls()
{
  const bool idle = m_pending == Operation::Idle;
  const bool listening = m_bridge.state() != QProcess::NotRunning;
  const bool selected = m_hosts->currentIndex() >= 0;
  const bool paired = selected && m_hosts->currentData(bondedRole).toBool();
  m_scan->setEnabled(idle && !listening);
  m_hosts->setEnabled(idle && !listening);
  m_pin->setEnabled(idle && selected && !paired && !listening);
  m_pair->setEnabled(m_pin->isEnabled() && m_pin->hasAcceptableInput());
  m_listen->setEnabled(idle && (listening || paired));
  m_listen->setText(listening ? tr("Stop Bluetooth") : tr("Start Bluetooth"));
}
