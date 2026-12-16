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

#include "registermaptemplateloader.hpp"

#include "iregistermaptemplateparser.hpp"
#include "logging_categories.h"
#include "register/bitfield/bitfieldmodel.hpp"
#include "register/registermodel.hpp"
#include "registermaptemplate.hpp"
#include "spacetemplateparser.hpp"
#include "xmltemplateparser.hpp"

#include <QFileInfo>
#include <QMap>
#include <QVector>
#include <algorithm>

using namespace scopy::regmap;

QList<IRegisterMapTemplateParser *> &RegisterMapTemplateLoader::parsers()
{
	// the parsers live as long as the plugin library
	static QList<IRegisterMapTemplateParser *> list{new XmlTemplateParser(), new SpaceTemplateParser()};
	return list;
}

void RegisterMapTemplateLoader::registerParser(IRegisterMapTemplateParser *parser)
{
	if(parser) {
		parsers().append(parser);
	}
}

QStringList RegisterMapTemplateLoader::fileSuffixes()
{
	QStringList suffixes;
	for(IRegisterMapTemplateParser *parser : std::as_const(parsers())) {
		suffixes.append(parser->fileSuffixes());
	}
	return suffixes;
}

QList<RegisterMapTemplateLoader::TemplateLocation> RegisterMapTemplateLoader::templateLocations()
{
	QList<TemplateLocation> locations;
	for(IRegisterMapTemplateParser *parser : std::as_const(parsers())) {
		TemplateLocation location{parser->resourceDir(), {}};
		for(const QString &suffix : parser->fileSuffixes()) {
			location.patterns.append("*" + suffix);
		}
		locations.append(location);
	}
	return locations;
}

bool RegisterMapTemplateLoader::load(const QString &path, RegisterMapTemplate *registerMapTemplate, QString *error)
{
	auto fail = [error](const QString &message) {
		if(error) {
			*error = message;
		}
		return false;
	};
	const QString fileName = QFileInfo(path).fileName();

	IRegisterMapTemplateParser *parser = parserFor(path);
	if(!parser) {
		qWarning(CAT_REGMAP) << "No template parser for" << path;
		return fail(QString("Template %1 could not be loaded: no parser for this file type").arg(fileName));
	}

	if(!parser->parse(path, registerMapTemplate)) {
		qWarning(CAT_REGMAP) << "Template parser" << parser->id() << "failed for" << path;
		return fail(QString("Template %1 could not be loaded").arg(fileName));
	}

	// nothing to show: treated as missing
	if(!registerMapTemplate->getRegisterList() || registerMapTemplate->getRegisterList()->isEmpty()) {
		qWarning(CAT_REGMAP) << "Template" << path << "has no registers";
		return fail(QString("The template provided is empty: %1").arg(fileName));
	}

	for(RegisterModel *reg : std::as_const(*registerMapTemplate->getRegisterList())) {
		fillReservedBitFields(reg);
	}
	qDebug(CAT_REGMAP) << "Loaded template" << path << "with parser" << parser->id();
	return true;
}

IRegisterMapTemplateParser *RegisterMapTemplateLoader::parserFor(const QString &path)
{
	IRegisterMapTemplateParser *match = nullptr;
	int matchLength = 0;
	for(IRegisterMapTemplateParser *parser : std::as_const(parsers())) {
		for(const QString &suffix : parser->fileSuffixes()) {
			if(suffix.length() > matchLength && path.endsWith(suffix, Qt::CaseInsensitive)) {
				match = parser;
				matchLength = suffix.length();
			}
		}
	}
	return match;
}

// Sorts the bitfields by RegOffset and adds a "Reserved" bitfield for every bit no bitfield describes: below
// the first, between two and above the last. The widgets lay the bitfields out in this order.
void RegisterMapTemplateLoader::fillReservedBitFields(RegisterModel *reg)
{
	QVector<BitFieldModel *> *bitFieldsList = reg->getBitFields();
	if(!bitFieldsList || bitFieldsList->empty()) {
		return;
	}

	std::stable_sort(bitFieldsList->begin(), bitFieldsList->end(),
			 [](const BitFieldModel *bf1, const BitFieldModel *bf2) {
				 return bf1->getRegOffset() < bf2->getRegOffset();
			 });

	auto reserved = [](int from, int to) {
		return new BitFieldModel("Bit " + QString::number(to - 1) + ":" + QString::number(from), to - from,
					 from, "Reserved", nullptr);
	};

	QVector<BitFieldModel *> *bitFieldsListWithReserved = new QVector<BitFieldModel *>();
	// the first bit not described yet
	int nextBit = 0;
	for(BitFieldModel *bf : std::as_const(*bitFieldsList)) {
		if(bf->getRegOffset() > nextBit) {
			bitFieldsListWithReserved->push_back(reserved(nextBit, bf->getRegOffset()));
		} else if(bf->getRegOffset() < nextBit) {
			qWarning(CAT_REGMAP) << "Register" << reg->getName() << ": bitfield" << bf->getName()
					     << "overlaps the bitfield before it";
		}
		bitFieldsListWithReserved->push_back(bf);
		nextBit = std::max(nextBit, bf->getRegOffset() + bf->getWidth());
	}
	if(reg->getWidth() > nextBit) {
		bitFieldsListWithReserved->push_back(reserved(nextBit, reg->getWidth()));
	}

	reg->setBitFields(bitFieldsListWithReserved);
	delete bitFieldsList;
}
