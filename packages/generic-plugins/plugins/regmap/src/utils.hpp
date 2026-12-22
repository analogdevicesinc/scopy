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

#ifndef UTILS_HPP
#define UTILS_HPP

#include "scopy-regmap_export.h"

#include <QObject>
#include <pkg-manager/pkgmanager.h>

#include <optional>

class QDir;
class QPushButton;
class QLayout;

namespace scopy::regmap {

class SCOPY_REGMAP_EXPORT Utils : public QObject
{
	Q_OBJECT
public:
	explicit Utils(QObject *parent = nullptr);

	static QString convertToHexa(uint32_t value, int size);
	// a bitfield default as hex, or "N/A" when the template gives none
	static QString defaultValueText(std::optional<uint32_t> value, int size);
	static uint32_t convertQStringToUint32(QString value);
	// a hex number ("1f", "0x1F", spaces around allowed), or nullopt when the text is not one
	static std::optional<uint32_t> parseHex(const QString &value);
	// the bits of a bitfield of this width starting at this offset
	static uint32_t getBitMask(int offset, int width);
	static void removeLayoutMargins(QLayout *layout);
	// every template file in the regmap-xml (.xml) and regmap-space (.space) folders of the packages, of a
	// format RegisterMapTemplateLoader reads
	static QFileInfoList setTemplatePath();

	static int getBitsPerRowDetailed();

private:
	static const int bitsPerRowDetailed = 3;

signals:
};
} // namespace scopy::regmap
#endif // UTILS_HPP
