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

#include "xmltemplateparser.hpp"

#include "logging_categories.h"
#include "register/bitfield/bitfieldmodel.hpp"
#include "register/bitfield/bitfieldoption.hpp"
#include "register/registermodel.hpp"
#include "registermaptemplate.hpp"
#include "utils.hpp"

#include <QDomDocument>
#include <QFile>

using namespace scopy::regmap;

namespace {
QString childText(const QDomElement &element, const QString &tag)
{
	return element.firstChildElement(tag).firstChild().toText().data();
}
} // namespace

QString XmlTemplateParser::id() const { return "xml"; }

QStringList XmlTemplateParser::fileSuffixes() const { return {".xml"}; }

std::optional<uint32_t> XmlTemplateParser::toNumber(const QString &text) const
{
	const QString trimmed = text.trimmed();
	const bool hex = trimmed.startsWith("0x", Qt::CaseInsensitive);
	const QString digits = hex ? trimmed.mid(2) : trimmed;
	// toUInt alone would take "+5", " 5" or a second "0x"
	for(const QChar c : digits) {
		const bool hexLetter = hex && QStringLiteral("abcdefABCDEF").contains(c);
		if(!(c.isDigit() || hexLetter)) {
			return std::nullopt;
		}
	}
	bool ok = false;
	const uint32_t value = digits.toUInt(&ok, hex ? 16 : 10);
	if(!ok) {
		return std::nullopt;
	}
	return value;
}

std::optional<uint32_t> XmlTemplateParser::fieldValue(const QString &text, int width, const QString &field,
						      const QString &what) const
{
	if(text.trimmed().isEmpty()) {
		return std::nullopt;
	}
	const std::optional<uint32_t> value = toNumber(text);
	if(!value) {
		qWarning(CAT_REGMAP).noquote()
			<< QString("%1: register %2, bitfield %3: %4 \"%5\" is not a number, ignored")
				   .arg(m_path, m_register, field, what, text);
		return std::nullopt;
	}
	if(width < 32 && *value >> width) {
		qWarning(CAT_REGMAP).noquote()
			<< QString("%1: register %2, bitfield %3: %4 \"%5\" doesn't fit in %6 bits, ignored")
				   .arg(m_path, m_register, field, what, text)
				   .arg(width);
		return std::nullopt;
	}
	return value;
}

QString XmlTemplateParser::resourceDir() const { return "regmap-xml"; }

bool XmlTemplateParser::parse(const QString &path, RegisterMapTemplate *registerMapTemplate)
{
	m_path = path;
	QFile f(path);
	if(!f.open(QIODevice::ReadOnly)) {
		qWarning(CAT_REGMAP) << "Error while loading file" << path;
		return false;
	}
	QDomDocument xmlBOM;
	// a file that isn't XML failed to load; it is not an empty template
	if(!xmlBOM.setContent(&f)) {
		qWarning(CAT_REGMAP) << "Not a valid XML file" << path;
		return false;
	}
	f.close();

	QMap<uint32_t, RegisterModel *> *regList = new QMap<uint32_t, RegisterModel *>();
	QDomElement reg = xmlBOM.documentElement().firstChildElement("Register");
	while(!reg.isNull()) {
		regList->insert(Utils::convertQStringToUint32(childText(reg, "Address")),
				parseRegister(reg, registerMapTemplate));
		reg = reg.nextSibling().toElement();
	}

	if(regList->isEmpty()) {
		delete regList;
	} else {
		registerMapTemplate->setRegisterList(regList);
	}
	return true;
}

RegisterModel *XmlTemplateParser::parseRegister(const QDomElement &reg, RegisterMapTemplate *registerMapTemplate)
{
	m_register = childText(reg, "Address") + " " + childText(reg, "Name");
	// "Exists" is read from the element, not from its text, so it is always false
	return new RegisterModel(
		childText(reg, "Name"), Utils::convertQStringToUint32(childText(reg, "Address")),
		childText(reg, "Description"), reg.firstChildElement("Exists").toText().data().toUpper() == "TRUE",
		childText(reg, "Width").toInt(), childText(reg, "Notes"), parseBitFields(reg), registerMapTemplate);
}

QVector<BitFieldModel *> *XmlTemplateParser::parseBitFields(const QDomElement &reg)
{
	QVector<BitFieldModel *> *bitFieldsList = new QVector<BitFieldModel *>();
	QDomElement bf = reg.firstChildElement("BitFields").firstChild().toElement();
	while(!bf.isNull()) {
		bitFieldsList->push_back(parseBitField(bf));
		bf = bf.nextSibling().toElement();
	}
	return bitFieldsList;
}

BitFieldModel *XmlTemplateParser::parseBitField(const QDomElement &bitField)
{
	const QString name = childText(bitField, "Name");
	const int width = childText(bitField, "Width").toInt();

	QVector<BitFieldOption *> *options = new QVector<BitFieldOption *>();
	QDomElement bfOption = bitField.firstChildElement("Options").firstChildElement("Option");
	while(!bfOption.isNull()) {
		const QString text = childText(bfOption, "Value");
		const std::optional<uint32_t> value = fieldValue(text, width, name, "option value");
		// an option without a value can't be selected or written; an empty value is reported too
		if(value) {
			options->push_back(new BitFieldOption(*value, childText(bfOption, "Description")));
		} else if(text.trimmed().isEmpty()) {
			qWarning(CAT_REGMAP).noquote()
				<< QString("%1: register %2, bitfield %3: option \"%4\" has no value, ignored")
					   .arg(m_path, m_register, name, childText(bfOption, "Description"));
		}
		bfOption = bfOption.nextSibling().toElement();
	}

	return new BitFieldModel(name, childText(bitField, "Access"),
				 fieldValue(childText(bitField, "DefaultValue"), width, name, "default value"),
				 childText(bitField, "Description"), childText(bitField, "Visibility"), width,
				 childText(bitField, "Notes"), childText(bitField, "BitOffset").toInt(),
				 childText(bitField, "RegOffset").toInt(), childText(bitField, "SliceWidth").toInt(),
				 options);
}
