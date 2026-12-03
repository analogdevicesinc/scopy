/*
 * Copyright (c) 2024 Analog Devices Inc.
 *
 * This file is part of Scopy
 * (see https://www.github.com/analogdevicesinc/scopy).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 *
 */

#include "emuwidget.h"

#include "common/scopyconfig.h"
#include "scopy-core_config.h"
#include "pluginbase/preferences.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLoggingCategory>
#include <stylehelper.h>

#include <QJsonObject>
#include <QJsonArray>
#include <style.h>
#include <menusectionwidget.h>
#include <pkg-manager/pkgmanager.h>
#include <emuutils.h>

#define PORT_DEFAULT 30431
#define PORT_MIN 30431
#define PORT_MAX 30439

#define EMU_STARTUP_CHECK_MS 500

#define IIO_EMU "iio-emu"
#define IIOD_EMU "iiod-emu"

Q_LOGGING_CATEGORY(CAT_EMU_ADD_PAGE, "EmuAddPage")
using namespace scopy;

EmuWidget::EmuWidget(QWidget *parent)
	: QWidget(parent)
	, m_enableDemo(false)
	, m_emuProcess(nullptr)
	, m_workingDir("")
	, m_enDemoBtn(nullptr)
{
	QGridLayout *layout = new QGridLayout(this);
	layout->setSpacing(10);
	setLayout(layout);

	m_availableOptions = EmuUtils::availableDevices();

	QWidget *container = new QWidget(this);
	container->setLayout(new QGridLayout(container));
	Style::setStyle(container, style::properties::widget::border_interactive);

	MenuSectionCollapseWidget *configSection = new MenuSectionCollapseWidget(
		"CONFIGURATION", MenuCollapseSection::MHCW_NONE, MenuCollapseSection::MHW_BASEWIDGET, container);
	configSection->menuSection()->layout()->setContentsMargins(0, 0, 0, 0);

	QWidget *emuWidget = new QWidget(configSection);
	QGridLayout *emuWidgetLay = new QGridLayout(emuWidget);
	emuWidgetLay->setContentsMargins(0, 0, 0, 0);
	emuWidgetLay->setSpacing(10);

	QLabel *demoLabel = new QLabel("Device", emuWidget);
	QWidget *demoOptWidget = createDemoOptWidget(emuWidget);
	emuWidgetLay->addWidget(demoLabel, 0, 0);
	emuWidgetLay->addWidget(demoOptWidget, 0, 1);
	connect(this, &EmuWidget::demoEnabled, demoLabel, &QWidget::setDisabled);
	connect(this, &EmuWidget::demoEnabled, demoOptWidget, &QWidget::setDisabled);

	QLabel *xmlLabel = new QLabel("XML", emuWidget);
	m_xmlFileBrowser = new FileBrowserWidget(FileBrowserWidget::OPEN_FILE, emuWidget);
	m_xmlFileBrowser->setFilter("All (*);;XML Files (*.xml);;Text Files (*.txt);;BIN Files (*.bin)");
	QLineEdit *xmlEdit = m_xmlFileBrowser->lineEdit();
	xmlEdit->setPlaceholderText("Load an emu XML file");

	emuWidgetLay->addWidget(xmlLabel, 1, 0);
	emuWidgetLay->addWidget(m_xmlFileBrowser, 1, 1);
	connect(this, &EmuWidget::demoEnabled, xmlLabel, &QWidget::setDisabled);
	connect(this, &EmuWidget::demoEnabled, m_xmlFileBrowser, &QWidget::setDisabled);
	connect(xmlEdit, &QLineEdit::returnPressed, this, [this]() { m_enDemoBtn->setFocus(); });
	connect(m_xmlFileBrowser->btn(), &QPushButton::pressed, this, [this]() { m_enDemoBtn->setFocus(); });

	m_rxTxLabel = new QLabel("Rx/Tx", emuWidget);
	m_rxTxFileBrowser = new FileBrowserWidget(FileBrowserWidget::OPEN_FILE, emuWidget);
	m_rxTxFileBrowser->setFilter("All (*);;XML Files (*.xml);;Text Files (*.txt);;BIN Files (*.bin)");
	QLineEdit *rxTxEdit = m_rxTxFileBrowser->lineEdit();
	rxTxEdit->setPlaceholderText("iio:device0@/absolutePathTo/data.bin");

	emuWidgetLay->addWidget(m_rxTxLabel, 2, 0);
	emuWidgetLay->addWidget(m_rxTxFileBrowser, 2, 1);
	connect(this, &EmuWidget::demoEnabled, m_rxTxLabel, &QWidget::setDisabled);
	connect(this, &EmuWidget::demoEnabled, m_rxTxFileBrowser, &QWidget::setDisabled);
	connect(rxTxEdit, &QLineEdit::returnPressed, this, [this]() { m_enDemoBtn->setFocus(); });
	connect(m_rxTxFileBrowser->btn(), &QPushButton::pressed, this, [this]() { m_enDemoBtn->setFocus(); });

	QLabel *portLabel = new QLabel("Port", emuWidget);
	QWidget *portWidget = createPortWidget(emuWidget);
	emuWidgetLay->addWidget(portLabel, 3, 0);
	emuWidgetLay->addWidget(portWidget, 3, 1);
	connect(this, &EmuWidget::demoEnabled, portLabel, &QWidget::setDisabled);

	QLabel *uriLabel = new QLabel("URI", emuWidget);
	QWidget *uriWidget = createUriWidget(emuWidget);
	emuWidgetLay->addWidget(uriLabel, 4, 0);
	emuWidgetLay->addWidget(uriWidget, 4, 1);
	connect(this, &EmuWidget::demoEnabled, uriLabel, &QWidget::setDisabled);

	m_uriMsgLabel = new QLabel(emuWidget);
	m_uriMsgLabel->setVisible(false);
	emuWidgetLay->addWidget(m_uriMsgLabel, 5, 1);

	configSection->add(emuWidget);
	container->layout()->addWidget(configSection);

	layout->addWidget(container, 0, 0);
	layout->addItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Fixed), 0, 1);
	layout->addItem(new QSpacerItem(0, 0, QSizePolicy::Fixed, QSizePolicy::Expanding), 1, 0);

	enGenericOptWidget(m_demoOptCb->currentText());
	connect(m_demoOptCb, &QComboBox::currentTextChanged, this,
		[this](QString option) { enGenericOptWidget(option); });
	connect(m_enDemoBtn, &QPushButton::clicked, this, &EmuWidget::onEnableDemoClicked);

#if QT_CONFIG(process)
	m_emuProcess = new QProcess(this);
	connect(m_emuProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
		[this](int exitCode, QProcess::ExitStatus) {
			if(!m_enableDemo) {
				return;
			}
			QString err = QString(m_emuProcess->readAllStandardError()).trimmed();
			qWarning(CAT_EMU_ADD_PAGE) << "Emulator exited with code" << exitCode << err;
			setStatusMessage("Emulator stopped: " + (err.isEmpty() ? QString::number(exitCode) : err));
			stopEnableBtn("Enable");
			setEnableDemo(false);
		});
#endif
	init();
}

EmuWidget::~EmuWidget()
{
	if(m_emuProcess) {
		killEmuProcess();
	}
	EmuUtils::cleanup();
}

void EmuWidget::init()
{
	Preferences::init("iio_emu_dir_path", "");
	m_emuPath = findEmuPath();
	if(m_emuPath.isEmpty()) {
		setStatusMessage(QString("Can't find %1 in the system!").arg(m_isIiodEmu ? IIOD_EMU : IIO_EMU));
	} else {
		setStatusMessage("");
	}
	this->setEnabled(!m_emuPath.isEmpty());
	// iiod-emu has no Rx/Tx argument
	m_rxTxLabel->setVisible(!m_isIiodEmu);
	m_rxTxFileBrowser->setVisible(!m_isIiodEmu);
}

void EmuWidget::enGenericOptWidget(QString crtOpt)
{
	// when a new option is selected clear all fields
	m_portEdit->setText("");
	QLineEdit *xmlEdit = m_xmlFileBrowser->lineEdit();
	xmlEdit->setText("");
	QLineEdit *rxTxEdit = m_rxTxFileBrowser->lineEdit();
	rxTxEdit->setText("");
	m_uriEdit->setText("");

	bool isNotAdalm2000 = !crtOpt.contains("adalm2000");

	m_xmlFileBrowser->setEnabled(isNotAdalm2000);
	m_rxTxFileBrowser->setEnabled(isNotAdalm2000);
	m_enDemoBtn->setFocus();

	configureOption(crtOpt);
}

void EmuWidget::setStatusMessage(QString msg)
{
	m_uriMsgLabel->setHidden(msg.isEmpty());
	m_uriMsgLabel->clear();
	m_uriMsgLabel->setText(msg);
}

void EmuWidget::onEnableDemoClicked()
{
	m_enDemoBtn->startAnimation();
	if(!m_enableDemo) {
		setStatusMessage("");
		if(m_isIiodEmu && m_emuType == "adalm2000") {
			setStatusMessage("adalm2000 is not supported by iiod-emu!");
			stopEnableBtn("Enable");
			return;
		}
		QStringList arg = m_isIiodEmu ? createIiodEmuArgList() : createArgList();
		if(arg.isEmpty()) {
			stopEnableBtn("Enable");
			return;
		}
		bool started = startIioEmuProcess(m_emuPath, arg);
		if(!started) {
			stopEnableBtn("Enable");
			return;
		}
#if QT_CONFIG(process)
		// The emulator exits right away on startup errors (e.g. port already in use).
		if(m_emuProcess->waitForFinished(EMU_STARTUP_CHECK_MS)) {
			QString err = QString(m_emuProcess->readAllStandardError()).trimmed();
			qWarning(CAT_EMU_ADD_PAGE) << "Emulator failed to start" << m_emuProcess->exitCode() << err;
			setStatusMessage("Emulator stopped: " +
					 (err.isEmpty() ? QString::number(m_emuProcess->exitCode()) : err));
			stopEnableBtn("Enable");
			return;
		}
#endif
		stopEnableBtn("Disable");

		if(m_uriEdit->text().isEmpty()) {
			m_uriEdit->setText("ip:127.0.0.1");
		}

		setEnableDemo(!m_enableDemo);
		QString uri = m_uriEdit->text();
		QString port = m_portEdit->text();
		if(!port.isEmpty()) {
			uri += ":";
			uri += port;
		}
		Q_EMIT emuDeviceAvailable(uri);
	} else {
		killEmuProcess();
	}
}

QStringList EmuWidget::createArgList()
{
	QString option = m_demoOptCb->currentText();
	QStringList arguments;
	arguments.append(m_emuType);

	if(option.compare("adalm2000") != 0) {
		QLineEdit *rxTxEdit = m_rxTxFileBrowser->lineEdit();
		QLineEdit *xmlEdit = m_xmlFileBrowser->lineEdit();
		auto xmlFullPath = xmlEdit->text();
		QFileInfo f(xmlFullPath);
		m_workingDir = f.absoluteDir().path();

		arguments.append(f.fileName());
		arguments.append(rxTxEdit->text());
	} else {
		m_workingDir = "";
	}
	QString port = m_portEdit->text();
	if(!port.isEmpty()) {
		arguments.append("-p " + port);
	}

	return arguments;
}

QString EmuWidget::findEmuPath()
{
	QString emuPath;
#if SCOPY_LIBIIO_VERSION == 1
	// iiod-emu speaks only the binary iiod protocol, so it is usable only by libiio v1 clients.
	emuPath = findEmuPath(IIOD_EMU);
	if(!emuPath.isEmpty()) {
		m_isIiodEmu = true;
		return emuPath;
	}
#endif
	m_isIiodEmu = false;
	return findEmuPath(IIO_EMU);
}

QString EmuWidget::findEmuPath(const QString &emuName)
{
	// The path from the preferences has the highest priority. The path must be added manually.
	QString emuPath = buildEmuPath(Preferences::get("iio_emu_dir_path").toString(), emuName);
	if(!emuPath.isEmpty() && QFile::exists(emuPath)) {
		qInfo(CAT_EMU_ADD_PAGE) << emuName << "path from preferences:" << emuPath;
		return emuPath;
	}
	// Search the emulator next to scopy executable.
	emuPath = buildEmuPath(scopy::config::executableFolderPath(), emuName);
	if(!emuPath.isEmpty() && QFile::exists(emuPath)) {
		qInfo(CAT_EMU_ADD_PAGE) << emuName << "path:" << emuPath;
		return emuPath;
	}
	// Search the emulator in system.
	emuPath = emuName;
#if QT_CONFIG(process)
	if(startIioEmuProcess(emuPath)) {
		qInfo(CAT_EMU_ADD_PAGE) << emuName << "from system!";
		m_emuProcess->waitForFinished(1000);
		return emuPath;
	}
#endif

	return "";
}

QString EmuWidget::buildEmuPath(QString dirPath, QString emuName)
{
	QString emuPath = "";
	if(!dirPath.isEmpty()) {
		emuPath = dirPath + QDir::separator() + emuName;
#ifdef WIN32
		emuPath += ".exe";
#endif
	}
	return emuPath;
}

QStringList EmuWidget::createIiodEmuArgList()
{
	// iiod-emu [-p <port>] emu:<device.xml>
	// Rx/Tx data is read from <xml_dir>/<device_name>_buf<idx>.bin.
	QStringList arguments;
	QString xmlPath = m_xmlFileBrowser->lineEdit()->text();
	if(xmlPath.isEmpty() || !QFile::exists(xmlPath)) {
		setStatusMessage("Invalid XML file!");
		return {};
	}

	QFileInfo f(xmlPath);
	m_workingDir = f.absoluteDir().path();

	QString port = m_portEdit->text();
	if(!port.isEmpty()) {
		arguments << "-p" << port;
	}
	arguments.append("emu:" + f.absoluteFilePath());

	return arguments;
}

void EmuWidget::stopEnableBtn(QString btnText)
{
	m_enDemoBtn->stopAnimation();
	m_enDemoBtn->setText(btnText);
}

bool EmuWidget::startIioEmuProcess(QString processPath, QStringList arg)
{
#if !QT_CONFIG(process)
	Q_UNUSED(processPath)
	Q_UNUSED(arg)
	setStatusMessage("The emulator isn't available in the web version yet.");
	return false;
#else
	m_emuProcess->setProgram(processPath);
	m_emuProcess->setWorkingDirectory(m_workingDir);
	m_emuProcess->setArguments(arg);
	m_emuProcess->start();

	auto started = m_emuProcess->waitForStarted();
	if(!started) {
		setStatusMessage("Server failed to start!");
		qDebug(CAT_EMU_ADD_PAGE) << "Process failed to start";
	} else {
		qDebug(CAT_EMU_ADD_PAGE) << "Process " << m_emuPath << "started";
	}
	return started;
#endif
}

void EmuWidget::killEmuProcess()
{
#if QT_CONFIG(process)
	m_emuProcess->kill();
#endif
	stopEnableBtn("Enable");
	setEnableDemo(false);
}

void EmuWidget::configureOption(QString option)
{
	QJsonArray valuesList = EmuUtils::emuOptions();
	for(auto jsonArrayItem : valuesList) {
		QJsonObject jsonObject = jsonArrayItem.toObject();
		QString device = jsonObject.value(QString("device")).toString();
		if(device != option) {
			continue;
		}
		QString currentPath = jsonObject["path"].toString();
		qDebug(CAT_EMU_ADD_PAGE) << "Emu xmls path: " << currentPath;

		if(jsonObject.contains("xml_path")) {
			QString xmlPath = jsonObject.value(QString("xml_path")).toString();
			QLineEdit *xmlEdit = m_xmlFileBrowser->lineEdit();
			xmlEdit->setText(currentPath + QDir::separator() + xmlPath);
		}

		if(jsonObject.contains("rx_tx_device")) {
			QLineEdit *rxTxEdit = m_rxTxFileBrowser->lineEdit();
			QString rxTxDevice = jsonObject.value(QString("rx_tx_device")).toString();
			rxTxDevice += "@";
			rxTxDevice += currentPath;
			rxTxDevice += QDir::separator();
			rxTxDevice += jsonObject.value(QString("rx_tx_bin_path")).toString();
			rxTxEdit->setText(rxTxDevice);
		}

		if(jsonObject.contains("port")) {
			QString port = jsonObject.value(QString("port")).toString();
			m_portEdit->setText(port);
		}

		if(jsonObject.contains("uri")) {
			QString uri = jsonObject.value(QString("uri")).toString();
			m_uriEdit->setText(uri);
		}

		if(jsonObject.contains("emu-type")) {
			m_emuType = jsonObject.value(QString("emu-type")).toString();
		} else {
			m_emuType = "generic";
		}
		break;
	}
}

void EmuWidget::setEnableDemo(bool en)
{
	m_enableDemo = en;
	Q_EMIT demoEnabled(en);
}

QWidget *EmuWidget::createDemoOptWidget(QWidget *parent)
{
	QWidget *w = new QWidget(parent);
	QHBoxLayout *layout = new QHBoxLayout(w);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(10);
	w->setLayout(layout);

	m_demoOptCb = new QComboBox(w);
	for(const QString &opt : std::as_const(m_availableOptions)) {
		m_demoOptCb->addItem(opt);
	}
	layout->addWidget(m_demoOptCb);
	return w;
}

QWidget *EmuWidget::createPortWidget(QWidget *parent)
{
	QWidget *w = new QWidget(parent);
	QHBoxLayout *layout = new QHBoxLayout(w);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(10);
	w->setLayout(layout);

	m_portEdit = new QLineEdit(w);
	m_portEdit->setPlaceholderText(QString::number(PORT_DEFAULT));
	connect(this, &EmuWidget::demoEnabled, m_portEdit, &QWidget::setDisabled);
	connect(m_portEdit, &QLineEdit::editingFinished, this, [this]() {
		bool ok;
		bool resetDefault = false;
		QString port = m_portEdit->text();
		int portValue = port.toInt(&ok);
		if(ok) {
			if((portValue < PORT_MIN) || (portValue > PORT_MAX)) {
				resetDefault = true;
			}
		} else {
			resetDefault = true;
		}
		if(resetDefault) {
			m_portEdit->setText(QString::number(PORT_DEFAULT));
		}
		m_enDemoBtn->setFocus();
	});

	layout->addWidget(m_portEdit);
	return w;
}

QWidget *EmuWidget::createUriWidget(QWidget *parent)
{
	QWidget *w = new QWidget(parent);
	QHBoxLayout *layout = new QHBoxLayout(w);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(10);
	w->setLayout(layout);

	m_uriEdit = new QLineEdit(w);
	m_uriEdit->setPlaceholderText("ip:127.0.0.1");
	connect(this, &EmuWidget::demoEnabled, m_uriEdit, &QWidget::setDisabled);

	initEnBtn(w);

	layout->addWidget(m_uriEdit);
	layout->addWidget(m_enDemoBtn);
	return w;
}

void EmuWidget::initEnBtn(QWidget *parent)
{
	m_enDemoBtn = new AnimationPushButton(parent);
	m_enDemoBtn->setText("Enable");
	StyleHelper::BasicButton(m_enDemoBtn);
	m_enDemoBtn->setFixedWidth(Style::getDimension(json::global::unit_6));
	QMovie *loadingIcon(new QMovie(this));
	loadingIcon->setFileName(":/gui/loading.gif");
	m_enDemoBtn->setAnimation(loadingIcon);
	m_enDemoBtn->setAutoDefault(true);
}

void EmuWidget::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	m_enDemoBtn->setFocus();
}

#include "moc_emuwidget.cpp"
