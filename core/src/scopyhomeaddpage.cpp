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

#include "scopyhomeaddpage.h"
#include "devicefactory.h"
#include "deviceloader.h"

#include <QFuture>
#include <QLoggingCategory>
#include <QtConcurrent>
#include <menusectionwidget.h>
#include <style.h>

#include <popupwidget.h>
#include <QApplication>

#if defined(__linux__) && !defined(__ANDROID__)
#include <unistd.h>
#endif

Q_LOGGING_CATEGORY(CAT_HOME_ADD_PAGE, "ScopyHomeAddPage")

using namespace scopy;

ScopyHomeAddPage::ScopyHomeAddPage(QWidget *parent)
	: QWidget(parent)
	, m_deviceImpl(nullptr)
{
	setProperty("device_page", true);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	m_stackedWidget = new QStackedWidget(this);
	m_tabWidget = createTabWidget(m_stackedWidget);
	m_addPage = createAddPage(m_stackedWidget);
	m_stackedWidget->addWidget(m_tabWidget);
	m_stackedWidget->addWidget(m_addPage);
	m_stackedWidget->setCurrentWidget(m_tabWidget);

	QScrollArea *scrollArea = new QScrollArea(this);
	scrollArea->setWidgetResizable(true);
	scrollArea->setWidget(m_stackedWidget);

	layout->addWidget(scrollArea);
	m_pendingUri = "";

	connect(m_addBtn, &QPushButton::clicked, this, &ScopyHomeAddPage::addBtnClicked);
	connect(m_backBtn, &QPushButton::clicked, this, &ScopyHomeAddPage::backBtnClicked);

	// verify iio device
	m_fw = new QFutureWatcher<bool>(this);
	connect(m_fw, &QFutureWatcher<bool>::finished, this, &ScopyHomeAddPage::onVerifyFinished, Qt::QueuedConnection);
	connect(this, &ScopyHomeAddPage::verifyFinished, this, [this](bool result) {
		if(m_verifySource == m_backendsTabWidget) {
			m_backendsTabWidget->onVerifyFinished(result);
		} else {
			m_iioTabWidget->onVerifyFinished(result);
		}
	});
	connect(m_iioTabWidget, &IioTabWidget::startVerify, this,
		[this](QString uri, QString cat) { futureVerify(m_iioTabWidget, uri, cat); });
	connect(m_backendsTabWidget, &BackendsTabWidget::startVerify, this,
		[this](QString uri, QString cat) { futureVerify(m_backendsTabWidget, uri, cat); });

	connect(m_emuWidget, &EmuWidget::emuDeviceAvailable, this, &ScopyHomeAddPage::onEmuDeviceAvailable);

	connect(m_stackedWidget, &QStackedWidget::currentChanged, this, [this]() {
		if(m_stackedWidget->currentWidget() == m_addPage) {
			m_addBtn->setFocus();
		}
	});
}

ScopyHomeAddPage::~ScopyHomeAddPage()
{
	if(m_deviceImpl) {
		delete m_deviceImpl;
		m_deviceImpl = nullptr;
	}
}

void ScopyHomeAddPage::futureVerify(QWidget *source, QString uri, QString cat)
{
	m_verifySource = source;
	removePluginsCheckBoxes();
	m_deviceInfoPage->clear();
	m_deviceImpl = DeviceFactory::build(uri, cat);
	QFuture<bool> f = QtConcurrent::run(std::bind(&DeviceImpl::verify, m_deviceImpl));
	m_fw->setFuture(f);
}

void ScopyHomeAddPage::onVerifyFinished()
{
	bool result = m_fw->result();
	if(result) {
		loadDeviceInfoPage();
		initializeDevice();
	} else {
		if(m_deviceImpl) {
			delete m_deviceImpl;
			m_deviceImpl = nullptr;
		}
		Q_EMIT verifyFinished(result);
	}
#if defined(__linux__) && !defined(__ANDROID__)
	if(m_deviceImpl && m_deviceImpl->param().contains("local:") && getuid() != 0) {
		createSudoDialog();
	}
#endif
}

void ScopyHomeAddPage::loadDeviceInfoPage()
{
	QMap<QString, QString> deviceInfoMap = m_deviceImpl->readDeviceInfo();
	foreach(const QString &key, deviceInfoMap.keys()) {
		m_deviceInfoPage->update(key, deviceInfoMap[key]);
	}
}

void ScopyHomeAddPage::initializeDevice()
{
	if(m_deviceImpl) {
		DeviceLoader *dl = new DeviceLoader(m_deviceImpl, this);
		dl->init();
		connect(dl, &DeviceLoader::initialized, this, &ScopyHomeAddPage::deviceLoaderInitialized);
		connect(dl, &DeviceLoader::initialized, dl,
			&QObject::deleteLater); // don't forget to delete loader once we're done
	}
}

void ScopyHomeAddPage::deviceLoaderInitialized()
{
	QList<Plugin *> plugins = m_deviceImpl->plugins();
	for(Plugin *p : std::as_const(plugins)) {
		PluginEnableWidget *pluginDescription = new PluginEnableWidget(m_pluginBrowserSection);
		pluginDescription->setDescription(p->description());
		pluginDescription->checkBox()->setText(p->name());
		pluginDescription->checkBox()->setChecked(p->enabled());
		m_pluginBrowserSection->contentLayout()->addWidget(pluginDescription);
		m_pluginDescriptionList.push_back(pluginDescription);
		connect(pluginDescription->checkBox(), &QCheckBox::toggled, this, [p](bool en) { p->setEnabled(en); });
	}
	m_stackedWidget->setCurrentWidget(m_addPage);
	Q_EMIT verifyFinished(true);
}

void ScopyHomeAddPage::addBtnClicked()
{
	bool connection = m_deviceImpl->verify();
	if(!connection) {
		m_connLostLabel->setText("Connection with " + m_deviceImpl->param() + " has been lost!");
		return;
	}
	m_pendingUri = m_deviceImpl->param();
	m_connLostLabel->clear();
	Q_EMIT newDeviceAvailable(m_deviceImpl);
}

void ScopyHomeAddPage::deviceAddedToUi(QString id)
{
	if(!m_pendingUri.isEmpty()) {
		m_deviceImpl = nullptr;
		m_iioTabWidget->updateUri("");
		m_backendsTabWidget->updateUri("");
		m_stackedWidget->setCurrentWidget(m_tabWidget);
		Q_EMIT requestDevice(id);
		m_pendingUri = "";
	}
}

void ScopyHomeAddPage::backBtnClicked()
{
	if(m_deviceImpl) {
		delete m_deviceImpl;
		m_deviceImpl = nullptr;
	}
	m_connLostLabel->clear();
	m_stackedWidget->setCurrentWidget(m_tabWidget);
}

void ScopyHomeAddPage::onEmuDeviceAvailable(QString uri)
{
	m_tabWidget->setCurrentWidget(m_iioTabWidget);
	m_iioTabWidget->updateUri(uri);
}

void ScopyHomeAddPage::removePluginsCheckBoxes()
{
	qDeleteAll(m_pluginDescriptionList);
	m_pluginDescriptionList.clear();
}

QTabWidget *ScopyHomeAddPage::createTabWidget(QWidget *parent)
{
	QTabWidget *tabWidget = new QTabWidget(parent);
	m_iioTabWidget = new IioTabWidget(tabWidget);
	tabWidget->addTab(m_iioTabWidget, "IIO");
	m_backendsTabWidget = new BackendsTabWidget(tabWidget);
	tabWidget->addTab(m_backendsTabWidget, "Devices");
	m_emuWidget = new EmuWidget(tabWidget);
	tabWidget->addTab(m_emuWidget, "Emulator");
	tabWidget->setCurrentWidget(m_iioTabWidget);
	return tabWidget;
}

QWidget *ScopyHomeAddPage::createInfoSection(QWidget *parent)
{
	QScrollArea *infoScrollArea = new QScrollArea(parent);
	QWidget *infoSection = new QWidget(infoScrollArea);
	infoSection->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	QVBoxLayout *layInfoSection = new QVBoxLayout(infoSection);
	layInfoSection->setSpacing(10);
	layInfoSection->setContentsMargins(0, 0, 0, 0);
	infoSection->setLayout(layInfoSection);

	infoScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	infoScrollArea->setWidgetResizable(true);
	infoScrollArea->setWidget(infoSection);

	MenuCollapseSection *deviceInfoSection = new MenuCollapseSection(
		"Device info", MenuCollapseSection::MHCW_ONOFF, MenuCollapseSection::MHW_BASEWIDGET, infoSection);
	deviceInfoSection->contentLayout()->setSpacing(10);
	deviceInfoSection->contentLayout()->setContentsMargins(0, 0, 0, 0);

	m_deviceInfoPage = new InfoPage(deviceInfoSection);
	m_deviceInfoPage->setAdvancedMode(false);
	m_deviceInfoPage->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	deviceInfoSection->contentLayout()->addWidget(m_deviceInfoPage);

	m_pluginBrowserSection = new MenuCollapseSection("Compatible plugins", MenuCollapseSection::MHCW_ONOFF,
							 MenuCollapseSection::MHW_BASEWIDGET, infoSection);
	m_pluginBrowserSection->contentLayout()->setSpacing(10);
	m_pluginBrowserSection->contentLayout()->setContentsMargins(0, 0, 0, 0);

	layInfoSection->addWidget(deviceInfoSection);
	layInfoSection->addWidget(m_pluginBrowserSection);
	layInfoSection->addItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));
	return infoScrollArea;
}

QWidget *ScopyHomeAddPage::createBtnsWidget(QWidget *parent)
{
	QWidget *btnsWidget = new QWidget(parent);
	QHBoxLayout *btnsLay = new QHBoxLayout(btnsWidget);
	btnsLay->setContentsMargins(0, 0, 0, 0);
	btnsLay->setAlignment(Qt::AlignRight);

	m_backBtn = new QPushButton(btnsWidget);
	m_backBtn->setText("BACK");
	StyleHelper::BasicButton(m_backBtn);
	m_backBtn->setFixedWidth(Style::getDimension(json::global::unit_6));

	m_addBtn = new QPushButton(btnsWidget);
	m_addBtn->setText("ADD DEVICE");
	m_addBtn->setAutoDefault(true);
	StyleHelper::BasicButton(m_addBtn);
	m_addBtn->setFixedWidth(Style::getDimension(json::global::unit_6));

	btnsLay->addWidget(m_backBtn);
	btnsLay->addWidget(m_addBtn);
	return btnsWidget;
}

QWidget *ScopyHomeAddPage::createAddPage(QWidget *parent)
{
	QWidget *addPage = new QWidget(parent);
	addPage->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	QVBoxLayout *addPageLay = new QVBoxLayout(addPage);
	addPageLay->setSpacing(10);
	addPage->setLayout(addPageLay);

	QWidget *infoSection = createInfoSection(addPage);
	QWidget *buttons = createBtnsWidget(addPage);
	m_connLostLabel = new QLabel(parent);
	m_connLostLabel->setText("");

	addPageLay->addItem(new QSpacerItem(20, 40, QSizePolicy::Preferred, QSizePolicy::Preferred));
	addPageLay->addWidget(infoSection);
	addPageLay->addWidget(m_connLostLabel);
	addPageLay->addWidget(buttons);
	return addPage;
}

#if defined(__linux__) && !defined(__ANDROID__)
void ScopyHomeAddPage::createSudoDialog()
{
	PopupWidget *popupWidget = new PopupWidget(QApplication::activeWindow());
	popupWidget->setDescription("<p>Local IIO devices were found, but certain operations (e.g. write, buffer "
				    "access) may require elevated "
				    "privileges. To ensure full access, you can run Scopy from the terminal with "
				    "administrator privileges.</p>"
				    "<p><span style='color:orange;'><b>Warning:</b> Running GUI applications as "
				    "root can introduce security risks!</span></p>");
	popupWidget->setFocusOnContinueButton();
	popupWidget->setEnableExternalLinks(true);
	popupWidget->enableTitleBar(false);
	popupWidget->enableTintedOverlay(true);
	popupWidget->enableCenterOnParent(true);
	popupWidget->getContinueBtn()->setVisible(false);
	popupWidget->getExitBtn()->setText("Continue as user");

	connect(popupWidget->getExitBtn(), &QPushButton::clicked, this,
		[popupWidget]() { popupWidget->deleteLater(); });

	Style::setBackgroundColor(popupWidget, json::theme::background_primary);
}
#endif

#include "moc_scopyhomeaddpage.cpp"
