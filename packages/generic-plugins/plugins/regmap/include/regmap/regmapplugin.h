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

#include <pluginbase/plugin.h>
#include <pluginbase/pluginbase.h>

namespace Ui {}

namespace scopy {
namespace component {
class IRegisterReadStrategy;
class IRegisterWriteStrategy;
namespace iio {
class IIODevice;
}
} // namespace component
namespace regmap {

class RegisterMapTool;
class RegMap_API;

class SCOPY_REGMAP_EXPORT RegmapPlugin : public QObject, public PluginBase
{
	friend class RegMap_API;
	Q_OBJECT
	SCOPY_PLUGIN;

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

	void generateDevice(QString xmlPath, QString devName, component::IRegisterReadStrategy *readStrategy,
			    component::IRegisterWriteStrategy *writeStrategy);

public Q_SLOTS:
	bool onConnect() override;
	bool onDisconnect() override;

private:
	QWidget *m_registerMapWidget = nullptr;
	QList<component::iio::IIODevice *> *m_deviceList = nullptr;
	RegisterMapTool *registerMapTool;
	void initApi();
	// the template whose file name is the device name, ignoring case; empty if there is none
	static QString genericTemplatePath(const QString &deviceName, const QFileInfoList &files);
	RegMap_API *m_api = nullptr;
};
} // namespace regmap
} // namespace scopy

#endif // REGMAPPLUGIN_H
