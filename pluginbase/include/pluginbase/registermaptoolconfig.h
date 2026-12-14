/*
 * Copyright (c) 2026 Analog Devices Inc.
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
 */

#ifndef REGISTERMAPTOOLCONFIG_H
#define REGISTERMAPTOOLCONFIG_H

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <cstdint>
#include <optional>

namespace scopy {

/**
 * @brief One register map configuration entry, as plain data.
 * Each entry configures one device of the register map tool.
 */
struct RegisterMapToolConfig
{
	enum Access
	{
		Component, ///< the device's register read/write in the device controller, whatever its backend
		File,	   ///< read/write in the register values file at filePath
		None	   ///< template only, no read/write
	};

	QString target;			      ///< the device name in the register map
	QString templatePath;		      ///< template file path, empty for no template
	Access access = Component;	      ///< where the values are read and written
	QString filePath;		      ///< register values file, used when access is File
	std::optional<uint32_t> addressSpace; ///< added to every register address; empty: 0
	QString provider;		      ///< name of the plugin that answered, filled in by the device
};

/**
 * @brief Implemented by device plugins that configure the register map tool of the same device.
 * The answer must not depend on the provider's own onConnect().
 */
class IRegisterMapConfigProvider
{
public:
	virtual ~IRegisterMapConfigProvider() = default;
	virtual QList<RegisterMapToolConfig> registerMapConfiguration(const QVariantMap &query = {}) = 0;
};

/**
 * @brief Implemented by the register map tool. A plugin of the same device asks for it through
 * DeviceImpl::requestRegisterMapReconfigure(), for example when its answer to registerMapConfiguration() changed.
 * Never call it from registerMapConfiguration().
 */
class IRegisterMapTool
{
public:
	virtual ~IRegisterMapTool() = default;
	// pulls the configuration again and rebuilds every device; false if the tool isn't connected
	virtual bool reconfigureRegisterMap() = 0;
};

} // namespace scopy

Q_DECLARE_INTERFACE(scopy::IRegisterMapConfigProvider, "org.adi.Scopy.IRegisterMapConfigProvider/1.0")
Q_DECLARE_INTERFACE(scopy::IRegisterMapTool, "org.adi.Scopy.IRegisterMapTool/1.0")

#endif // REGISTERMAPTOOLCONFIG_H
