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

#include "regmapplugin.h"
#include "utils.hpp"

#include "registermaptemplate.hpp"
#include "registermapvalues.hpp"
#include "templates/registermaptemplateloader.hpp"
#include <QLabel>
#include <QVBoxLayout>
#include <QDebug>
#include <QWidget>
#include <QVector>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <registermaptool.hpp>
#include <style.h>
#include <stylehelper.h>
#include <component/controller.h>
#include <component/context.h>
#include <component/device.h>
#include <component/registerreader.h>
#include "file/fileregisteraccess.hpp"
#include <pluginbase/preferences.h>
#include <pluginbase/statusbarmanager.h>
#include <gui/preferenceshelper.h>
#include <core/deviceimpl.h>
#include <core/deviceinfopage.h>
#include <widgets/menucollapsesection.h>
#include <widgets/menusectionwidget.h>
#include "logging_categories.h"
#include <regmap_api.h>
#include <deviceiconbuilder.h>

#include "scopy-regmap_config.h"
#include "utils.hpp"
#include "utils.hpp"
#include <pluginbase/scopyjs.h>

#include <algorithm>

#if defined __APPLE__
#include <QApplication>
#endif

using namespace scopy;
using namespace regmap;

namespace {
// register access in the device controller, whatever the device's backend
bool hasRegisterAccess(const component::Device *dev)
{
	return dev->findChild<component::RegisterReader *>(QString(), Qt::FindDirectChildrenOnly) != nullptr;
}
} // namespace

bool RegmapPlugin::loadPage()
{
	m_page = new QWidget();
	QVBoxLayout *lay = new QVBoxLayout(m_page);

	component::ContextHandle ctx = component::Controller::context(m_param);
	auto deviceInfoPage = new DeviceInfoPage(ctx.get());
	lay->addWidget(deviceInfoPage);
	lay->addItem(new QSpacerItem(0, 0, QSizePolicy::Preferred, QSizePolicy::Expanding));

	return true;
}

bool RegmapPlugin::loadIcon()
{
	QLabel *logo = new QLabel();
	QPixmap pixmap(":/gui/icons/scopy-default/icons/logo_analog.svg");
	int pixmapHeight = 14;
	pixmap = pixmap.scaledToHeight(pixmapHeight, Qt::SmoothTransformation);
	logo->setPixmap(pixmap);

	QLabel *footer = new QLabel("REGMAP");
	Style::setStyle(footer, style::properties::label::deviceIcon, true);

	m_icon = DeviceIconBuilder().shape(DeviceIconBuilder::SQUARE).headerWidget(logo).footerWidget(footer).build();
	return true;
}

void RegmapPlugin::loadToolList()
{
	ToolMenuEntry *toolMenuEntry = SCOPY_NEW_TOOLMENUENTRY(
		REGMAP_PLUGIN_SCOPY_MODULE, REGMAP_PLUGIN_DISPLAY_NAME,
		":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) + "/icons/tool_calibration.svg");
	m_toolList.append(toolMenuEntry);
	m_toolList.last()->setRunBtnVisible(true);
	m_toolList.last()->setRunEnabled(false);

	Q_EMIT toolListChanged();
}

void RegmapPlugin::unload()
{
	// TODO
}

bool RegmapPlugin::compatible(QString m_param, QString category)
{
	component::ContextHandle ctx = component::Controller::context(m_param);
	if(!ctx) {
		return false;
	}

	const QList<component::Device *> devices = ctx->findChildren<component::Device *>(Qt::FindDirectChildrenOnly);
	for(component::Device *dev : devices) {
		if(hasRegisterAccess(dev)) {
			return true;
		}
	}

	return false;
}

void RegmapPlugin::initPreferences()
{
	Preferences *p = Preferences::GetInstance();
	p->init("regmap_color_by_value", "Default");
}

bool RegmapPlugin::loadPreferencesPage()
{
	Preferences *p = Preferences::GetInstance();

	m_preferencesPage = new QWidget();
	QVBoxLayout *lay = new QVBoxLayout(m_preferencesPage);

	MenuSectionWidget *generalWidget = new MenuSectionWidget(m_preferencesPage);
	MenuCollapseSection *generalSection = new MenuCollapseSection(
		"General", MenuCollapseSection::MHCW_NONE, MenuCollapseSection::MHW_BASEWIDGET, generalWidget);
	generalWidget->contentLayout()->setSpacing(10);
	generalWidget->contentLayout()->addWidget(generalSection);
	generalSection->contentLayout()->setSpacing(10);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->addWidget(generalWidget);
	lay->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

	QStringList color_value_options = {"Default",
					   "Bitfield background",
					   "Bitfield text",
					   "Register background",
					   "Register text",
					   "Register background and Bitfield background",
					   "Register text and Bitfield text",
					   "Register background and Bitfield text",
					   "Register text and Bitfield background"};
	generalSection->contentLayout()->addWidget(
		PREFERENCE_COMBO(p, "regmap_color_by_value", "Use color to reflect value",
				 "Select from various configurations available which elements in the Register Map "
				 "are color coded for better visual interpretation.",
				 color_value_options, generalSection));

	return true;
}

bool RegmapPlugin::onConnect()
{
	component::ContextHandle ctx = component::Controller::context(m_param);
	if(!ctx)
		return false;

	m_registerMapWidget = new QWidget();
	QVBoxLayout *layout = new QVBoxLayout(m_registerMapWidget);
	layout->setContentsMargins(0, 0, 0, 0);
	m_registerMapWidget->setLayout(layout);
	registerMapTool = new RegisterMapTool();
	layout->addWidget(registerMapTool);

	reconfigure();

	if(registerMapTool->deviceCount() == 0) {
		delete m_registerMapWidget;
		m_registerMapWidget = nullptr;
		registerMapTool = nullptr;
		return false;
	}

	m_toolList[0]->setEnabled(true);
	m_toolList[0]->setTool(m_registerMapWidget);

	for(auto &tool : m_toolList) {
		tool->setEnabled(true);
		tool->setRunBtnVisible(true);
	}

	Q_EMIT toolListChanged();

	initApi();
	return true;
}

bool RegmapPlugin::onDisconnect()
{
	if(m_api) {
		ScopyJS::GetInstance()->unregisterApi(m_api);
		delete m_api;
		m_api = nullptr;
	}

	for(ToolMenuEntry *tme : std::as_const(m_toolList)) {
		tme->setEnabled(false);
		tme->setRunBtnVisible(false);
		tme->setRunning(false);
		if(tme->tool()) {
			tme->tool()->deleteLater();
		}
		tme->setTool(nullptr);
	}
	// registerMapTool is a child of m_registerMapWidget, deleted above
	m_registerMapWidget = nullptr;
	registerMapTool = nullptr;

	Q_EMIT toolListChanged();

	return true;
}

bool RegmapPlugin::reconfigureRegisterMap()
{
	// before onConnect or after onDisconnect: onConnect pulls the configuration anyway
	if(!registerMapTool || m_reconfiguring) {
		return false;
	}
	qInfo(CAT_REGMAP) << "Reconfigure requested";
	reconfigure();
	return true;
}

void RegmapPlugin::reconfigure()
{
	m_reconfiguring = true;
	QList<RegisterMapToolConfig> provided;
	if(m_device) {
		provided = m_device->requestRegisterMapConfiguration();
	}
	// plugin-configured devices first, then the generic map for the rest
	QList<RegisterMapToolConfig> entries = resolveProviders(provided);
	QSet<QString> covered;
	for(const RegisterMapToolConfig &entry : std::as_const(entries)) {
		covered.insert(entry.target);
	}
	entries = inContextOrder(genericConfiguration(covered) + entries);

	clearToolConfiguration();
	for(const RegisterMapToolConfig &entry : std::as_const(entries)) {
		configureTool(entry);
	}
	m_reconfiguring = false;
}

bool RegmapPlugin::configureTool(const RegisterMapToolConfig &entry)
{
	if(!registerMapTool) {
		return false;
	}
	RegisterAccess access;
	if(!findAccess(entry, access)) {
		return false;
	}
	if(entry.provider == name()) {
		qInfo(CAT_REGMAP) << entry.target << ": generic";
	} else {
		qInfo(CAT_REGMAP) << entry.target << "configured by" << entry.provider;
	}
	return setupDevice(entry, access);
}

void RegmapPlugin::clearToolConfiguration(const QString &device)
{
	if(!registerMapTool) {
		return;
	}
	if(device.isEmpty()) {
		registerMapTool->clear();
	} else {
		registerMapTool->removeDevice(device);
	}
}

int RegmapPlugin::providerPriority(const QString &provider)
{
	Plugin *p = m_device ? m_device->getPluginByName(provider) : nullptr;
	return p ? p->metadata().value("priority").toInt() : 0;
}

QList<RegisterMapToolConfig> RegmapPlugin::resolveProviders(const QList<RegisterMapToolConfig> &provided)
{
	QList<RegisterMapToolConfig> resolved;
	QMap<QString, int> providerPrio; // target -> priority of the provider that configured it

	for(const RegisterMapToolConfig &entry : provided) {
		if(entry.target.isEmpty()) {
			continue;
		}
		const int prio = providerPriority(entry.provider);
		int idx = -1;
		for(int i = 0; i < resolved.size(); i++) {
			if(resolved[i].target == entry.target) {
				idx = i;
				break;
			}
		}

		if(idx < 0) {
			resolved.append(entry);
			providerPrio.insert(entry.target, prio);
		} else if(prio > providerPrio.value(entry.target)) {
			resolved[idx] = entry;
			providerPrio.insert(entry.target, prio);
		} else {
			qInfo(CAT_REGMAP) << "Ignoring" << entry.provider << "for" << entry.target << ":"
					  << resolved[idx].provider << "has a higher priority";
		}
	}
	return resolved;
}

QList<RegisterMapToolConfig> RegmapPlugin::genericConfiguration(const QSet<QString> &covered)
{
	QList<RegisterMapToolConfig> entries;
	component::ContextHandle ctx = component::Controller::context(m_param);
	if(!ctx) {
		return entries;
	}

	const QFileInfoList templateFiles = Utils::setTemplatePath();
	const QList<component::Device *> devices = ctx->findChildren<component::Device *>(Qt::FindDirectChildrenOnly);
	for(component::Device *dev : devices) {
		// a device a plugin configures gets nothing from the generic map
		if(covered.contains(dev->name()) || !hasRegisterAccess(dev)) {
			continue;
		}
		RegisterMapToolConfig entry;
		entry.target = dev->name();
		entry.templatePath = genericTemplatePath(dev->name(), templateFiles);
		entry.access = RegisterMapToolConfig::Component;
		entry.provider = name();
		entries.append(entry);
	}
	return entries;
}

QList<RegisterMapToolConfig> RegmapPlugin::inContextOrder(QList<RegisterMapToolConfig> entries)
{
	QStringList order;
	component::ContextHandle ctx = component::Controller::context(m_param);
	if(ctx) {
		for(component::Device *dev : ctx->findChildren<component::Device *>(Qt::FindDirectChildrenOnly)) {
			order.append(dev->name());
		}
	}
	// devices only a provider knows (not in the context) go last, in the order they were given
	auto rank = [&order](const RegisterMapToolConfig &entry) {
		const int idx = order.indexOf(entry.target);
		return idx < 0 ? order.size() : idx;
	};
	std::stable_sort(
		entries.begin(), entries.end(),
		[&rank](const RegisterMapToolConfig &a, const RegisterMapToolConfig &b) { return rank(a) < rank(b); });
	return entries;
}

bool RegmapPlugin::findAccess(const RegisterMapToolConfig &entry, RegisterAccess &access)
{
	access = {};

	switch(entry.access) {
	case RegisterMapToolConfig::Component: {
		component::ContextHandle ctx = component::Controller::context(m_param);
		if(!ctx) {
			return false;
		}
		for(component::Device *dev : ctx->findChildren<component::Device *>(Qt::FindDirectChildrenOnly)) {
			if(dev->name() == entry.target) {
				// the device's leaves, owned by the device controller; a write-only device has no
				// register map
				access.reader = dev->findChild<component::RegisterReader *>(QString(),
											    Qt::FindDirectChildrenOnly);
				access.writer = dev->findChild<component::RegisterWriter *>(QString(),
											    Qt::FindDirectChildrenOnly);
				access.addressSpace = entry.addressSpace.value_or(0);
				return access.reader != nullptr;
			}
		}
		qWarning(CAT_REGMAP) << "No device" << entry.target << "for the register map";
		return false;
	}
	case RegisterMapToolConfig::File:
		if(entry.filePath.isEmpty() || !QFileInfo::exists(entry.filePath)) {
			qWarning(CAT_REGMAP)
				<< "Register values file" << entry.filePath << "not found for device" << entry.target;
			return false;
		}
		// one pair per file, owned by the plugin
		access = file::fileRegisterAccess(entry.filePath, this);
		return true;
	case RegisterMapToolConfig::None:
		return true;
	}
	qWarning(CAT_REGMAP) << "Unsupported access" << entry.access << "for device" << entry.target;
	return false;
}

bool RegmapPlugin::setupDevice(const RegisterMapToolConfig &entry, const RegisterAccess &access)
{
	if(registerMapTool->hasDevice(entry.target)) {
		registerMapTool->removeDevice(entry.target);
	}

	RegisterMapTemplate *registerMapTemplate = nullptr;
	if(!entry.templatePath.isEmpty()) {
		registerMapTemplate = new RegisterMapTemplate();
		QString error;
		if(!RegisterMapTemplateLoader::load(entry.templatePath, registerMapTemplate, &error)) {
			// the device still gets read/write if it has it, without a table
			qWarning(CAT_REGMAP) << entry.target << ":" << error;
			StatusBarManager::pushMessage("Register map " + entry.target + ": " + error);
			delete registerMapTemplate;
			registerMapTemplate = nullptr;
		}
	}

	// no reader or writer (Access::None) is deliberate: the device has no read/write, only its template
	const bool hasReadWrite = access.reader || access.writer;
	if(!registerMapTemplate && !hasReadWrite) {
		qWarning(CAT_REGMAP) << entry.target
				     << ": no template and no register reader or writer, nothing to show";
		return false;
	}

	RegisterMapValues *registerMapValues = hasReadWrite ? new RegisterMapValues(access, entry.target) : nullptr;

	registerMapTool->addDevice(entry.target, registerMapTemplate, registerMapValues);
	return true;
}

void RegmapPlugin::initMetadata()
{
	loadMetadata(
		R"plugin(
	{
	   "priority":3,
	   "category":[
	      "iio"
       ]
	}
)plugin");
}

QString RegmapPlugin::description() { return REGMAP_PLUGIN_DESCRIPTION; }
QString RegmapPlugin::displayName() { return REGMAP_PLUGIN_DISPLAY_NAME; }

QString RegmapPlugin::pkgName() { return REGMAP_PKG_NAME; }

QWidget *RegmapPlugin::getTool() { return m_registerMapWidget; }

QString RegmapPlugin::genericTemplatePath(const QString &deviceName, const QFileInfoList &files)
{
	// a template whose file name, in lower case and without its suffix, contains the device name; the first
	// one in file name order wins (the rule the register map always used for devices without a configuration)
	QFileInfoList sorted = files;
	std::sort(sorted.begin(), sorted.end(),
		  [](const QFileInfo &a, const QFileInfo &b) { return a.fileName() < b.fileName(); });
	const QStringList suffixes = RegisterMapTemplateLoader::fileSuffixes();
	for(const QFileInfo &file : std::as_const(sorted)) {
		for(const QString &suffix : suffixes) {
			if(!file.fileName().endsWith(suffix, Qt::CaseInsensitive)) {
				continue;
			}
			const QString name = file.fileName().chopped(suffix.size()).toLower();
			if(name.contains(deviceName)) {
				return file.absoluteFilePath();
			}
		}
	}
	return {};
}

void RegmapPlugin::initApi()
{
	m_api = new RegMap_API(this);
	ScopyJS *js = ScopyJS::GetInstance();
	m_api->setObjectName("regmap");
	js->registerApi(m_api);
}
#include "moc_regmapplugin.cpp"
