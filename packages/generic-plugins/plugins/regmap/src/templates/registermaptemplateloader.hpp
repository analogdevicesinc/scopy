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

#ifndef REGISTERMAPTEMPLATELOADER_HPP
#define REGISTERMAPTEMPLATELOADER_HPP

#include "scopy-regmap_export.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace scopy::regmap {
class IRegisterMapTemplateParser;
class RegisterMapTemplate;
class RegisterModel;

// The only way a template file is read. Picks the parser by file name ending, then adds the "Reserved"
// bitfields, so every format ends up with the same model. The XML and .space parsers are built in.
class SCOPY_REGMAP_EXPORT RegisterMapTemplateLoader
{
public:
	// where one parser's files are: the package resource folder and the file patterns, e.g. "*.xml"
	struct TemplateLocation
	{
		QString resourceDir;
		QStringList patterns;
	};

	// takes ownership of the parser
	static void registerParser(IRegisterMapTemplateParser *parser);
	// every file name ending a parser handles, e.g. ".xml"
	static QStringList fileSuffixes();
	// one entry per parser: the folder its files are in and the patterns of the files it handles
	static QList<TemplateLocation> templateLocations();
	// false if no parser handles the file, it can't be read or it has no registers; error says which
	static bool load(const QString &path, RegisterMapTemplate *registerMapTemplate, QString *error = nullptr);

private:
	static QList<IRegisterMapTemplateParser *> &parsers();
	// the parser with the longest matching ending
	static IRegisterMapTemplateParser *parserFor(const QString &path);
	static void fillReservedBitFields(RegisterModel *reg);
};
} // namespace scopy::regmap
#endif // REGISTERMAPTEMPLATELOADER_HPP
