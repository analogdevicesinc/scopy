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

#include "deviceimpl.h"

#include "pluginbase/preferences.h"
#include "qboxlayout.h"
#include "qpushbutton.h"
#include "qscrollarea.h"

#include "ui_devicepage.h"

#include <QDebug>
#include <QLabel>
#include <QLoggingCategory>
#include <QTextBrowser>
#include <QThread>
#include <QtConcurrent/QtConcurrent>
#include <deviceiconbuilder.h>
#include <pluginenablewidget.h>
#include <pluginfilter.h>
#include <pluginrepository.h>
#include <style.h>

#include <component/attribute.h>
#include <common/debugtimer.h>
#include <common/scopyconfig.h>
#include <gui/widgets/hoverwidget.h>
#include <gui/widgets/connectionloadingbar.h>
#include <gui/widgets/connectionlostwidget.h>
#include <pluginbase/statusbarmanager.h>

Q_LOGGING_CATEGORY(CAT_DEVICEIMPL, "Device")

namespace scopy {
DeviceImpl::DeviceImpl(QString param, QString category, component::ConnectionKind kind, int maxThreads, QObject *parent)
	: QObject{parent}
	, m_reloadPluginsSet({})
	, m_category(category)
	, m_param(param)
	, m_kind(kind)
	, m_maxThreads(maxThreads)
{
	setState(DEV_INIT);
	m_id = "dev_" + category + "_" + param + "_" + scopy::config::getUuid();
	qDebug(CAT_DEVICEIMPL) << m_param << "ctor";

	connect(
		component::Controller::GetInstance(), &component::Controller::connectionLost, this,
		[this](component::Connection *conn) {
			if(m_state == DEV_CONNECTED && m_conn && conn == m_conn.get()) {
				onConnectionLost();
			}
		},
		Qt::QueuedConnection);

	if(!m_kind.isEmpty()) {
		// The connection is opened in verify(), which runs off the GUI thread (add page,
		// DeviceLoader::asyncInit); a blocking open here would stall the UI.
		connect(this, &DeviceImpl::stateChanged, this, &DeviceImpl::onStateChanged, Qt::DirectConnection);
	}
}

void DeviceImpl::onStateChanged(DeviceState_t state)
{
	switch(state) {
	case DEV_CONNECTING:
		acquireConnection();
		acquireViews(declaredBackends());
		break;
	case DEV_IDLE:
		releaseContext();
		break;
	default:
		break;
	}
}

void DeviceImpl::acquireConnection()
{
	if(m_conn) {
		return;
	}
	m_conn = component::Controller::open(m_param, m_kind, m_maxThreads);
	if(!m_conn) {
		qWarning(CAT_DEVICEIMPL) << "Failed to open" << m_param;
	}
}

void DeviceImpl::acquireViews(const QStringList &backends)
{
	if(!m_conn) {
		return;
	}
	for(const QString &id : backends) {
		if(m_views.count(id)) {
			continue;
		}
		component::ContextHandle h = component::Controller::connectCtx(m_param, id, m_maxThreads);
		if(!h) {
			qWarning(CAT_DEVICEIMPL) << "Failed to build view" << id << "for" << m_param;
			continue;
		}
		m_views.emplace(id, std::move(h));
	}
}

void DeviceImpl::releaseContext()
{
	m_views.clear();
	m_conn = component::ConnectionHandle{};
}

// Views the loaded plugins declare through "category": the plugin categories that are compatible
// backends of the connection. A plugin without a category gets the "iio" view when there is one.
QStringList DeviceImpl::declaredBackends() const
{
	const QStringList available = backends();
	QStringList ids;
	for(Plugin *p : m_plugins) {
		QStringList categories = PluginFilter::pluginCategories(p);
		if(categories.isEmpty()) {
			categories.append("iio");
		}
		for(const QString &id : std::as_const(categories)) {
			if(available.contains(id) && !ids.contains(id)) {
				ids.append(id);
			}
		}
	}
	return ids;
}

void DeviceImpl::init()
{
	DebugTimer benchmark;
	verify();
	m_plugins = PluginRepository::getCompatiblePlugins(m_param, m_category, backends());
	for(Plugin *p : std::as_const(m_plugins)) {
		QObject *obj = dynamic_cast<QObject *>(p);
		if(obj) {
			obj->setParent(this);
		} else {
			qWarning(CAT_DEVICEIMPL, "Plugin not a QObject");
		}
	}
	DEBUGTIMER_LOG(benchmark, "Dev init took:");
}

void DeviceImpl::preload()
{
	for(auto &p : m_plugins) {
		p->preload();
	}
}

void DeviceImpl::loadPlugins()
{
	DebugTimer benchmark;
	removeDisabledPlugins();
	preload();
	loadName();
	loadIcons();
	loadBadges();
	loadPages();
	loadConfigPage();
	loadToolList();
	if(m_plugins.isEmpty()) {
		connbtn->hide();
	}
	for(auto &p : m_plugins) {
		connect(dynamic_cast<QObject *>(p), SIGNAL(connectDevice()), this, SLOT(connectDev()));
		connect(dynamic_cast<QObject *>(p), SIGNAL(disconnectDevice()), this, SLOT(disconnectDev()));
		connect(dynamic_cast<QObject *>(p), SIGNAL(toolListChanged()), this, SIGNAL(toolListChanged()));
		connect(dynamic_cast<QObject *>(p), SIGNAL(restartDevice()), this, SIGNAL(requestedRestart()));
		connect(dynamic_cast<QObject *>(p), SIGNAL(requestToolByUuid(QString)), this,
			SIGNAL(requestTool(QString)));
		connect(dynamic_cast<QObject *>(p), SIGNAL(connectionLost()), this, SLOT(onConnectionLost()));
		p->postload();
		p->setDevice(this);
	}
	setState(DEV_IDLE);
	DEBUGTIMER_LOG(benchmark, this->displayName() + " plugins load took:");
}

void DeviceImpl::unloadPlugins()
{
	DebugTimer benchmark;
	QList<Plugin *>::const_iterator pI = m_plugins.constEnd();
	while(pI != m_plugins.constBegin()) {
		--pI;
		disconnect(dynamic_cast<QObject *>(*pI), SIGNAL(connectDevice()), this, SLOT(connectDev()));
		disconnect(dynamic_cast<QObject *>(*pI), SIGNAL(disconnectDevice()), this, SLOT(disconnectDev()));
		disconnect(dynamic_cast<QObject *>(*pI), SIGNAL(toolListChanged()), this, SIGNAL(toolListChanged()));
		disconnect(dynamic_cast<QObject *>(*pI), SIGNAL(restartDevice()), this, SIGNAL(requestedRestart()));
		disconnect(dynamic_cast<QObject *>(*pI), SIGNAL(requestToolByUuid(QString)), this,
			   SIGNAL(requestTool(QString)));
		disconnect(dynamic_cast<QObject *>(*pI), SIGNAL(connectionLost()), this, SLOT(onConnectionLost()));
		(*pI)->unload();
		delete(*pI);
	}
	m_plugins.clear();
	DEBUGTIMER_LOG(benchmark, this->displayName() + " plugins unload took:");
}

// Opens the connection and every compatible view (so plugins can inspect the trees in
// compatible()). Idempotent; blocking, call it off the GUI thread.
bool DeviceImpl::verify()
{
	if(m_kind.isEmpty()) {
		return true;
	}
	if(!m_conn) {
		acquireConnection();
		if(m_conn) {
			acquireViews(m_conn->backends());
		}
	}
	return static_cast<bool>(m_conn);
}

QMap<QString, QString> DeviceImpl::readDeviceInfo()
{
	QMap<QString, QString> contextAttributes;
	if(m_kind.isEmpty()) {
		return contextAttributes;
	}
	component::Context *ctx = context();
	if(!ctx) {
		qWarning(CAT_DEVICEIMPL) << "Cannot read the device info! (unavailable context)";
		return contextAttributes;
	}
	const QList<component::Attribute *> attributes =
		ctx->findChildren<component::Attribute *>(Qt::FindDirectChildrenOnly);
	for(component::Attribute *attr : attributes) {
		if(!attr->readCapability()) {
			continue;
		}
		QCoro::waitFor(attr->readCapability()->readAsync());
		contextAttributes[attr->name()] = attr->cachedValue();
	}
	return contextAttributes;
}

void DeviceImpl::removeDisabledPlugins()
{
	QMutableListIterator<Plugin *> i(m_plugins);
	while(i.hasNext()) {
		if(i.next()->enabled() == false)
			i.remove();
	}
}

void DeviceImpl::loadName()
{
	if(m_plugins.count()) {
		m_displayName = m_plugins[0]->displayName();
		m_displayParam = m_plugins[0]->displayParam();
	} else {
		m_displayName = "NO_PLUGIN";
	}
}

void DeviceImpl::loadIcons()
{
	m_icon = new QWidget();
	QHBoxLayout *lay = new QHBoxLayout(m_icon);
	m_icon->setFixedHeight(100);
	m_icon->setFixedWidth(100);
	for(auto &p : m_plugins) {
		if(p->loadIcon()) {
			lay->addWidget(p->icon());
			return;
		}
	}

	QLabel *header = new QLabel("No Plugin");
	Style::setStyle(header, style::properties::label::deviceIcon, true);

	QWidget *noPluginIcon =
		DeviceIconBuilder().shape(DeviceIconBuilder::SQUARE).color("gray").headerWidget(header).build();
	lay->addWidget(noPluginIcon);
}

void DeviceImpl::loadPages()
{
	m_page = new QWidget();
	Ui::DevicePage *ui = new Ui::DevicePage();
	ui->setupUi(m_page);

	m_page->setProperty("device_page", true);
	connbtn = new QPushButton("Connect", m_page);
	discbtn = new QPushButton("Disconnect", m_page);
	QPushButton *reloadBtn = new QPushButton("Reload", m_page);
	auto m_buttonLayout = ui->m_buttonLayout;
	auto m_scrollAreaLayout = ui->m_scrollAreaLayout;
	auto pluginsTabContent = ui->m_pluginsTabContent;
	auto pluginsBtnLay = ui->m_pluginsBtnLay;

	Style::setStyle(connbtn, style::properties::button::basicButton);
	connbtn->setAutoDefault(true);
	m_buttonLayout->addWidget(connbtn);

	Style::setStyle(discbtn, style::properties::button::basicButton);
	discbtn->setAutoDefault(true);
	m_buttonLayout->addWidget(discbtn);
	discbtn->setVisible(false);

	Style::setStyle(reloadBtn, style::properties::button::basicButton);
	reloadBtn->setAutoDefault(true);
	pluginsBtnLay->addWidget(reloadBtn);
	pluginsBtnLay->addSpacerItem(new QSpacerItem(20, 0, QSizePolicy::Expanding));

	connect(connbtn, &QPushButton::clicked, this, &DeviceImpl::connectDev);
	connect(discbtn, &QPushButton::clicked, this, &DeviceImpl::disconnectDev);
	connect(reloadBtn, &QPushButton::clicked, this,
		[this]() { Q_EMIT requestReload(m_id, m_reloadPluginsSet.values()); });
	connect(this, &DeviceImpl::connectionFailed, this, &DeviceImpl::onConnectionFailed, Qt::QueuedConnection);

	for(auto &&p : plugins()) {
		if(p->loadExtraButtons()) {
			for(auto &&b : p->extraButtons()) {
				b->setProperty("blue_button", true);
				b->setProperty("device_page", true);
				m_buttonLayout->addWidget(b);
			}
		}
	}
	m_buttonLayout->addSpacerItem(new QSpacerItem(40, 40, QSizePolicy::Expanding));

	for(auto &&p : plugins()) {
		if(p->loadPage()) {
			m_scrollAreaLayout->addWidget(p->page());
			break; // Only display the page from the plugin with the highest priority
		}
	}
	loadCompatiblePluginsTab(pluginsTabContent);
}

void DeviceImpl::loadConfigPage()
{
	m_configPage = new QTabWidget();
	m_configPage->setTabPosition(QTabWidget::South);

	for(auto &&p : m_plugins) {
		if(p->loadConfigPage()) {
			m_configPage->addTab(p->configPage(), p->name());
		}
	}
	// If no plugin has a configuration page, the device-level configuration page should not exist
	if(m_configPage->count() == 0) {
		delete m_configPage;
		m_configPage = nullptr;
	}
}

void DeviceImpl::loadToolList()
{
	for(auto &&p : m_plugins) {
		p->loadToolList();
	}
}

void DeviceImpl::loadBadges()
{
	QPushButton *forgetBtn = new QPushButton();
	forgetBtn->setMaximumSize(25, 25);
	forgetBtn->setIcon(QPixmap(":/gui/icons/orange_close.svg"));
	connect(forgetBtn, &QPushButton::clicked, this, &DeviceImpl::forget);
	connect(this, &DeviceImpl::connecting, this, [forgetBtn]() { forgetBtn->setEnabled(false); });
	connect(this, &DeviceImpl::connected, this, [forgetBtn]() { forgetBtn->setEnabled(true); });
	HoverWidget *forgetHover = new HoverWidget(forgetBtn, m_icon, m_icon);
	forgetHover->setStyleSheet("background-color: transparent; border: 0px;");
	forgetHover->setAnchorPos(HoverPosition::HP_BOTTOMRIGHT);
	forgetHover->setContentPos(HoverPosition::HP_TOPLEFT);
	forgetHover->setVisible(true);
	forgetHover->raise();

	QPushButton *warningBtn = new QPushButton();
	warningBtn->setMaximumSize(25, 25);
	warningBtn->setIcon(QPixmap(":/gui/icons/warning.svg"));
	warningBtn->setToolTip(tr("The device is not available!\n"
				  "Verify the connection!"));
	HoverWidget *warningHover = new HoverWidget(warningBtn, m_icon, m_icon);
	warningHover->setStyleSheet("background-color: transparent; border: 0px;");
	warningHover->setAnchorPos(HoverPosition::HP_TOPRIGHT);
	warningHover->setContentPos(HoverPosition::HP_BOTTOMLEFT);
	warningHover->raise();
	warningHover->hide();
	connect(this, &DeviceImpl::connectionFailed, warningHover, &HoverWidget::show);
	connect(this, &DeviceImpl::connecting, warningHover, &HoverWidget::hide);
}

void DeviceImpl::loadCompatiblePluginsTab(QWidget *pluginsTab)
{
	QList<Plugin *> plugins = PluginRepository::getCompatiblePlugins(m_param, m_category, backends());
	QStringList enabledPlugins = getPluginsName();
	for(Plugin *p : std::as_const(plugins)) {
		PluginEnableWidget *pluginDescription = new PluginEnableWidget(pluginsTab);
		bool pluginEnabled = enabledPlugins.contains(p->name());
		pluginDescription->setDescription(p->description());
		pluginDescription->checkBox()->setText(p->name());
		pluginDescription->checkBox()->setChecked(pluginEnabled);
		pluginsTab->layout()->addWidget(pluginDescription);
		if(pluginEnabled) {
			m_reloadPluginsSet.insert(p->name());
		}
		connect(pluginDescription->checkBox(), &QCheckBox::toggled, this, [this, p](bool en) {
			QString pluginName = p->name();
			if(en) {
				m_reloadPluginsSet.insert(pluginName);
			} else {
				m_reloadPluginsSet.remove(pluginName);
			}
		});
	}
	pluginsTab->layout()->addItem(new QSpacerItem(0, 20, QSizePolicy::Expanding, QSizePolicy::Expanding));
}

QStringList DeviceImpl::getPluginsName()
{
	QStringList pluginsName;
	for(Plugin *p : std::as_const(m_plugins)) {
		pluginsName.push_back(p->name());
	}
	return pluginsName;
}

void DeviceImpl::setState(DeviceState_t state)
{
	if(m_state == state) {
		return;
	}
	m_state = state;
	Q_EMIT stateChanged(m_state);
}

component::Connection *DeviceImpl::connection() const { return m_conn.get(); }

QStringList DeviceImpl::backends() const { return m_conn ? m_conn->backends() : QStringList(); }

component::Context *DeviceImpl::context(const component::BackendId &backend) const
{
	const component::BackendId id = backend.isEmpty() ? component::BackendId("iio") : backend;
	if(auto it = m_views.find(id); it != m_views.end()) {
		return it->second.get();
	}
	if(backend.isEmpty() && !m_views.empty()) {
		return m_views.begin()->second.get();
	}
	return nullptr;
}

void DeviceImpl::onConnectionFailed()
{
	setState(DEV_ERROR);
	disconnectDev();
}

void DeviceImpl::onConnectionLost()
{
	if(m_connectionLostWidget) {
		return;
	}

	bool showWarning = Preferences::get("general_show_warning_on_connection_lost").toBool();
	if(!showWarning) {
		disconnectDev();
		return;
	}

	m_connectionLostWidget = new ConnectionLostWidget();
	connect(m_connectionLostWidget, &ConnectionLostWidget::disconnectClicked, this, &DeviceImpl::disconnectDev);
	StatusBarManager::pushUrgentWidget(m_connectionLostWidget, "Connection Lost Warning");
}

Plugin *DeviceImpl::getPluginByName(const QString &pluginName)
{
	for(Plugin *p : std::as_const(m_plugins)) {
		if(p->name() == pluginName) {
			return p;
		}
	}
	return nullptr;
}

QList<RegisterMapToolConfig> DeviceImpl::requestRegisterMapConfiguration(const QVariantMap &query)
{
	QList<RegisterMapToolConfig> configs;
	for(Plugin *p : std::as_const(m_plugins)) {
		IRegisterMapConfigProvider *provider =
			qobject_cast<IRegisterMapConfigProvider *>(dynamic_cast<QObject *>(p));
		if(!provider) {
			continue;
		}
		QList<RegisterMapToolConfig> answer = provider->registerMapConfiguration(query);
		for(RegisterMapToolConfig &config : answer) {
			config.provider = p->name();
			configs.append(config);
		}
		qDebug(CAT_DEVICEIMPL) << p->name() << "configured" << answer.size() << "register map entries";
	}
	return configs;
}

bool DeviceImpl::requestRegisterMapReconfigure()
{
	bool reconfigured = false;
	for(Plugin *p : std::as_const(m_plugins)) {
		IRegisterMapTool *tool = qobject_cast<IRegisterMapTool *>(dynamic_cast<QObject *>(p));
		if(!tool) {
			continue;
		}
		const bool done = tool->reconfigureRegisterMap();
		qDebug(CAT_DEVICEIMPL) << p->name() << (done ? "reconfigured" : "not reconfigured (not connected)");
		reconfigured = reconfigured || done;
	}
	return reconfigured;
}

QList<Plugin *> DeviceImpl::plugins() const { return m_plugins; }

void DeviceImpl::showPage()
{
	for(auto &&p : m_plugins)
		p->showPageCallback();
	if(connbtn->isHidden()) {
		discbtn->setFocus();
	} else {
		connbtn->setFocus();
	}
}

void DeviceImpl::hidePage()
{
	for(auto &&p : m_plugins)
		p->hidePageCallback();
}

void DeviceImpl::save(QSettings &s)
{
	for(Plugin *p : std::as_const(m_plugins)) {
		s.beginGroup(p->name());
		p->saveSettings(s);
		s.endGroup();
	}
}

void DeviceImpl::load(QSettings &s)
{
	for(Plugin *p : std::as_const(m_plugins)) {
		s.beginGroup(p->name());
		p->loadSettings(s);
		s.endGroup();
	}
}

void DeviceImpl::connectDev()
{
	setState(DEV_CONNECTING);
	DebugTimer pluginConnBm;
	DebugTimer connectDevBm;
	ConnectionLoadingBar *connectionLoadingBar = new ConnectionLoadingBar();
	connectionLoadingBar->setProgressBarMaximum(m_plugins.size());
	StatusBarManager::pushUrgentWidget(connectionLoadingBar, "Connection Loading Bar");
	connectDevBm.startTimer();
	Preferences *pref = Preferences::GetInstance();
	bool disconnectDevice = false;
	connbtn->hide();
	discbtn->show();
	discbtn->setEnabled(false);
	m_icon->setFocus(); // temporarily set focus somewhere else

	// the device will always signal connecting->connected->disconnecting->disconnected
	// connection process started
	Q_EMIT connecting();
	QCoreApplication::processEvents();
	for(int i = 0; i < m_plugins.size(); ++i) {
		pluginConnBm.startTimer();
		connectionLoadingBar->setCurrentPlugin(m_plugins[i]->name());
		QCoreApplication::processEvents();
		bool pluginConnectionSucceeded = m_plugins[i]->onConnect();
		DEBUGTIMER_LOG(pluginConnBm, m_plugins[i]->name() + " connection took:");
		connectionLoadingBar->addProgress(1); // TODO: might change to better reflect the time
		QCoreApplication::processEvents();
		if(pluginConnectionSucceeded) {
			if(pref->get("general_save_session").toBool()) {
				QSettings s = QSettings(scopy::config::settingsFolderPath() + "/" +
								m_plugins[i]->name() + ".ini",
							QSettings::IniFormat);
				m_plugins[i]->loadSettings(s);
			}
			m_connectedPlugins.push_back(m_plugins[i]);
		} else {
			QJsonValue obj = m_plugins[i]->metadata().value("disconnectDevOnConnectFailure");
			if(obj != QJsonValue::Undefined) {
				disconnectDevice = obj.toBool();
			} else {
				qWarning(CAT_DEVICEIMPL) << "Undefined json value";
			}

			if(disconnectDevice) {
				break;
			}
		}
	}

	if(disconnectDevice || m_connectedPlugins.isEmpty()) {
		// connectionFailed will trigger deviceDisconnect on a queued connection
		Q_EMIT connectionFailed();
	} else {
		discbtn->setEnabled(true);
		discbtn->setFocus();
	}
	// connected will be sent regardless of connection result indicating that the process finished
	setState(DEV_CONNECTED);
	Q_EMIT connected();
	delete connectionLoadingBar;
	DEBUGTIMER_LOG(connectDevBm, this->displayName() + " device connection took:");
}

void DeviceImpl::disconnectDev()
{
	DebugTimer pluginDisconnBm;
	DebugTimer disconnectDevBm;
	setState(DEV_DISCONNECTING);
	Q_EMIT disconnecting();

	if(m_connectionLostWidget) {
		m_connectionLostWidget->hide();
		m_connectionLostWidget->deleteLater();
		m_connectionLostWidget = nullptr;
	}

	connbtn->show();
	discbtn->hide();
	Preferences *pref = Preferences::GetInstance();
	for(auto &&p : m_connectedPlugins) {
		if(pref->get("general_save_session").toBool()) {
			QSettings s = QSettings(scopy::config::settingsFolderPath() + "/" + p->name() + ".ini",
						QSettings::IniFormat);
			p->saveSettings(s);
		}
		pluginDisconnBm.startTimer();
		p->onDisconnect();
		DEBUGTIMER_LOG(pluginDisconnBm, p->name() + " disconnection took:");
	}
	m_connectedPlugins.clear();
	connbtn->setFocus();
	setState(DEV_IDLE);
	DEBUGTIMER_LOG(disconnectDevBm, this->displayName() + " device disconnection took:");
	Q_EMIT disconnected();
}

DeviceImpl::~DeviceImpl() { qDebug(CAT_DEVICEIMPL) << m_id << "dtor"; }

QString DeviceImpl::id() { return m_id; }

QString DeviceImpl::displayName() { return m_displayName; }

QString DeviceImpl::category() { return m_category; }

QString DeviceImpl::displayParam() { return m_displayParam; }

QString DeviceImpl::param() { return m_param; }

QWidget *DeviceImpl::icon() { return m_icon; }

QPixmap DeviceImpl::iconPixmap()
{
	QPixmap pixmap;
	QLayoutItem *item = m_icon->layout()->itemAt(0);
	if(!item || !item->widget()) {
		return pixmap;
	}
	QLabel *iconLabel = dynamic_cast<QLabel *>(item->widget());
	if(iconLabel) {
		pixmap = iconLabel->grab();
	}
	return pixmap;
}

QWidget *DeviceImpl::configPage() { return m_configPage; }

QWidget *DeviceImpl::page() { return m_page; }

QList<ToolMenuEntry *> DeviceImpl::toolList()
{
	static int i;
	QList<ToolMenuEntry *> ret;

	for(auto &&p : m_plugins) {
		ret.append(p->toolList());
	}
	return ret;
}

DeviceImpl::DeviceState_t DeviceImpl::state() { return m_state; }

} // namespace scopy

#include "moc_deviceimpl.cpp"
