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

#include "utils.hpp"

#include "logging_categories.h"
#include "scopy-regmap_config.h"
#include "templates/registermaptemplateloader.hpp"

#include <QApplication>
#include <QDir>
#include <QLayout>
#include <QPushButton>

#include <pluginbase/preferences.h>

using namespace scopy::regmap;

Utils::Utils(QObject *parent)
	: QObject{parent}
{}

QString Utils::convertToHexa(uint32_t value, int size)
{
	return QStringLiteral("0x%1").arg(value, (size / 4), 16, QLatin1Char('0'));
}

QString Utils::defaultValueText(std::optional<uint32_t> value, int size)
{
	return value ? convertToHexa(*value, size) : QStringLiteral("N/A");
}

uint32_t Utils::convertQStringToUint32(QString value)
{
	bool ok;
	uint32_t convertedValue = static_cast<uint32_t>(value.toLongLong(&ok, 16));
	return convertedValue;
}

std::optional<uint32_t> Utils::parseHex(const QString &value)
{
	bool ok = false;
	const uint32_t converted = value.trimmed().toUInt(&ok, 16);
	if(!ok) {
		return std::nullopt;
	}
	return converted;
}

uint32_t Utils::getBitMask(int offset, int width)
{
	// unsigned all the way: a bitfield ending at bit 31 must not overflow
	const uint32_t widthMask = width >= 32 ? 0xffffffffu : ((1u << width) - 1u);
	return widthMask << offset;
}

void Utils::removeLayoutMargins(QLayout *layout)
{
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setContentsMargins(0, 0, 0, 0);
}

QFileInfoList Utils::setTemplatePath()
{
	QFileInfoList files;
	for(const RegisterMapTemplateLoader::TemplateLocation &location :
	    RegisterMapTemplateLoader::templateLocations()) {
		files.append(PkgManager::listFilesInfo({location.resourceDir}, location.patterns));
	}
	qDebug(CAT_REGMAP) << "Template files found: " << files.size();
	if(!files.empty()) {
		return files;
	}

	qDebug(CAT_REGMAP) << "No template files found";
	return {};
}

int Utils::getBitsPerRowDetailed() { return bitsPerRowDetailed; }
