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

#include "regmap_api.h"

#include <pluginbase/statusbarmanager.h>

using namespace scopy::regmap;

Q_LOGGING_CATEGORY(CAT_REGMAP_API, "RegMap_API")

namespace {
// a template-only device has no read/write on purpose: this is not an error
QString noReadWrite(const QString &device) { return QString("Device %1: no read/write strategy is set").arg(device); }

// "err", "N/R" or a typo must not become 0: the call is skipped and the user is told why
std::optional<uint32_t> parseHexOrWarn(const QString &text, const QString &what, const QString &call)
{
	const std::optional<uint32_t> value = Utils::parseHex(text);
	if(!value) {
		qWarning(CAT_REGMAP_API).noquote()
			<< QString("\"%1\" is not a hex %2, %3 skipped").arg(text, what, call);
		scopy::StatusBarManager::pushMessage(
			QString("Register map: \"%1\" is not a hex %2, %3 skipped").arg(text, what, call));
	}
	return value;
}
} // namespace

RegMap_API::RegMap_API(RegmapPlugin *regMapPlugin)
	: ApiObject()
	, m_regMapPlugin(regMapPlugin)
{}

RegMap_API::~RegMap_API() {}

void RegMap_API::write(const QString &addr, const QString &val)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return;
	}
	if(!devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice()) + ", write ignored";
		return;
	}
	const std::optional<uint32_t> address = parseHexOrWarn(addr, "address", "write");
	if(!address) {
		return;
	}
	const std::optional<uint32_t> value = parseHexOrWarn(val, "value", "write");
	if(!value) {
		return;
	}
	// a real sync call: waits for a busy register, then writes and reads back
	QCoro::waitFor(devRegMap->registerMapValues->writeThenReadWhenIdle(*address, *value));
}

void RegMap_API::writeBitField(const QString &addr, const QString &val)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return;
	}
	if(!devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice()) + ", writeBitField ignored";
		return;
	}
	// a read/write-only device has no bitfields to change
	if(!devRegMap->registerDetailedWidget) {
		qWarning(CAT_REGMAP_API) << "Device" << getDevice() << "has no template, writeBitField ignored";
		return;
	}
	const std::optional<uint32_t> address = parseHexOrWarn(addr, "address", "writeBitField");
	if(!address) {
		return;
	}
	devRegMap->registerController->registerChanged(*address);
	Q_EMIT devRegMap->registerDetailedWidget->bitFieldValueChanged(val);
	write(addr, devRegMap->registerController->regValue->text());
}

QStringList RegMap_API::getAvailableDevicesName()
{
	if(!m_regMapPlugin || !m_regMapPlugin->registerMapTool || !m_regMapPlugin->registerMapTool->deviceList) {
		qWarning(CAT_REGMAP_API) << "Register map tool not initialized";
		return {};
	}
	auto devices = m_regMapPlugin->registerMapTool->deviceList;
	return devices->keys();
}

QString RegMap_API::getDevice() { return m_regMapPlugin->registerMapTool->activeRegisterMap; }

bool RegMap_API::setDevice(QString device)
{
	if(!m_regMapPlugin || !m_regMapPlugin->registerMapTool) {
		qWarning(CAT_REGMAP_API) << "Register map tool not initialized";
		return false;
	}
	m_regMapPlugin->registerMapTool->updateActiveRegisterMap(device);
	QString currentRegMap = m_regMapPlugin->registerMapTool->activeRegisterMap;
	if(currentRegMap == device) {
		return true;
	}
	qWarning(CAT_REGMAP_API) << "Device " << device << " was not set";
	return false;
}

QList<QString> RegMap_API::search(QString searchParam)
{
	QList<uint32_t> resultIndexes;
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return {};
	}
	if(!devRegMap->registerMapTemplate) {
		qWarning(CAT_REGMAP_API) << "Device" << getDevice() << "has no template, nothing to search";
		return {};
	}
	resultIndexes = Search::searchForRegisters(devRegMap->registerMapTemplate->getRegisterList(), searchParam);
	QList<QString> resultList;

	for(int i = 0; i < resultIndexes.size(); i++) {
		resultList.append(QString::number(resultIndexes[i]));
	}
	return resultList;
}

void RegMap_API::readInterval(QString startAddr, QString stopAddr)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return;
	}
	if(!devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice()) + ", readInterval ignored";
		return;
	}
	const std::optional<uint32_t> start = parseHexOrWarn(startAddr, "address", "readInterval");
	const std::optional<uint32_t> stop = parseHexOrWarn(stopAddr, "address", "readInterval");
	if(!start || !stop) {
		return;
	}
	// a real sync call: waits for busy registers, then reads the range in one strategy call
	QCoro::waitFor(devRegMap->registerMapValues->readRange(*start, *stop, true));
}

bool RegMap_API::enableAutoread(bool enable)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return false;
	}
	if(enable && !devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice()) + ", autoread not enabled";
		return false;
	}
	devRegMap->toggleAutoread(enable);
	if(devRegMap->getAutoread() == enable) {
		return true;
	}
	qWarning(CAT_REGMAP_API) << "Autoread was not changed to " << enable;
	return false;
}

bool RegMap_API::isAutoreadEnabled()
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return false;
	}
	return devRegMap->getAutoread();
}

void RegMap_API::registerDump(const QString &filePath)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return;
	}
	if(!devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice()) + ", registerDump ignored";
		return;
	}
	// writes the Ok values read so far
	QCoro::waitFor(devRegMap->registerMapValues->dump(filePath));
}

void RegMap_API::setPath(const QString &filePath)
{
	if(!m_regMapPlugin || !m_regMapPlugin->registerMapTool || !m_regMapPlugin->registerMapTool->settings ||
	   !m_regMapPlugin->registerMapTool->settings->fileBrowser) {
		qWarning(CAT_REGMAP_API) << "Register map settings not initialized";
		return;
	}
	m_regMapPlugin->registerMapTool->settings->fileBrowser->lineEdit()->setText(filePath);
}

void RegMap_API::writeFromFile(const QString &filePath)
{
	if(!m_regMapPlugin || !m_regMapPlugin->registerMapTool || !m_regMapPlugin->registerMapTool->settings ||
	   !m_regMapPlugin->registerMapTool->settings->writeListOfValuesButton) {
		qWarning(CAT_REGMAP_API) << "Register map settings not initialized";
		return;
	}
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return;
	}
	if(!devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice()) + ", writeFromFile ignored";
		return;
	}
	setPath(filePath);
	// a real sync call: every line is written, in file order, in one range and read back
	QCoro::waitFor(devRegMap->registerMapValues->writeFromFile(filePath, true));
}

QString RegMap_API::readRegister(const QString &addr)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return "";
	}
	if(!devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice());
		return noReadWrite(getDevice());
	}
	const std::optional<uint32_t> address = parseHexOrWarn(addr, "address", "readRegister");
	if(!address) {
		return "ERROR: \"" + addr + "\" is not a hex address";
	}
	// a real sync call: returns the value just read, in the value field's format
	const component::RegisterData r = QCoro::waitFor(devRegMap->registerMapValues->readWhenIdle(*address));
	if(r.isOk() && r.value) {
		return Utils::convertToHexa(*r.value, devRegMap->registerWidth());
	}
	if(r.error) {
		return "ERROR: " + RegisterMapValues::errorText(*r.error);
	}
	return "";
}

QString RegMap_API::getValueOfRegister(const QString &addr)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return "";
	}
	if(!devRegMap->hasReadWrite()) {
		qWarning(CAT_REGMAP_API).noquote() << noReadWrite(getDevice());
		return noReadWrite(getDevice());
	}
	const std::optional<uint32_t> address = parseHexOrWarn(addr, "address", "getValueOfRegister");
	if(!address) {
		return "ERROR: \"" + addr + "\" is not a hex address";
	}
	const component::RegisterData *entry = devRegMap->registerMapValues->get(*address);
	if(entry && entry->value) {
		return Utils::convertToHexa(*entry->value, 16);
	}
	// the latest read failed
	if(entry && entry->error) {
		return "ERROR: " + RegisterMapValues::errorText(*entry->error);
	}
	qWarning(CAT_REGMAP_API) << "Value not read";
	return "";
}

DeviceRegisterMap *RegMap_API::getActiveDevRegMap()
{
	if(!m_regMapPlugin || !m_regMapPlugin->registerMapTool || !m_regMapPlugin->registerMapTool->deviceList) {
		return nullptr;
	}
	return m_regMapPlugin->registerMapTool->deviceList->value(m_regMapPlugin->registerMapTool->activeRegisterMap);
}

QStringList RegMap_API::getRegisterInfo(const QString &addr)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap || !devRegMap->registerMapTableWidget || !devRegMap->registerMapTableWidget->registerModels) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return {};
	}
	QStringList regInfo;
	const std::optional<uint32_t> address = parseHexOrWarn(addr, "address", "register info");
	if(!address) {
		return {};
	}
	RegisterModel *regModel = devRegMap->registerMapTableWidget->registerModels->value(*address);
	if(regModel != nullptr) {
		regInfo.append("Name:" + regModel->getName());
		regInfo.append("Address:" + Utils::convertToHexa(regModel->getAddress(), 16));
		regInfo.append("Description:" + regModel->getDescription());
		regInfo.append("Notes:" + regModel->getNotes());
	}
	return regInfo;
}

QStringList RegMap_API::getRegisterBitFieldsInfo(const QString &addr)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap || !devRegMap->registerMapTableWidget || !devRegMap->registerMapTableWidget->registerModels) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return {};
	}
	QStringList bitFieldsDetails;
	const std::optional<uint32_t> address = parseHexOrWarn(addr, "address", "register info");
	if(!address) {
		return {};
	}
	RegisterModel *regModel = devRegMap->registerMapTableWidget->registerModels->value(*address);
	if(!regModel) {
		qWarning(CAT_REGMAP_API) << "Register model not found for address " << addr;
		return {};
	}
	QVector<BitFieldModel *> *bitField = regModel->getBitFields();
	if(!bitField) {
		return {};
	}

	for(BitFieldModel *bf : *bitField) {
		bitFieldsDetails.append("Name:" + bf->getName());
		bitFieldsDetails.append("Description:" + bf->getDescription());
		bitFieldsDetails.append("Notes:" + bf->getNotes());
		bitFieldsDetails.append("Default value:" + Utils::defaultValueText(bf->getDefaultValue(), 16));
		bitFieldsDetails.append(";");
	}
	return bitFieldsDetails;
}

QStringList RegMap_API::getBitFieldInfo(const QString &addr, const QString &bitName)
{
	DeviceRegisterMap *devRegMap = getActiveDevRegMap();
	if(!devRegMap || !devRegMap->registerMapTableWidget || !devRegMap->registerMapTableWidget->registerModels) {
		qWarning(CAT_REGMAP_API) << "No active device register map";
		return {};
	}
	QStringList bitDetails;
	const std::optional<uint32_t> address = parseHexOrWarn(addr, "address", "register info");
	if(!address) {
		return {};
	}
	RegisterModel *regModel = devRegMap->registerMapTableWidget->registerModels->value(*address);
	if(!regModel) {
		qWarning(CAT_REGMAP_API) << "Register model not found for address " << addr;
		return {};
	}
	QVector<BitFieldModel *> *bitField = regModel->getBitFields();
	if(!bitField) {
		return {};
	}

	for(BitFieldModel *bf : *bitField) {
		if(bf->getName() == bitName) {
			bitDetails.append("Name:" + bf->getName());
			bitDetails.append("Description:" + bf->getDescription());
			bitDetails.append("Notes:" + bf->getNotes());
			bitDetails.append("Default value:" + Utils::defaultValueText(bf->getDefaultValue(), 16));
			break;
		}
	}
	return bitDetails;
}
