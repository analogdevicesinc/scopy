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

#include "spacetemplateparser.hpp"

#include "logging_categories.h"
#include "register/bitfield/bitfieldmodel.hpp"
#include "register/bitfield/bitfieldoption.hpp"
#include "register/registermodel.hpp"
#include "registermaptemplate.hpp"

#include <QDomDocument>
#include <QFile>
#include <QRegularExpression>

using namespace scopy::regmap;

namespace {
QString childText(const QDomElement &element, const QString &tag) { return element.firstChildElement(tag).text(); }

// texts .space files use for an empty description
bool isPlaceholder(const QString &text)
{
	static const QStringList placeholders{"Your module description, here.", "Your module documentation, here.",
					      "Your module engineering notes, here."};
	return placeholders.contains(text.trimmed());
}

// line breaks as \n (.space files write them as &#xd;), placeholders dropped
QString cleanText(QString text)
{
	text.replace("\r\n", "\n");
	text.replace('\r', '\n');
	return isPlaceholder(text) ? QString() : text;
}

QString appendNote(const QString &notes, const QString &line) { return notes.isEmpty() ? line : notes + "\n" + line; }

quint64 literal(const QDomElement &element, const QString &tag, quint64 fallback)
{
	const QDomElement child = element.firstChildElement(tag);
	if(child.isNull() || child.text().trimmed().isEmpty()) {
		return fallback;
	}
	const std::optional<quint64> value = SpaceTemplateParser::parseLiteral(child.text());
	if(!value) {
		qWarning(CAT_REGMAP) << "Not a number in <" + tag + ">:" << child.text();
	}
	return value.value_or(fallback);
}

// nullopt when the tag is missing, empty or not a number: the bitfield then has no default
std::optional<quint64> optionalLiteral(const QDomElement &element, const QString &tag)
{
	const QDomElement child = element.firstChildElement(tag);
	if(child.isNull() || child.text().trimmed().isEmpty()) {
		return std::nullopt;
	}
	const std::optional<quint64> value = SpaceTemplateParser::parseLiteral(child.text());
	if(!value) {
		qWarning(CAT_REGMAP) << "Not a number in <" + tag + ">:" << child.text();
	}
	return value;
}

quint64 mask(quint64 width) { return width >= 64 ? ~quint64(0) : (quint64(1) << width) - 1; }
} // namespace

QString SpaceTemplateParser::id() const { return "space"; }

QStringList SpaceTemplateParser::fileSuffixes() const { return {".space"}; }

std::optional<uint32_t> SpaceTemplateParser::toNumber(const QString &text) const
{
	const std::optional<quint64> value = parseLiteral(text);
	if(!value || *value > UINT32_MAX) {
		return std::nullopt;
	}
	return static_cast<uint32_t>(*value);
}

QString SpaceTemplateParser::resourceDir() const { return "regmap-space"; }

std::optional<quint64> SpaceTemplateParser::parseLiteral(const QString &text)
{
	static const QRegularExpression verilog(R"(^(\d*)\s*'\s*[sS]?([hHdDbBoO]?)\s*([0-9a-fA-F_]+)$)");
	static const QRegularExpression hex(R"(^0[xX]([0-9a-fA-F_]+)$)");
	static const QRegularExpression dec(R"(^([0-9_]+)$)");
	const QString t = text.trimmed();
	bool ok = false;
	quint64 value = 0;

	QRegularExpressionMatch m = verilog.match(t);
	if(m.hasMatch()) {
		const QString b = m.captured(2).toLower();
		const int base = b == "h" ? 16 : b == "b" ? 2 : b == "o" ? 8 : 10;
		value = m.captured(3).remove('_').toULongLong(&ok, base);
		if(ok && !m.captured(1).isEmpty()) {
			value &= mask(m.captured(1).toULongLong());
		}
		return ok ? std::optional<quint64>(value) : std::nullopt;
	}
	if((m = hex.match(t)).hasMatch()) {
		value = m.captured(1).remove('_').toULongLong(&ok, 16);
	} else if((m = dec.match(t)).hasMatch()) {
		value = m.captured(1).remove('_').toULongLong(&ok, 10);
	}
	return ok ? std::optional<quint64>(value) : std::nullopt;
}

bool SpaceTemplateParser::parse(const QString &path, RegisterMapTemplate *registerMapTemplate)
{
	QFile f(path);
	if(!f.open(QIODevice::ReadOnly)) {
		qWarning(CAT_REGMAP) << "Error while loading file" << path;
		return false;
	}
	QDomDocument doc;
	if(!doc.setContent(&f)) {
		qWarning(CAT_REGMAP) << "Not a valid .space file" << path;
		return false;
	}
	f.close();

	const QDomElement module = doc.documentElement();
	if(module.tagName() != "Module" || module.attribute("DBSchema") != "SPACE") {
		qWarning(CAT_REGMAP) << "Not a SPACE file" << path;
		return false;
	}
	m_path = path;

	const QDomElement memoryMap = module.firstChildElement("MemoryMap");
	m_bitFields.clear();
	for(QDomElement bf = memoryMap.firstChildElement("BitFields").firstChildElement("BitField"); !bf.isNull();
	    bf = bf.nextSiblingElement("BitField")) {
		m_bitFields.insert(childText(bf, "UID"), bf);
	}

	QList<QDomElement> maps;
	for(QDomElement map = memoryMap.firstChildElement("RegisterMaps").firstChildElement("RegisterMap");
	    !map.isNull(); map = map.nextSiblingElement("RegisterMap")) {
		maps.append(map);
	}

	QMap<uint32_t, RegisterModel *> *regList = new QMap<uint32_t, RegisterModel *>();
	for(const QDomElement &map : std::as_const(maps)) {
		// several maps are one device: the map name tells the registers apart
		const QString mapNote = maps.size() > 1 ? "map: " + childText(map, "Name") : QString();
		const quint64 base = literal(map, "Address", 0);
		for(QDomElement reg = map.firstChildElement("Registers").firstChildElement("Register"); !reg.isNull();
		    reg = reg.nextSiblingElement("Register")) {
			parseRegister(reg, base, mapNote, regList, registerMapTemplate);
		}
	}
	m_bitFields.clear();

	if(regList->isEmpty()) {
		delete regList;
	} else {
		registerMapTemplate->setRegisterList(regList);
	}
	return true;
}

void SpaceTemplateParser::parseRegister(const QDomElement &reg, quint64 mapBase, const QString &mapNote,
					QMap<uint32_t, RegisterModel *> *regList,
					RegisterMapTemplate *registerMapTemplate)
{
	const QString name = childText(reg, "Name");
	const quint64 address = mapBase + literal(reg, "Address", 0);
	const int width = static_cast<int>(literal(reg, "Width", 8));
	QString description = cleanText(childText(reg, "Description"));
	if(description.isEmpty()) {
		description = cleanText(childText(reg, "SWDescription"));
	}
	QString notes = cleanText(childText(reg, "Documentation"));
	if(!mapNote.isEmpty()) {
		notes = appendNote(notes, mapNote);
	}

	struct Instance
	{
		QString name;
		quint64 address;
	};
	QList<Instance> instances;
	if(childText(reg, "ArrayEnabled") == "True") {
		const QString letter = childText(reg, "ArrayLetter").isEmpty() ? "n" : childText(reg, "ArrayLetter");
		const int from = childText(reg, "ArrayFrom").toInt();
		const int to = childText(reg, "ArrayTo").toInt();
		const int by = qMax(1, childText(reg, "ArrayBy").toInt());
		const quint64 stride = childText(reg, "ArrayStride").toULongLong();
		const QString placeholder = "[" + letter + "]";
		int k = 0;
		for(int i = from; i <= to; i += by, k++) {
			QString instanceName = name;
			if(instanceName.contains(placeholder)) {
				instanceName.replace(placeholder, QString::number(i));
			} else {
				instanceName += QString::number(i);
			}
			instances.append({instanceName, address + k * stride});
		}
	} else {
		instances.append({name, address});
	}

	for(const Instance &instance : std::as_const(instances)) {
		const uint32_t addr = static_cast<uint32_t>(instance.address);
		if(regList->contains(addr)) {
			qWarning(CAT_REGMAP) << "Register" << instance.name << "repeats address" << Qt::hex << addr
					     << "in" << m_path << ", skipped";
			continue;
		}
		// "Exists" has no .space element: every listed register exists
		regList->insert(addr,
				new RegisterModel(instance.name, addr, description, true, width, notes,
						  parseBitFields(reg), registerMapTemplate));
	}
}

QVector<BitFieldModel *> *SpaceTemplateParser::parseBitFields(const QDomElement &reg)
{
	QVector<BitFieldModel *> *bitFieldsList = new QVector<BitFieldModel *>();
	for(QDomElement ref = reg.firstChildElement("BitFieldRefs").firstChildElement("BitFieldRef"); !ref.isNull();
	    ref = ref.nextSiblingElement("BitFieldRef")) {
		const QString uid = childText(ref, "BF-UID");
		const auto it = m_bitFields.constFind(uid);
		if(it == m_bitFields.constEnd()) {
			qWarning(CAT_REGMAP) << "Register" << childText(reg, "Name") << "refers to unknown bitfield"
					     << uid << "in" << m_path << ", skipped";
			continue;
		}
		bitFieldsList->push_back(parseBitField(*it, ref));
	}
	return bitFieldsList;
}

BitFieldModel *SpaceTemplateParser::parseBitField(const QDomElement &bitField, const QDomElement &ref)
{
	const quint64 fieldWidth = literal(bitField, "Width", 1);
	const quint64 bitOffset = literal(ref, "BitOffset", 0);
	const quint64 regOffset = literal(ref, "RegOffset", 0);
	const quint64 sliceWidth = literal(ref, "SliceWidth", fieldWidth);
	std::optional<quint64> defaultValue = optionalLiteral(bitField, "DefaultValue");

	QString name = childText(bitField, "Name");
	quint64 width = fieldWidth;
	if(sliceWidth < fieldWidth) {
		// one slice of a split field: shown as its own bitfield
		name += QString("[%1:%2]").arg(bitOffset + sliceWidth - 1).arg(bitOffset);
		width = sliceWidth;
		if(defaultValue) {
			defaultValue = (*defaultValue >> bitOffset) & mask(sliceWidth);
		}
	}

	QString description = cleanText(childText(bitField, "Description"));
	if(description.isEmpty()) {
		description = cleanText(childText(bitField, "SWDescription"));
	}
	QString notes = cleanText(childText(bitField, "Documentation"));
	const QString pageMask = childText(bitField, "PageMask").trimmed();
	if(!pageMask.isEmpty()) {
		notes = appendNote(notes, "paged: " + pageMask);
	}

	QVector<BitFieldOption *> *options = new QVector<BitFieldOption *>();
	for(QDomElement ee = bitField.firstChildElement("EnumElements").firstChildElement("EnumElement"); !ee.isNull();
	    ee = ee.nextSiblingElement("EnumElement")) {
		const QString eName = childText(ee, "Name");
		const QString eDescription = childText(ee, "Description");
		const QString text =
			eDescription.isEmpty() || eDescription == eName ? eName : eName + ": " + eDescription;
		options->push_back(new BitFieldOption(static_cast<uint32_t>(literal(ee, "Value", 0)), text));
	}

	const QString access = childText(bitField, "Access");
	const QString visibility = childText(bitField, "Visibility");
	return new BitFieldModel(
		name, access.isEmpty() ? "R/W" : access,
		defaultValue ? std::optional<uint32_t>(static_cast<uint32_t>(*defaultValue)) : std::nullopt,
		description, visibility.isEmpty() ? "Public" : visibility, static_cast<int>(width), notes,
		static_cast<int>(bitOffset), static_cast<int>(regOffset), static_cast<int>(sliceWidth), options);
}
