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

#ifndef REGMAPPLUGIN_H
#define REGMAPPLUGIN_H

#define SCOPY_PLUGIN_NAME RegmapPlugin
#define SCOPY_PLUGIN_PRIO 100

#include "pluginbase/pluginbase.h"
#include "scopy-regmap_export.h"

#include <QFileInfoList>
#include <QObject>
#include <QSet>

#include <pluginbase/plugin.h>
#include <pluginbase/pluginbase.h>
#include <pluginbase/registermaptoolconfig.h>

namespace Ui {}

namespace scopy {
namespace component {
struct RegisterStrategies;
} // namespace component
namespace regmap {

class RegisterMapTool;
class RegMap_API;

class SCOPY_REGMAP_EXPORT RegmapPlugin : public QObject, public PluginBase, public IRegisterMapTool
{
	friend class RegMap_API;
	Q_OBJECT
	SCOPY_PLUGIN;
	Q_INTERFACES(scopy::IRegisterMapTool)

public:
	bool loadPage() override;
	bool loadIcon() override;
	void loadToolList() override;
	void unload() override;
	bool compatible(QString uri, QString category) override;
	void initPreferences() override;
	bool loadPreferencesPage() override;

	void initMetadata() override;
	QString description() override;
	QString displayName() override;
	QString pkgName() override;

	QWidget *getTool();

	// Sets up one device of the register map: its template and its access (Component, File or None). A device
	// that is already there is replaced. False if the access can't be set up.
	bool configureTool(const RegisterMapToolConfig &entry);
	// Removes one device, or every device when called with no argument.
	void clearToolConfiguration(const QString &device = {});
	// IRegisterMapTool: pulls the configuration again; false if not connected or already reconfiguring
	bool reconfigureRegisterMap() override;

public Q_SLOTS:
	bool onConnect() override;
	bool onDisconnect() override;

private:
	QWidget *m_registerMapWidget = nullptr;
	RegisterMapTool *registerMapTool = nullptr;
	void initApi();
	RegMap_API *m_api = nullptr;
	// a provider asking for a reconfigure while one runs would loop
	bool m_reconfiguring = false;

	// Asks the device's plugins, adds the generic map for the devices they don't configure, then rebuilds
	// every register map
	void reconfigure();
	// One entry per device; between two providers the higher priority wins
	QList<RegisterMapToolConfig> resolveProviders(const QList<RegisterMapToolConfig> &provided);
	// One Component entry per device with register access that no plugin configures
	QList<RegisterMapToolConfig> genericConfiguration(const QSet<QString> &covered);
	// Context device order, devices only a provider knows last
	QList<RegisterMapToolConfig> inContextOrder(QList<RegisterMapToolConfig> entries);
	int providerPriority(const QString &provider);
	// The strategies of the entry's access, from the device controller. None gives no strategies.
	bool findStrategies(const RegisterMapToolConfig &entry, component::RegisterStrategies &strategies);
	bool setupDevice(const RegisterMapToolConfig &entry, const component::RegisterStrategies &strategies);
	// the first template, in file name order, whose lower-case file name without suffix contains the device
	// name; empty if there is none
	static QString genericTemplatePath(const QString &deviceName, const QFileInfoList &files);
};
} // namespace regmap
} // namespace scopy

#endif // REGMAPPLUGIN_H
