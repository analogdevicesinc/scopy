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
 *
 */

#ifndef SPACETEMPLATEPARSER_HPP
#define SPACETEMPLATEPARSER_HPP

#include "iregistermaptemplateparser.hpp"

#include <QDomElement>
#include <QHash>
#include <QMap>
#include <QVector>

#include <optional>

namespace scopy::regmap {
class BitFieldModel;
class RegisterModel;

// The .space format (<Module DBSchema="SPACE">). Bitfields are defined once in MemoryMap/BitFields and placed
// in registers by BitFieldRefs; registers are grouped in RegisterMaps, each with a base address.
// - register address = RegisterMap Address + Register Address
// - array registers (ArrayEnabled) are expanded: NAME[n] becomes NAME0, NAME1, ... at Address + k * ArrayStride
// - a BitFieldRef whose SliceWidth is smaller than the BitField Width is one slice of a field split over several
//   registers: it becomes its own bitfield named name[hi:lo], with the default value of that slice
// - Description falls back to SWDescription; placeholder texts ("Your module description, here.") are dropped
// - Notes: Documentation, plus "map: <name>" when the file has several RegisterMaps and "paged: <mask>" for
//   bitfields with a PageMask
// - EnumElements become the options: text Name (plus ": Description" when it differs), value Value
class SpaceTemplateParser : public IRegisterMapTemplateParser
{
public:
	QString id() const override;
	QStringList fileSuffixes() const override;
	QString resourceDir() const override;
	bool parse(const QString &path, RegisterMapTemplate *registerMapTemplate) override;
	// the literals parseLiteral accepts; nullopt if not a number or wider than 32 bits
	std::optional<uint32_t> toNumber(const QString &text) const override;

	// Verilog style literal as written in .space files: 'h1F, 'd16, 'b0, 'o7, 8'h00, 1'b1, 'N (decimal), with or
	// without '_'; plain decimal and 0x hex are accepted too. Empty if the text isn't a number.
	static std::optional<quint64> parseLiteral(const QString &text);

private:
	void parseRegister(const QDomElement &reg, quint64 mapBase, const QString &mapNote,
			   QMap<uint32_t, RegisterModel *> *regList, RegisterMapTemplate *registerMapTemplate);
	QVector<BitFieldModel *> *parseBitFields(const QDomElement &reg);
	BitFieldModel *parseBitField(const QDomElement &bitField, const QDomElement &ref);

	QHash<QString, QDomElement> m_bitFields;
	QString m_path;
};
} // namespace scopy::regmap
#endif // SPACETEMPLATEPARSER_HPP
