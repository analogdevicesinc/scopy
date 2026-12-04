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

#include "deviceregistermap.hpp"
#include "registercontroller.hpp"
#include "registermaptemplate.hpp"
#include "registermaptool.hpp"
#include "registermapvalues.hpp"
#include "search.hpp"
#include "templates/registermaptemplateloader.hpp"

#include <QComboBox>
#include <QFile>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QTest>
#include <smallOnOffSwitch.h>
#include <widgets/toolbuttons.h>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::regmap;

namespace {
// one register with an option bitfield (combo box), a 1 bit field (switch) and a wide field (line edit)
const char *VALID_TEMPLATE = R"(<dev>
	<Register>
		<Name>CONFIG</Name>
		<Address>0x0000</Address>
		<Description>Configuration</Description>
		<Exists>True</Exists>
		<Width>8</Width>
		<Notes></Notes>
		<BitFields>
		<BitField>
			<Name>MODE</Name>
			<Access>R/W</Access>
			<DefaultValue>0</DefaultValue>
			<Description>Mode</Description>
			<Visibility>Public</Visibility>
			<Width>2</Width>
			<Notes></Notes>
			<BitOffset>0</BitOffset>
			<RegOffset>0</RegOffset>
			<SliceWidth>2</SliceWidth>
			<Options>
				<Option><Description>Off</Description><Value>0</Value></Option>
				<Option><Description>On</Description><Value>1</Value></Option>
			</Options>
		</BitField>
		<BitField>
			<Name>ENABLE</Name>
			<Access>R/W</Access>
			<DefaultValue>0</DefaultValue>
			<Description>Enable</Description>
			<Visibility>Public</Visibility>
			<Width>1</Width>
			<Notes></Notes>
			<BitOffset>0</BitOffset>
			<RegOffset>2</RegOffset>
			<SliceWidth>1</SliceWidth>
		</BitField>
		<BitField>
			<Name>GAIN</Name>
			<Access>R/W</Access>
			<DefaultValue>0</DefaultValue>
			<Description>Gain</Description>
			<Visibility>Public</Visibility>
			<Width>5</Width>
			<Notes></Notes>
			<BitOffset>0</BitOffset>
			<RegOffset>3</RegOffset>
			<SliceWidth>5</SliceWidth>
		</BitField>
		</BitFields>
	</Register>
</dev>
)";

// a device that answers every read with 0 and accepts every write
class FakeReadStrategy : public IRegisterReadStrategy
{
public:
	QCoro::Task<RegisterData> read(RegisterData data) override { co_return RegisterData::ok(data.address, 0); }
	QCoro::Task<QVector<RegisterData>> readRange(QVector<RegisterData> data) override
	{
		QVector<RegisterData> results;
		for(const RegisterData &d : data) {
			results.append(RegisterData::ok(d.address, 0));
		}
		co_return results;
	}
};

class FakeWriteStrategy : public IRegisterWriteStrategy
{
public:
	QCoro::Task<RegisterData> write(RegisterData data) override { co_return data; }
	QCoro::Task<QVector<RegisterData>> writeRange(QVector<RegisterData> data) override { co_return data; }
};

// the bitfield editors the user can see: combo boxes, switches and line edits outside the read/write row
QList<QWidget *> visibleEditors(QWidget *map)
{
	QList<QWidget *> editors;
	RegisterController *controller = map->findChild<RegisterController *>();
	const QList<QWidget *> all = map->findChildren<QWidget *>();
	for(QWidget *w : all) {
		const bool editor = qobject_cast<QComboBox *>(w) || qobject_cast<QLineEdit *>(w) ||
			qobject_cast<SmallOnOffSwitch *>(w);
		if(editor && w->isVisibleTo(map) && !(controller && controller->isAncestorOf(w))) {
			editors.append(w);
		}
	}
	return editors;
}
} // namespace

class TstTemplateOnly : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void init();
	void cleanup();

	void emptyTemplateIsAnError();
	void invalidTemplateIsAnError();
	void unknownFileTypeIsAnError();
	void templateOnlyHasNoReadWrite();
	void templateOnlyBitfieldsAreReadOnly();
	void readWriteBitfieldsCanBeEdited();
	void gearFollowsTheActiveDevice();
	void mapDestroyedBeforeTheEventLoop();
	void removeAndClearDevices();
	void searchIgnoresCase();

private:
	QString writeFile(const QString &name, const QByteArray &content);
	RegisterMapTemplate *loadValid();

	QTemporaryDir *m_dir = nullptr;
	FakeReadStrategy m_reader;
	FakeWriteStrategy m_writer;
};

void TstTemplateOnly::init() { m_dir = new QTemporaryDir(); }

void TstTemplateOnly::cleanup()
{
	delete m_dir;
	m_dir = nullptr;
}

QString TstTemplateOnly::writeFile(const QString &name, const QByteArray &content)
{
	const QString path = m_dir->filePath(name);
	QFile file(path);
	if(file.open(QIODevice::WriteOnly)) {
		file.write(content);
	}
	return path;
}

RegisterMapTemplate *TstTemplateOnly::loadValid()
{
	RegisterMapTemplate *tmpl = new RegisterMapTemplate();
	if(!RegisterMapTemplateLoader::load(writeFile("dev.xml", VALID_TEMPLATE), tmpl)) {
		delete tmpl;
		return nullptr;
	}
	return tmpl;
}

void TstTemplateOnly::emptyTemplateIsAnError()
{
	RegisterMapTemplate tmpl;
	QString error;
	QVERIFY(!RegisterMapTemplateLoader::load(writeFile("empty.xml", "<dev></dev>"), &tmpl, &error));
	QVERIFY2(error.startsWith("The template provided is empty"), qPrintable(error));
}

void TstTemplateOnly::invalidTemplateIsAnError()
{
	RegisterMapTemplate tmpl;
	QString error;
	QVERIFY(!RegisterMapTemplateLoader::load(writeFile("broken.xml", "this is <not xml"), &tmpl, &error));
	QVERIFY2(error.contains("could not be loaded"), qPrintable(error));

	error.clear();
	QVERIFY(!RegisterMapTemplateLoader::load(m_dir->filePath("missing.xml"), &tmpl, &error));
	QVERIFY2(error.contains("could not be loaded"), qPrintable(error));
}

void TstTemplateOnly::unknownFileTypeIsAnError()
{
	RegisterMapTemplate tmpl;
	QString error;
	QVERIFY(!RegisterMapTemplateLoader::load(writeFile("dev.json", "{}"), &tmpl, &error));
	QVERIFY2(error.contains("no parser"), qPrintable(error));
}

void TstTemplateOnly::templateOnlyHasNoReadWrite()
{
	RegisterMapTemplate *tmpl = loadValid();
	QVERIFY(tmpl);
	DeviceRegisterMap map(tmpl, nullptr);
	tmpl->setParent(&map);

	QVERIFY(map.hasTemplate());
	QVERIFY(!map.hasReadWrite());
	// the Address / Read / Value / Write row isn't shown
	RegisterController *controller = map.findChild<RegisterController *>();
	QVERIFY(controller);
	QVERIFY(!controller->isVisibleTo(&map));
}

void TstTemplateOnly::templateOnlyBitfieldsAreReadOnly()
{
	RegisterMapTemplate *tmpl = loadValid();
	QVERIFY(tmpl);
	DeviceRegisterMap map(tmpl, nullptr);
	tmpl->setParent(&map);

	const QList<QWidget *> editors = visibleEditors(&map);
	// the combo box, the switch and the line edit of the three bitfields
	QVERIFY(editors.size() >= 3);
	for(QWidget *w : editors) {
		QVERIFY2(!w->isEnabled(), w->metaObject()->className());
	}
}

void TstTemplateOnly::readWriteBitfieldsCanBeEdited()
{
	RegisterMapTemplate *tmpl = loadValid();
	QVERIFY(tmpl);
	RegisterMapValues *values = new RegisterMapValues(&m_reader, &m_writer, "dev");
	DeviceRegisterMap map(tmpl, values);
	tmpl->setParent(&map);
	values->setParent(&map);

	QVERIFY(map.hasReadWrite());
	RegisterController *controller = map.findChild<RegisterController *>();
	QVERIFY(controller && controller->isVisibleTo(&map));
	const QList<QWidget *> editors = visibleEditors(&map);
	QVERIFY(editors.size() >= 3);
	for(QWidget *w : editors) {
		QVERIFY2(w->isEnabled(), w->metaObject()->className());
	}
}

void TstTemplateOnly::gearFollowsTheActiveDevice()
{
	RegisterMapTool tool;
	GearBtn *gear = tool.findChild<GearBtn *>();
	QVERIFY(gear);
	// an empty tool has nothing to read or write
	QVERIFY(!gear->isEnabled());

	tool.addDevice("template-only", loadValid(), nullptr);
	QVERIFY(!gear->isEnabled());
	QVERIFY(!gear->isChecked());

	tool.addDevice("read-write", loadValid(), new RegisterMapValues(&m_reader, &m_writer, "read-write"));
	// the first device stays active
	QVERIFY(!gear->isEnabled());

	tool.removeDevice("template-only");
	QVERIFY(gear->isEnabled());

	tool.removeDevice("read-write");
	QVERIFY(!gear->isEnabled());
}

void TstTemplateOnly::mapDestroyedBeforeTheEventLoop()
{
	// the table fills its rows from the event loop; destroying it before that freed an uninitialised pointer
	for(int i = 0; i < 3; i++) {
		RegisterMapTemplate *tmpl = loadValid();
		QVERIFY(tmpl);
		DeviceRegisterMap *map = new DeviceRegisterMap(tmpl, nullptr);
		tmpl->setParent(map);
		delete map;
	}
}

void TstTemplateOnly::removeAndClearDevices()
{
	// what clearToolConfiguration(device) and clearToolConfiguration() do; a reconfigure is remove, then add
	RegisterMapTool tool;
	tool.addDevice("a", loadValid(), nullptr);
	tool.addDevice("b", loadValid(), new RegisterMapValues(&m_reader, &m_writer, "b"));
	tool.addDevice("c", nullptr, new RegisterMapValues(&m_reader, &m_writer, "c"));
	QCOMPARE(tool.deviceCount(), 3);

	// one device goes, the others stay
	QVERIFY(tool.removeDevice("b"));
	QCOMPARE(tool.deviceCount(), 2);
	QVERIFY(tool.hasDevice("a"));
	QVERIFY(!tool.hasDevice("b"));
	QVERIFY(tool.hasDevice("c"));
	QVERIFY(!tool.removeDevice("b"));

	// replaced: same name, new configuration
	QVERIFY(tool.removeDevice("a"));
	tool.addDevice("a", nullptr, new RegisterMapValues(&m_reader, &m_writer, "a"));
	QCOMPARE(tool.deviceCount(), 2);

	tool.clear();
	QCOMPARE(tool.deviceCount(), 0);
	QVERIFY(!tool.hasDevice("a"));
	QVERIFY(!tool.hasDevice("c"));
}

void TstTemplateOnly::searchIgnoresCase()
{
	RegisterMapTemplate *tmpl = loadValid();
	QVERIFY(tmpl);
	const QList<uint32_t> expected{0x0};
	// register name, register description, bitfield name, bitfield description
	for(const QString &text : {"CONFIG", "config", "Configuration", "MODE", "mode", "Gain", "GAIN"}) {
		QCOMPARE(Search::searchForRegisters(tmpl->getRegisterList(), text), expected);
	}
	QVERIFY(Search::searchForRegisters(tmpl->getRegisterList(), "NOT_THERE").isEmpty());
	delete tmpl;
}

QTEST_MAIN(TstTemplateOnly)
#include "tst_templateonly.moc"
