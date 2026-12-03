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

#include "swiotplugin.h"
#include "swiot_api.h"

#include <QLoggingCategory>
#include <QLabel>
#include <stylehelper.h>
#include <menusectionwidget.h>
#include <deviceiconbuilder.h>
#include <style.h>
#include <component/connection.h>
#include <component/controller.h>
#include <component/device.h>
#include <component/attribute.h>
#include <component/attributereader.h>
#include <component/ping.h>
#include <component/registerreader.h>
#include <pkg-manager/pkgmanager.h>

#include <qcorotask.h>

#include "scopy-swiot_config.h"
#include "swiot_logging_categories.h"
#include "max14906/max14906.h"
#include "faults/faults.h"
#include "ad74413r/ad74413r.h"

#include <src/config/swiotconfig.h>

#include <pluginbase/preferences.h>
#include <pluginbase/statusbarmanager.h>
#include <pluginbase/scopyjs.h>

using namespace scopy::swiot;

bool SWIOTPlugin::compatible(QString m_param, QString category)
{
	m_name = "SWIOT1L";
	bool ret = false;

	component::ContextHandle ctx = component::Controller::context(m_param);
	if(!ctx) {
		qWarning(CAT_SWIOT) << "No context available for swiot";
		return false;
	}

	component::Device *swiot = ctx->findChild<component::Device *>("swiot", Qt::FindDirectChildrenOnly);
	if(swiot) {
		ret = true;
	}
	return ret;
}

void SWIOTPlugin::preload()
{
	m_displayName = "SWIOT1L";
	m_swiotController = new SwiotController(m_param, this);
	m_statusContainer = nullptr;
	connect(m_swiotController, &SwiotController::isRuntimeCtxChanged, this, &SWIOTPlugin::onIsRuntimeCtxChanged);
	connect(m_swiotController, &SwiotController::modeAttributeChanged, this, &SWIOTPlugin::onModeAttributeChanged);
	connect(m_swiotController, &SwiotController::writeModeFailed, m_swiotController,
		&SwiotController::disconnectSwiot);
}

bool SWIOTPlugin::loadPage()
{
	m_page = new QWidget();
	m_page->setLayout(new QVBoxLayout(m_page));
	m_page->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	m_infoPage = new swiot::SwiotInfoPage(m_page);
	m_page->layout()->addWidget(m_infoPage);
	m_page->layout()->addItem(new QSpacerItem(0, 0, QSizePolicy::Preferred, QSizePolicy::Expanding));

	connect(m_swiotController, &SwiotController::readTemperature, this, [=, this](double temperature) {
		if(m_isRuntime) {
			m_infoPage->update("Temperature", QString::number(temperature));
		}
	});
	connect(m_infoPage, &SwiotInfoPage::temperatureReadEnabled, this, [=, this](bool toggled) {
		if(toggled) {
			m_swiotController->startTemperatureTask();
		} else {
			m_swiotController->stopTemperatureTask();
		}
	});

	component::ContextHandle ctx = component::Controller::context(m_param);
	if(ctx) {
		const QList<component::Attribute *> attrs =
			ctx->findChildren<component::Attribute *>(Qt::FindDirectChildrenOnly);
		for(component::Attribute *attr : attrs) {
			if(attr->cachedValue().isEmpty() && attr->readCapability()) {
				QCoro::waitFor(attr->readCapability()->readAsync());
			}
			m_infoPage->update(attr->name(), attr->cachedValue());
		}
	} else {
		qWarning(CAT_SWIOT) << "No context available to populate the info page.";
	}

	m_page->ensurePolished();

	return true;
}

bool SWIOTPlugin::loadExtraButtons()
{
	m_btnIdentify = new QPushButton("Identify");
	Style::setStyle(m_btnIdentify, style::properties::button::basicButton);
	m_extraButtons.append(m_btnIdentify);
	connect(m_btnIdentify, &QPushButton::clicked, m_swiotController, &SwiotController::identify);

	return true;
}

bool SWIOTPlugin::loadIcon()
{
	QLabel *logo = new QLabel();
	QPixmap pixmap(":/gui/icons/scopy-default/icons/logo_analog.svg");
	int pixmapHeight = 14;
	pixmap = pixmap.scaledToHeight(pixmapHeight, Qt::SmoothTransformation);
	logo->setPixmap(pixmap);

	QLabel *footer = new QLabel("SWIOT1L");
	Style::setStyle(footer, style::properties::label::deviceIcon, true);

	m_icon = DeviceIconBuilder().shape(DeviceIconBuilder::SQUARE).headerWidget(logo).footerWidget(footer).build();
	return true;
}

void SWIOTPlugin::loadToolList()
{
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY(CONFIG_TME_ID, "Config",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/gear_wheel.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY(AD74413R_TME_ID, "AD74413R",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_oscilloscope.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY(MAX14906_TME_ID, "MAX14906",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_io.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY(FAULTS_TME_ID, "Faults",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_power_supply.svg"));
}

void SWIOTPlugin::unload()
{
	disconnect(m_swiotController, &SwiotController::isRuntimeCtxChanged, this, &SWIOTPlugin::onIsRuntimeCtxChanged);
	disconnect(m_swiotController, &SwiotController::modeAttributeChanged, this,
		   &SWIOTPlugin::onModeAttributeChanged);
	disconnect(m_swiotController, &SwiotController::writeModeFailed, m_swiotController,
		   &SwiotController::disconnectSwiot);
	delete m_infoPage;
	delete m_swiotController;
}

bool SWIOTPlugin::onConnect()
{

	component::ContextHandle ctx = component::Controller::context(m_param);
	if(!ctx) {
		return false;
	}
	// The ping is the connection's, shared by every view built on it.
	component::Ping *ping = ctx->connection() ? ctx->connection()->ping() : nullptr;
	if(ping) {
		ping->startMonitoring(PING_TIMEOUT_MS);
	}

	m_runtime = new SwiotRuntime(m_param, this);
	connect(m_runtime, &SwiotRuntime::writeModeAttribute, this, &SWIOTPlugin::setCtxMode);
	connect(m_swiotController, &SwiotController::isRuntimeCtxChanged, m_runtime,
		&SwiotRuntime::onIsRuntimeCtxChanged);
	connect(m_swiotController, &SwiotController::hasConnectedPowerSupply, this, &SWIOTPlugin::powerSupplyStatus);

	m_swiotController->connectSwiot();
	m_swiotController->readModeAttribute();
	m_swiotController->startPowerSupplyTask("ext_psu");

	initApi();

	return true;
}

bool SWIOTPlugin::onDisconnect()
{
	if(m_api) {
		ScopyJS::GetInstance()->unregisterApi(m_api);
		delete m_api;
		m_api = nullptr;
	}

	auto configTme = ToolMenuEntry::findToolMenuEntryById(m_toolList, CONFIG_TME_ID);
	auto ad74413rTme = ToolMenuEntry::findToolMenuEntryById(m_toolList, AD74413R_TME_ID);
	auto max14906Tme = ToolMenuEntry::findToolMenuEntryById(m_toolList, MAX14906_TME_ID);
	auto faultsTme = ToolMenuEntry::findToolMenuEntryById(m_toolList, FAULTS_TME_ID);

	disconnect(dynamic_cast<SwiotConfig *>(configTme->tool()), &SwiotConfig::writeModeAttribute, this,
		   &SWIOTPlugin::setCtxMode);
	disconnect(dynamic_cast<Ad74413r *>(ad74413rTme->tool()), &Ad74413r::configBtnPressed, m_runtime,
		   &SwiotRuntime::onBackBtnPressed);
	disconnect(dynamic_cast<Max14906 *>(max14906Tme->tool()), &Max14906::configBtnPressed, m_runtime,
		   &SwiotRuntime::onBackBtnPressed);
	disconnect(dynamic_cast<Faults *>(faultsTme->tool()), &Faults::backBtnPressed, m_runtime,
		   &SwiotRuntime::onBackBtnPressed);

	for(ToolMenuEntry *tme : std::as_const(m_toolList)) {
		tme->setRunning(false);
		tme->setEnabled(false);
		tme->setRunBtnVisible(false);
		if(tme->tool() != nullptr) {
			delete tme->tool();
		}
		tme->setTool(nullptr);
	}

	disconnect(m_swiotController, &SwiotController::hasConnectedPowerSupply, this, &SWIOTPlugin::powerSupplyStatus);

	disconnect(m_swiotController, &SwiotController::isRuntimeCtxChanged, m_runtime,
		   &SwiotRuntime::onIsRuntimeCtxChanged);

	m_swiotController->stopPowerSupplyTask();
	m_swiotController->stopTemperatureTask();
	m_swiotController->disconnectSwiot();

	if(m_runtime) {
		disconnect(m_runtime, &SwiotRuntime::writeModeAttribute, this, &SWIOTPlugin::setCtxMode);
		delete m_runtime;
		m_runtime = nullptr;
	}

	if(m_statusContainer) {
		delete m_statusContainer;
		m_statusContainer = nullptr;
	}

	if(m_switchCmd) {
		m_switchCmd = false;
		switchCtx();
	}

	return true;
}

void SWIOTPlugin::onIsRuntimeCtxChanged(bool isRuntimeCtx)
{
	m_isRuntime = isRuntimeCtx;
	setupToolList();
}

void SWIOTPlugin::powerSupplyStatus(bool ps)
{
	if(!ps) {
		if(!m_statusContainer) {
			createStatusContainer();
			StatusBarManager::pushWidget(m_statusContainer, "ExtPsuStatus");
		}
	} else {
		if(m_statusContainer) {
			delete m_statusContainer;
			m_statusContainer = nullptr;
		}
	}
}

void SWIOTPlugin::setCtxMode(QString mode)
{
	m_ctxMode = mode;
	m_switchCmd = true;
	Q_EMIT disconnectDevice();
}

void SWIOTPlugin::onModeAttributeChanged(QString mode)
{
	if(m_ctxMode.contains(mode)) {
		m_swiotController->disconnectSwiot();
		Q_EMIT connectDevice();
	}
}

void SWIOTPlugin::switchCtx()
{
	m_swiotController->connectSwiot();
	m_swiotController->writeModeAttribute(m_ctxMode);
}

void SWIOTPlugin::createStatusContainer()
{
	m_statusContainer = new QWidget();
	m_statusContainer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	m_statusContainer->setLayout(new QHBoxLayout(m_statusContainer));
	m_statusContainer->layout()->setSpacing(0);
	m_statusContainer->layout()->setContentsMargins(0, 0, 0, 0);

	auto exclamationIcon = new QPushButton(m_statusContainer);
	StyleHelper::NoBackgroundIconButton(exclamationIcon, Style::getPixmap(":/swiot/warning.svg"));

	auto statusLabel = new QLabel("AD-SWIOT1L-SL: The system is powered at limited capacity.");
	statusLabel->setWordWrap(true);
	Style::setStyle(statusLabel, style::properties::label::warning);

	m_statusContainer->layout()->addWidget(exclamationIcon);
	m_statusContainer->layout()->addWidget(statusLabel);
}

void SWIOTPlugin::setupToolList()
{
	m_infoPage->enableTemperatureReadBtn(m_isRuntime);
	m_swiotController->startTemperatureTask();

	auto configTme = ToolMenuEntry::findToolMenuEntryById(m_toolList, CONFIG_TME_ID);
	auto ad74413rTme = ToolMenuEntry::findToolMenuEntryById(m_toolList, AD74413R_TME_ID);
	auto max14906Tme = ToolMenuEntry::findToolMenuEntryById(m_toolList, MAX14906_TME_ID);
	auto faultsTme = ToolMenuEntry::findToolMenuEntryById(m_toolList, FAULTS_TME_ID);

	for(ToolMenuEntry *tme : std::as_const(m_toolList)) {
		tme->setEnabled(true);
		tme->setVisible(true);
		if(!m_isRuntime) {
			if(tme->id().compare(CONFIG_TME_ID)) {
				tme->setVisible(false);
			}
		} else {
			if(tme->id().compare(CONFIG_TME_ID)) {
				tme->setRunBtnVisible(true);
				tme->setRunning(false);
			} else {
				tme->setVisible(false);
			}
		}
	}

	if(m_isRuntime) {
		ad74413rTme->setTool(new swiot::Ad74413r(m_param, ad74413rTme));
		max14906Tme->setTool(new swiot::Max14906(m_param, max14906Tme));
		faultsTme->setTool(new swiot::Faults(m_param, faultsTme));
	} else {
		configTme->setTool(new swiot::SwiotConfig(m_param));
	}

	connect(dynamic_cast<SwiotConfig *>(configTme->tool()), &SwiotConfig::writeModeAttribute, this,
		&SWIOTPlugin::setCtxMode);

	connect(dynamic_cast<Ad74413r *>(ad74413rTme->tool()), &Ad74413r::configBtnPressed, m_runtime,
		&SwiotRuntime::onBackBtnPressed);
	connect(dynamic_cast<Max14906 *>(max14906Tme->tool()), &Max14906::configBtnPressed, m_runtime,
		&SwiotRuntime::onBackBtnPressed);
	connect(dynamic_cast<Faults *>(faultsTme->tool()), &Faults::backBtnPressed, m_runtime,
		&SwiotRuntime::onBackBtnPressed);
}

void SWIOTPlugin::initApi()
{
	m_api = new SWIOT_API(this);
	m_api->setObjectName("swiot");
	ScopyJS::GetInstance()->registerApi(m_api);
}

QString SWIOTPlugin::description() { return "Adds functionality specific to SWIOT1L board"; }

QString SWIOTPlugin::pkgName() { return SWIOT_PKG_NAME; }

namespace {
QString findPackageFile(const QString &dir, const QString &fileName)
{
	const QFileInfoList files = scopy::PkgManager::listFilesInfo({dir}, {fileName});
	if(files.isEmpty()) {
		qWarning(CAT_SWIOT) << "File" << fileName << "not found in" << dir;
		return "";
	}
	return files.first().absoluteFilePath();
}
} // namespace

QList<scopy::RegisterMapToolConfig> SWIOTPlugin::registerMapConfiguration(const QVariantMap &query)
{
	Q_UNUSED(query)
	// device name -> this package's template
	const QMap<QString, QString> templates = {{"ad74413r", "ad74413r.xml"}, {"max14906", "MAX14906.xml"}};
	QList<RegisterMapToolConfig> configs;
	component::ContextHandle ctx = component::Controller::context(m_param);
	if(!ctx) {
		return configs;
	}
	for(component::Device *dev : ctx->findChildren<component::Device *>(Qt::FindDirectChildrenOnly)) {
		if(!templates.contains(dev->name()) ||
		   !dev->findChild<component::RegisterReader *>(QString(), Qt::FindDirectChildrenOnly)) {
			continue;
		}
		RegisterMapToolConfig config;
		config.target = dev->name();
		config.templatePath = findPackageFile("swiot-regmap", templates.value(dev->name()));
		config.access = RegisterMapToolConfig::IIO;
		configs.append(config);
	}
	return configs;
}

void SWIOTPlugin::initMetadata()
{
	loadMetadata(
		R"plugin(
	{
	   "priority":101,
	   "category":[
	      "iio"
	   ],
	   "exclude":["*", "!debuggerplugin"]
	}
)plugin");
}

#include "moc_swiotplugin.cpp"
