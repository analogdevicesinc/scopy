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

#include "register/bitfield/bitfieldmodel.hpp"
#include "register/bitfield/bitfieldoption.hpp"
#include "register/registermodel.hpp"
#include "registermaptemplate.hpp"
#include "templates/registermaptemplateloader.hpp"
#include "templates/spacetemplateparser.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace scopy::regmap;

namespace {
// a default value as text, "none" when the bitfield has no default
QString defaultText(const std::optional<uint32_t> &value) { return value ? QString::number(*value) : "none"; }

// first difference between a template loaded from .space and the same template loaded from XML; empty if none
QString firstDifference(RegisterMapTemplate *space, RegisterMapTemplate *xml)
{
	QMap<uint32_t, RegisterModel *> *s = space->getRegisterList();
	QMap<uint32_t, RegisterModel *> *x = xml->getRegisterList();
	if(!s || !x) {
		return "missing register list";
	}
	if(s->keys() != x->keys()) {
		return QString("register addresses differ: %1 in .space, %2 in XML").arg(s->size()).arg(x->size());
	}
	for(auto it = s->constBegin(); it != s->constEnd(); ++it) {
		const RegisterModel *sr = it.value();
		const RegisterModel *xr = x->value(it.key());
		const QString where = QString("register 0x%1 %2").arg(it.key(), 0, 16).arg(sr->getName());
		if(sr->getName() != xr->getName() || sr->getAddress() != xr->getAddress() ||
		   sr->getDescription() != xr->getDescription() || sr->getWidth() != xr->getWidth() ||
		   sr->getNotes() != xr->getNotes()) {
			return where + ": name, address, description, width or notes differ";
		}
		// XmlTemplateParser never reads <Exists> (always false); every .space register exists
		if(!sr->getExists()) {
			return where + ": should exist";
		}
		const QVector<BitFieldModel *> *sb = sr->getBitFields();
		const QVector<BitFieldModel *> *xb = xr->getBitFields();
		if(sb->size() != xb->size()) {
			return where + QString(": %1 bitfields in .space, %2 in XML").arg(sb->size()).arg(xb->size());
		}
		for(int i = 0; i < sb->size(); i++) {
			const BitFieldModel *a = sb->at(i);
			const BitFieldModel *b = xb->at(i);
			const QString bf = where + " bitfield " + a->getName();
			// the loader's Reserved bitfields set only name, width, offset and description
			if(a->getDescription() == "Reserved" || b->getDescription() == "Reserved") {
				if(a->getName() != b->getName() || a->getWidth() != b->getWidth() ||
				   a->getRegOffset() != b->getRegOffset() ||
				   a->getDescription() != b->getDescription()) {
					return bf + ": Reserved bitfields differ";
				}
				continue;
			}
			if(a->getName() != b->getName() || a->getAccess() != b->getAccess() ||
			   a->getDescription() != b->getDescription() || a->getVisibility() != b->getVisibility() ||
			   a->getWidth() != b->getWidth() || a->getNotes() != b->getNotes() ||
			   a->getBitOffset() != b->getBitOffset() || a->getRegOffset() != b->getRegOffset() ||
			   a->getSliceWidth() != b->getSliceWidth()) {
				return bf + ": text, width or offsets differ";
			}
			if(a->getDefaultValue() != b->getDefaultValue()) {
				return bf +
					QString(": default %1 in .space, %2 in XML")
						.arg(defaultText(a->getDefaultValue()))
						.arg(defaultText(b->getDefaultValue()));
			}
			const int so = a->getOptions() ? a->getOptions()->size() : 0;
			const int xo = b->getOptions() ? b->getOptions()->size() : 0;
			if(so != xo) {
				return bf + QString(": %1 options in .space, %2 in XML").arg(so).arg(xo);
			}
			for(int j = 0; j < so; j++) {
				const BitFieldOption *oa = a->getOptions()->at(j);
				const BitFieldOption *ob = b->getOptions()->at(j);
				if(oa->getDescription() != ob->getDescription() || oa->getValue() != ob->getValue()) {
					return bf + QString(": option %1 differs").arg(j);
				}
			}
		}
	}
	return {};
}

QString bitField(const QString &uid, const QString &name, const QString &width, const QString &defaultValue,
		 const QString &extra = QString())
{
	return QString("<BitField><Name>%1</Name><UID>%2</UID><Access>R/W</Access><DefaultValue>%3</DefaultValue>"
		       "<Visibility>Public</Visibility><Width>%4</Width>%5</BitField>")
		.arg(name, uid, defaultValue, width, extra);
}

QString ref(const QString &uid, int bitOffset, int regOffset, int sliceWidth)
{
	return QString("<BitFieldRef><BF-UID>%1</BF-UID><BitOffset>'d%2</BitOffset><RegOffset>'d%3</RegOffset>"
		       "<SliceWidth>'d%4</SliceWidth></BitFieldRef>")
		.arg(uid)
		.arg(bitOffset)
		.arg(regOffset)
		.arg(sliceWidth);
}

QString reg(const QString &name, const QString &address, int width, const QString &refs,
	    const QString &extra = QString())
{
	return QString("<Register><Name>%1</Name><Address>%2</Address>%3<Width>'d%4</Width>"
		       "<BitFieldRefs>%5</BitFieldRefs></Register>")
		.arg(name, address, extra)
		.arg(width)
		.arg(refs);
}

QString map(const QString &name, const QString &base, const QString &regs)
{
	return QString("<RegisterMap><Name>%1</Name><Address>%2</Address><Registers>%3</Registers></RegisterMap>")
		.arg(name, base, regs);
}

QByteArray spaceFile(const QString &bitFields, const QString &maps)
{
	return QString("<?xml version='1.0' encoding='UTF-8'?>\n<Module FullPathNames=\"False\" DBSchema=\"SPACE\" "
		       "DBVersion=\"4.2\"><Properties><HardwareName>test</HardwareName></Properties><MemoryMap>"
		       "<BitFields>%1</BitFields><RegisterMaps>%2</RegisterMaps></MemoryMap></Module>\n")
		.arg(bitFields, maps)
		.toUtf8();
}

const BitFieldModel *findBitField(const RegisterModel *reg, const QString &name)
{
	for(const BitFieldModel *bf : *reg->getBitFields()) {
		if(bf->getName() == name) {
			return bf;
		}
	}
	return nullptr;
}
} // namespace

class TstSpaceTemplateParser : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void init();
	void cleanup();

	void literals_data();
	void literals();
	void splitField();
	void wideDefault();
	void arrayRegister();
	void mapBase();
	void enumsAndText();
	void notSpaceIsAnError();
	void templateLocations();
	void sampleFilesSameAsConvertedXml();

private:
	RegisterMapTemplate *load(const QString &path, QString *error = nullptr);
	RegisterMapTemplate *loadContent(const QByteArray &content, QString *error = nullptr);

	QTemporaryDir *m_dir = nullptr;
};

void TstSpaceTemplateParser::init() { m_dir = new QTemporaryDir(); }

void TstSpaceTemplateParser::cleanup()
{
	delete m_dir;
	m_dir = nullptr;
}

RegisterMapTemplate *TstSpaceTemplateParser::load(const QString &path, QString *error)
{
	RegisterMapTemplate *tmpl = new RegisterMapTemplate(this);
	if(!RegisterMapTemplateLoader::load(path, tmpl, error)) {
		delete tmpl;
		return nullptr;
	}
	return tmpl;
}

RegisterMapTemplate *TstSpaceTemplateParser::loadContent(const QByteArray &content, QString *error)
{
	const QString path = m_dir->filePath("test.space");
	QFile file(path);
	if(file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		file.write(content);
	}
	file.close();
	return load(path, error);
}

void TstSpaceTemplateParser::literals_data()
{
	QTest::addColumn<QString>("text");
	QTest::addColumn<bool>("valid");
	QTest::addColumn<quint64>("value");
	QTest::newRow("hex") << "'h1F" << true << quint64(31);
	QTest::newRow("decimal") << "'d16" << true << quint64(16);
	QTest::newRow("binary") << "'b101" << true << quint64(5);
	QTest::newRow("octal") << "'o17" << true << quint64(15);
	QTest::newRow("sized hex") << "8'h0A" << true << quint64(10);
	QTest::newRow("sized binary") << "1'b1" << true << quint64(1);
	QTest::newRow("no base is decimal") << "'0" << true << quint64(0);
	QTest::newRow("underscores") << "'h7FF_FF" << true << quint64(0x7FFFF);
	QTest::newRow("size cuts the value") << "4'hFF" << true << quint64(15);
	QTest::newRow("64 bit") << "'hFFFF_FFFF_FFFF_FFFF" << true << ~quint64(0);
	QTest::newRow("plain decimal") << "16" << true << quint64(16);
	QTest::newRow("plain hex") << "0x1F" << true << quint64(31);
	QTest::newRow("spaces around") << " 'h10 " << true << quint64(16);
	QTest::newRow("empty") << "" << false << quint64(0);
	QTest::newRow("text") << "abc" << false << quint64(0);
	QTest::newRow("unknown bits") << "'hxx" << false << quint64(0);
}

void TstSpaceTemplateParser::literals()
{
	QFETCH(QString, text);
	QFETCH(bool, valid);
	QFETCH(quint64, value);
	const std::optional<quint64> parsed = SpaceTemplateParser::parseLiteral(text);
	QCOMPARE(parsed.has_value(), valid);
	if(valid) {
		QCOMPARE(*parsed, value);
	}
}

void TstSpaceTemplateParser::splitField()
{
	// a 12 bit field: bits 7:0 in register 0x32, bits 11:8 in register 0x33
	const QByteArray content = spaceFile(
		bitField("u1", "LMFC", "'d12", "'hABC"),
		map("m", "'h0",
		    reg("LMFC_LSB", "'h32", 8, ref("u1", 0, 0, 8)) + reg("LMFC_MSB", "'h33", 8, ref("u1", 8, 0, 4))));
	QString error;
	RegisterMapTemplate *tmpl = loadContent(content, &error);
	QVERIFY2(tmpl, qPrintable(error));

	const BitFieldModel *low = findBitField(tmpl->getRegisterList()->value(0x32), "LMFC[7:0]");
	QVERIFY(low);
	QCOMPARE(low->getWidth(), 8);
	QCOMPARE(low->getSliceWidth(), 8);
	QVERIFY(low->getDefaultValue());
	QCOMPARE(*low->getDefaultValue(), 0xBCu);

	const BitFieldModel *high = findBitField(tmpl->getRegisterList()->value(0x33), "LMFC[11:8]");
	QVERIFY(high);
	QCOMPARE(high->getWidth(), 4);
	QCOMPARE(high->getBitOffset(), 8);
	QCOMPARE(high->getRegOffset(), 0);
	QVERIFY(high->getDefaultValue());
	QCOMPARE(*high->getDefaultValue(), 0xAu);
}

void TstSpaceTemplateParser::wideDefault()
{
	// a 48 bit default over six 8 bit registers: each slice gets its own byte
	QString regs;
	for(int i = 0; i < 6; i++) {
		regs += reg(QString("FTW%1").arg(i), QString("'h%1").arg(0x10 + i, 0, 16), 8, ref("u1", 8 * i, 0, 8));
	}
	QString error;
	RegisterMapTemplate *tmpl = loadContent(
		spaceFile(bitField("u1", "FTW", "'d48", "48'h1234_5678_9ABC"), map("m", "'h0", regs)), &error);
	QVERIFY2(tmpl, qPrintable(error));
	const QList<uint32_t> expected{0xBC, 0x9A, 0x78, 0x56, 0x34, 0x12};
	for(int i = 0; i < 6; i++) {
		const QString name = QString("FTW[%1:%2]").arg(8 * i + 7).arg(8 * i);
		const BitFieldModel *bf = findBitField(tmpl->getRegisterList()->value(0x10 + i), name);
		QVERIFY2(bf, qPrintable(name));
		QVERIFY(bf->getDefaultValue());
		QCOMPARE(*bf->getDefaultValue(), expected[i]);
	}
}

void TstSpaceTemplateParser::arrayRegister()
{
	const QString array = "<ArrayEnabled>True</ArrayEnabled><ArrayLetter>n</ArrayLetter><ArrayFrom>0</ArrayFrom>"
			      "<ArrayTo>3</ArrayTo><ArrayBy>1</ArrayBy><ArrayStride>4</ArrayStride>";
	QString error;
	RegisterMapTemplate *tmpl =
		loadContent(spaceFile(bitField("u1", "count", "'d32", "'h0"),
				      map("m", "'h0", reg("STATUS_GT[n]", "'h10", 32, ref("u1", 0, 0, 32), array))),
			    &error);
	QVERIFY2(tmpl, qPrintable(error));
	QCOMPARE(tmpl->getRegisterList()->keys(), (QList<uint32_t>{0x10, 0x14, 0x18, 0x1C}));
	for(int i = 0; i < 4; i++) {
		const RegisterModel *r = tmpl->getRegisterList()->value(0x10 + 4 * i);
		QCOMPARE(r->getName(), QString("STATUS_GT%1").arg(i));
		QCOMPARE(r->getBitFields()->size(), 1);
		QCOMPARE(r->getBitFields()->at(0)->getName(), QString("count"));
	}
}

void TstSpaceTemplateParser::mapBase()
{
	// the same register address in two maps: the map base tells them apart
	QString error;
	RegisterMapTemplate *tmpl =
		loadContent(spaceFile(bitField("u1", "a", "'d8", "'h0") + bitField("u2", "b", "'d8", "'h0"),
				      map("base", "'h0", reg("A", "'h5", 8, ref("u1", 0, 0, 8))) +
					      map("jesd", "'h300", reg("B", "'h5", 8, ref("u2", 0, 0, 8)))),
			    &error);
	QVERIFY2(tmpl, qPrintable(error));
	QCOMPARE(tmpl->getRegisterList()->keys(), (QList<uint32_t>{0x5, 0x305}));
	QCOMPARE(tmpl->getRegisterList()->value(0x5)->getNotes(), QString("map: base"));
	QCOMPARE(tmpl->getRegisterList()->value(0x305)->getNotes(), QString("map: jesd"));

	// one map: no map note
	RegisterMapTemplate *single = loadContent(spaceFile(bitField("u1", "a", "'d8", "'h0"),
							    map("only", "'h0", reg("A", "'h5", 8, ref("u1", 0, 0, 8)))),
						  &error);
	QVERIFY2(single, qPrintable(error));
	QCOMPARE(single->getRegisterList()->value(0x5)->getNotes(), QString());
}

void TstSpaceTemplateParser::enumsAndText()
{
	const QString enums =
		"<SWDescription>sw description</SWDescription>"
		"<Documentation>line 1&#xd;\nline 2</Documentation><PageMask>M1</PageMask>"
		"<EnumElements>"
		"<EnumElement><Name>OFF</Name><Description>OFF</Description><Value>1'b0</Value></EnumElement>"
		"<EnumElement><Name>ON</Name><Description>Turn on</Description><Value>'d10</Value></EnumElement>"
		"</EnumElements>";
	const QString regText = "<Description>Your module description, here.</Description>"
				"<SWDescription>register sw description</SWDescription>";
	QString error;
	RegisterMapTemplate *tmpl =
		loadContent(spaceFile(bitField("u1", "MODE", "'d4", "'d10", enums),
				      map("m", "'h0", reg("CFG", "'h1", 8, ref("u1", 0, 0, 4), regText))),
			    &error);
	QVERIFY2(tmpl, qPrintable(error));
	const RegisterModel *r = tmpl->getRegisterList()->value(0x1);
	QCOMPARE(r->getDescription(), QString("register sw description"));
	QVERIFY(r->getExists());

	const BitFieldModel *bf = findBitField(r, "MODE");
	QVERIFY(bf);
	QVERIFY(bf->getDefaultValue());
	QCOMPARE(*bf->getDefaultValue(), 10u);
	QCOMPARE(bf->getDescription(), QString("sw description"));
	QCOMPARE(bf->getNotes(), QString("line 1\nline 2\npaged: M1"));
	QCOMPARE(bf->getOptions()->size(), 2);
	QCOMPARE(bf->getOptions()->at(0)->getDescription(), QString("OFF"));
	QCOMPARE(bf->getOptions()->at(0)->getValue(), 0u);
	QCOMPARE(bf->getOptions()->at(1)->getDescription(), QString("ON: Turn on"));
	QCOMPARE(bf->getOptions()->at(1)->getValue(), 10u);
}

void TstSpaceTemplateParser::notSpaceIsAnError()
{
	QString error;
	QVERIFY(!loadContent("<Module DBSchema=\"OTHER\"></Module>", &error));
	QVERIFY2(error.contains("could not be loaded"), qPrintable(error));
	QVERIFY(!loadContent("<dev><Register></Register></dev>", &error));
	QVERIFY(!loadContent("this is <not xml", &error));

	// a SPACE file without registers is an empty template
	error.clear();
	QVERIFY(!loadContent(spaceFile("", ""), &error));
	QVERIFY2(error.startsWith("The template provided is empty"), qPrintable(error));
}

void TstSpaceTemplateParser::templateLocations()
{
	// each format is looked up in its own folder, for its own files only
	QMap<QString, QStringList> found;
	for(const RegisterMapTemplateLoader::TemplateLocation &location :
	    RegisterMapTemplateLoader::templateLocations()) {
		found[location.resourceDir].append(location.patterns);
	}
	QCOMPARE(found.value("regmap-xml"), QStringList{"*.xml"});
	QCOMPARE(found.value("regmap-space"), QStringList{"*.space"});
}

void TstSpaceTemplateParser::sampleFilesSameAsConvertedXml()
{
	// local only: SCOPY_SPACE_SAMPLES is a folder of .space files that aren't part of the repo; every .space file
	// in it (and its subfolders) must load the same as its XML made by tools/regmap-converters/space2xml.py
	const QString samples = qEnvironmentVariable("SCOPY_SPACE_SAMPLES");
	if(samples.isEmpty()) {
		QSKIP("SCOPY_SPACE_SAMPLES not set");
	}
	const QString python = QStandardPaths::findExecutable("python3");
	if(python.isEmpty()) {
		QSKIP("python3 not found");
	}
	int checked = 0;
	QDirIterator it(samples, {"*.space"}, QDir::Files, QDirIterator::Subdirectories);
	while(it.hasNext()) {
		const QString spacePath = it.next();
		const QString fileName = QFileInfo(spacePath).fileName();
		const QString xmlPath = m_dir->filePath(QString("sample%1.xml").arg(checked));
		QProcess converter;
		converter.start(python, {CONVERTERS_DIR "/space2xml.py", spacePath, xmlPath});
		QVERIFY(converter.waitForFinished(120000));
		QVERIFY2(converter.exitCode() == 0, converter.readAllStandardError().constData());

		QString error;
		RegisterMapTemplate *space = load(spacePath, &error);
		QVERIFY2(space, qPrintable(fileName + ": " + error));
		RegisterMapTemplate *xml = load(xmlPath, &error);
		QVERIFY2(xml, qPrintable(fileName + ": " + error));
		const QString difference = firstDifference(space, xml);
		QVERIFY2(difference.isEmpty(), qPrintable(fileName + ": " + difference));
		checked++;
	}
	QVERIFY2(checked > 0, "no .space file found under SCOPY_SPACE_SAMPLES");
	qInfo() << checked << "sample .space files checked";
}

QTEST_MAIN(TstSpaceTemplateParser)
#include "tst_spacetemplateparser.moc"
