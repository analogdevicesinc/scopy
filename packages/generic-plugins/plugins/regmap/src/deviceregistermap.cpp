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

#include "deviceregistermap.hpp"

#include <QSplitter>

#include "dynamicWidget.h"
#include "logging_categories.h"

#include <QLineEdit>
#include <QPushButton>
#include <qboxlayout.h>
#include <qcheckbox.h>
#include <stylehelper.h>
#include <toolbuttons.h>
#include <utils.h>
#include "register/registerdetailedwidget.hpp"
#include "register/registermodel.hpp"
#include "registercontroller.hpp"
#include "registermaptemplate.hpp"
#include "registermapvalues.hpp"
#include "regmapstylehelper.hpp"
#include "search.hpp"
#include "utils.hpp"

#include <QLineEdit>
#include <QPushButton>
#include <qboxlayout.h>
#include <qcheckbox.h>
#include <style.h>

#include <src/recyclerview/registermaptable.hpp>
#include <utils.h>

#include "style_properties.h"

using namespace scopy;
using namespace regmap;

DeviceRegisterMap::DeviceRegisterMap(RegisterMapTemplate *registerMapTemplate, RegisterMapValues *registerMapValues,
				     QWidget *parent)
	: QWidget(parent)
	, registerMapValues(registerMapValues)
	, registerMapTemplate(registerMapTemplate)
{
	layout = new QVBoxLayout(this);
	Utils::removeLayoutMargins(layout);
	setLayout(layout);

	tool = new ToolTemplate(this);
	Utils::removeLayoutMargins(tool->layout());
	tool->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	tool->topContainerMenuControl()->hide();
	layout->addWidget(tool);

	Style::setBackgroundColor(this, Style::getAttribute(json::theme::interactive_secondary_disabled));

	initSettings();

	registerController = new RegisterController(this);
	Style::setStyle(registerController, style::properties::regmap::registercontroller, true, true);

	QWidget *controllerWidget = new QWidget(this);
	QHBoxLayout *controllerLayout = new QHBoxLayout(controllerWidget);
	Utils::removeLayoutMargins(controllerLayout);
	controllerLayout->setSpacing(0);

	if(registerMapTemplate) {
		registerController->setHasMap(true);

		// the table above, the read/write row and the bitfield details below; the handle resizes the table
		// and the details, the row keeps its height
		splitter = new QSplitter(Qt::Vertical, this);
		splitter->setChildrenCollapsible(false);
		tool->addWidgetToCentralContainerHelper(splitter);

		QWidget *registerMapTable = new QWidget(splitter);
		QVBoxLayout *registerMapTableLayout = new QVBoxLayout(registerMapTable);
		registerMapTableLayout->setContentsMargins(0, 0, 0, 0);
		registerMapTableLayout->setSpacing(0);
		Utils::removeLayoutMargins(registerMapTableLayout);
		registerMapTable->setLayout(registerMapTableLayout);
		splitter->addWidget(registerMapTable);

		QWidget *tableHeadWidget = new QWidget(this);
		QHBoxLayout *tableHeadWidgetLayout = new QHBoxLayout(tableHeadWidget);
		tableHeadWidgetLayout->setSpacing(4);
		tableHeadWidgetLayout->setContentsMargins(2, 2, 2, 2);
		tableHeadWidget->setLayout(tableHeadWidgetLayout);

		QWidget *registerTableHead = new QWidget(tableHeadWidget);
		Style::setBackgroundColor(registerTableHead,
					  Style::getAttribute(json::theme::interactive_secondary_disabled));

		QHBoxLayout *registerTableHeadLayout = new QHBoxLayout(registerTableHead);
		registerTableHeadLayout->setSpacing(0);
		registerTableHead->setLayout(registerTableHeadLayout);

		QLabel *registerTableHeadName = new QLabel("Register", registerTableHead);
		registerTableHeadLayout->addWidget(registerTableHeadName);
		registerTableHead->setFixedWidth(180);

		QWidget *colBitCount = new QWidget(tableHeadWidget);
		Style::setBackgroundColor(colBitCount,
					  Style::getAttribute(json::theme::interactive_secondary_disabled));

		QHBoxLayout *tableHead = new QHBoxLayout(colBitCount);
		colBitCount->setLayout(tableHead);

		for(int i = registerMapTemplate->bitsPerRow() - 1; i >= 0; i--) {
			tableHead->addWidget(new QLabel("Bit" + QString::number(i)), 1);
		}

		tableHeadWidgetLayout->addWidget(registerTableHead, 1);
		tableHeadWidgetLayout->addWidget(colBitCount, 8);
		registerMapTableLayout->addWidget(tableHeadWidget);

		registerMapTableWidget = new RegisterMapTable(registerMapTemplate->getRegisterList(), this);
		registerMapTableWidget->setValues(registerMapValues);
		registerMapTable->setProperty("tutorial_name", "REGISTER_MAP");

		QWidget *aux = registerMapTableWidget->getWidget();
		if(aux) {
			registerMapTableLayout->addWidget(aux);
		}

		QObject::connect(registerMapTableWidget, &RegisterMapTable::registerSelected, this,
				 [this, registerMapTemplate](uint32_t address) {
					 registerController->blockSignals(true);
					 registerMapTableWidget->setRegisterSelected(address);
					 registerChanged(registerMapTemplate->getRegisterTemplate(address));
					 registerController->blockSignals(false);
					 if(autoread && this->registerMapValues) {
						 this->registerMapValues->read(address);
					 }
				 });

		QObject::connect(registerController, &RegisterController::registerAddressChanged, this,
				 [this, registerMapTemplate](uint32_t address) {
					 registerChanged(registerMapTemplate->getRegisterTemplate(address));
					 registerMapTableWidget->scrollTo(address);
					 if(autoread && this->registerMapValues) {
						 this->registerMapValues->read(address);
					 }
				 });
	}

	if(registerMapValues) {
		// the returned tasks are dropped: the results reach the UI through the values' signals
		QObject::connect(registerController, &RegisterController::requestRead, registerMapValues,
				 [registerMapValues](uint32_t address) { registerMapValues->read(address); });
		QObject::connect(registerController, &RegisterController::requestWrite, registerMapValues,
				 [registerMapValues](uint32_t address, uint32_t value) {
					 registerMapValues->writeThenRead(address, value);
				 });
		// the Read / Write buttons follow the pending state of the selected register
		QObject::connect(registerMapValues, &RegisterMapValues::pendingChanged, this,
				 [this](QList<uint32_t> addresses, bool pending) {
					 if(addresses.contains(selectedAddress())) {
						 registerController->setBusy(pending);
					 }
				 });
		QObject::connect(registerController, &RegisterController::registerAddressChanged, this,
				 [this](uint32_t address) {
					 registerController->setBusy(this->registerMapValues->isPending(address));
				 });
		// one signal per strategy result: a range refreshes the table once
		QObject::connect(registerMapValues, &RegisterMapValues::dataChanged, this,
				 [this](QList<uint32_t> addresses) {
					 for(uint32_t address : addresses) {
						 showRegisterData(address);
					 }
				 });
	}

	if(splitter) {
		QWidget *bottomPane = new QWidget(splitter);
		QVBoxLayout *bottomPaneLayout = new QVBoxLayout(bottomPane);
		Utils::removeLayoutMargins(bottomPaneLayout);
		bottomPaneLayout->setSpacing(0);
		controllerWidget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
		bottomPaneLayout->addWidget(controllerWidget);

		detailsHost = new QWidget(bottomPane);
		detailsLayout = new QVBoxLayout(detailsHost);
		Utils::removeLayoutMargins(detailsLayout);
		bottomPaneLayout->addWidget(detailsHost, 1);

		splitter->addWidget(bottomPane);
		splitter->setStretchFactor(0, 3);
		splitter->setStretchFactor(1, 1);

		// the toggle collapses the details to the row and gives the space to the table; it comes back at
		// the size it had
		QObject::connect(registerController, &RegisterController::toggleDetailedMenu, this,
				 [this, controllerWidget](bool toggled) {
					 if(toggled) {
						 detailsHost->show();
						 if(!detailsSizes.isEmpty()) {
							 splitter->setSizes(detailsSizes);
						 }
						 return;
					 }
					 detailsSizes = splitter->sizes();
					 detailsHost->hide();
					 const int row = controllerWidget->sizeHint().height();
					 const int total = detailsSizes.value(0) + detailsSizes.value(1);
					 splitter->setSizes({total - row, row});
				 });
	} else {
		tool->addWidgetToCentralContainerHelper(controllerWidget);
	}
	if(!registerMapValues) {
		// template only: no Address / Read / Value / Write row. Nothing could read or write anyway: the
		// controller's requests are connected only with values. Its details toggle goes with the row; the
		// details stay open, as they are by default.
		controllerWidget->hide();
	}
	controllerLayout->addWidget(registerController);

	initSimpleTutorial();
	if(registerMapTemplate) {
		registerChanged(registerMapTemplate->getRegisterList()->first());
		initTutorial();

	} else {
		tool->centralContainer()->layout()->addItem(
			new QSpacerItem(10, 10, QSizePolicy::Preferred, QSizePolicy::Expanding));
	}

	connect(this, &DeviceRegisterMap::tutorialAborted, this, &DeviceRegisterMap::abortTutorial);
}

DeviceRegisterMap::~DeviceRegisterMap()
{
	delete layout;
	if(registerController)
		delete registerController;
	if(registerMapTableWidget)
		delete registerMapTableWidget;
	if(docRegisterMapTable)
		delete docRegisterMapTable;
	if(registerDetailedWidget)
		delete registerDetailedWidget;
	delete tool;
}

void DeviceRegisterMap::registerChanged(RegisterModel *regModel)
{
	registerController->registerChanged(regModel->getAddress());
	registerController->registerValueChanged("N/R");

	if(registerDetailedWidget) {
		delete registerDetailedWidget;
	}

	// without read/write the bitfields are shown, not edited
	registerDetailedWidget = new RegisterDetailedWidget(regModel, !hasReadWrite(), detailsHost);
	registerDetailedWidget->setProperty("tutorial_name", "DETAILED_BITFIELDS");
	// it fills the details pane: the splitter handle sets its height
	registerDetailedWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	if(detailsLayout) {
		detailsLayout->addWidget(registerDetailedWidget);
	}

	QObject::connect(registerDetailedWidget, &RegisterDetailedWidget::bitFieldValueChanged, registerController,
			 &RegisterController::registerValueChanged);
	QObject::connect(registerController, &RegisterController::valueChanged, this, [this](QString val) {
		// "err" and "N/R" have no bitfields to show
		bool ok = false;
		const uint32_t value = val.trimmed().toUInt(&ok, 16);
		if(ok) {
			registerDetailedWidget->updateBitFieldsValue(value);
		}
	});

	if(registerMapValues) {
		uint32_t address = regModel->getAddress();
		// a table selection blocks the controller's signals, so the pending state is set here
		registerController->setBusy(registerMapValues->isPending(address));
		const component::RegisterData *entry = registerMapValues->get(address);
		if(entry && entry->value) {
			registerDetailedWidget->updateBitFieldsValue(*entry->value);
			registerController->registerValueChanged(
				Utils::convertToHexa(*entry->value, regModel->getWidth()));
		} else if(entry && entry->error) {
			registerController->registerErrorChanged(RegisterMapValues::errorText(*entry->error));
		}
	}
}

void DeviceRegisterMap::showRegisterData(uint32_t address)
{
	const component::RegisterData *entry = registerMapValues->get(address);
	if(!entry) {
		return;
	}
	if(!entry->value) {
		// the latest read failed: the error is shown in place of the value
		if(entry->error) {
			showRegisterError(address, RegisterMapValues::errorText(*entry->error));
		}
		return;
	}
	const uint32_t value = *entry->value;
	if(registerMapTemplate) {
		registerMapTableWidget->valueUpdated(address, value);
	}
	// the value field and the bitfields belong to the selected register only
	if(address != selectedAddress()) {
		return;
	}
	registerController->registerValueChanged(Utils::convertToHexa(value, registerWidth()));
	if(registerDetailedWidget) {
		registerDetailedWidget->updateBitFieldsValue(value);
	}
}

void DeviceRegisterMap::showRegisterError(uint32_t address, const QString &error)
{
	if(registerMapTemplate) {
		registerMapTableWidget->errorUpdated(address, error);
	}
	if(address != selectedAddress()) {
		return;
	}
	registerController->registerErrorChanged(error);
	if(registerDetailedWidget) {
		registerDetailedWidget->clearBitFieldsValue();
	}
}

uint32_t DeviceRegisterMap::selectedAddress()
{
	return Utils::convertQStringToUint32(registerController->getAddress());
}

int DeviceRegisterMap::registerWidth()
{
	// one width per device, the width of the first register
	RegisterModel *reg0 = registerMapTemplate ? registerMapTemplate->getRegisterTemplate(0) : nullptr;
	return reg0 ? reg0->getWidth() : 8;
}

void DeviceRegisterMap::toggleAutoread(bool toggled) { autoread = toggled; }

void DeviceRegisterMap::applyFilters(QString filter)
{
	if(registerMapTemplate) {
		registerMapTableWidget->setFilters(
			Search::searchForRegisters(registerMapTemplate->getRegisterList(), filter));
	}
}

bool DeviceRegisterMap::hasTemplate()
{
	if(registerMapTemplate) {
		return true;
	}

	return false;
}

bool DeviceRegisterMap::hasReadWrite() const { return registerMapValues != nullptr; }

bool DeviceRegisterMap::getAutoread() { return autoread; }
void DeviceRegisterMap::startTutorial()
{
	if(hasReadWrite()) {
		// the controller's chapter first, then the device map's (initTutorial)
		registerController->startTutorial();
	} else {
		// template only: no read/write row, straight to the table and the bitfields
		startDeviceMapTutorial();
	}
}

void DeviceRegisterMap::startSimpleTutorial()
{
	if(!hasReadWrite()) {
		// the simple tutorial is only the read/write row
		Q_EMIT simpleTutorialFinished();
		return;
	}
	registerController->startSimpleTutorial();
}

void DeviceRegisterMap::initSettings()
{
	if(!registerMapValues) {
		return;
	}
	// the returned tasks are dropped: the results reach the UI through the values' signals
	QObject::connect(this, &DeviceRegisterMap::requestReadInterval, registerMapValues,
			 [this](uint32_t start, uint32_t end) { registerMapValues->readRange(start, end); });
	QObject::connect(this, &DeviceRegisterMap::requestWriteFromFile, registerMapValues,
			 [this](QString path) { registerMapValues->writeFromFile(path); });
	QObject::connect(this, &DeviceRegisterMap::requestRegisterDump, registerMapValues,
			 [this](QString path, bool readFirst, uint32_t start, uint32_t end) {
				 std::optional<QPair<uint32_t, uint32_t>> range;
				 if(readFirst) {
					 range = qMakePair(start, end);
				 }
				 registerMapValues->dump(path, range);
			 });
}

void DeviceRegisterMap::initTutorial()
{

	controllerTutorialFinish = connect(registerController, &RegisterController::tutorialFinished, this,
					   &DeviceRegisterMap::startDeviceMapTutorial);
}

void DeviceRegisterMap::startDeviceMapTutorial()
{
	QWidget *parent = Util::findContainingWindow(this);
	// template only: the bitfields can't be changed, the chapter says so
	const QString entry = hasReadWrite() ? "device_register_map" : "device_register_map_template_only";
	tutorial = new gui::TutorialBuilder(this, ":/registermap/tutorial_chapters.json", entry, parent);

	connect(tutorial, &gui::TutorialBuilder::finished, this, [this]() { Q_EMIT tutorialFinished(); });
	connect(tutorial, &gui::TutorialBuilder::aborted, this, &DeviceRegisterMap::tutorialAborted);
	tutorial->setTitle("Tutorial");
	tutorial->start();
}

void DeviceRegisterMap::initSimpleTutorial()
{
	connect(registerController, &RegisterController::tutorialAborted, this, &DeviceRegisterMap::tutorialAborted);
	connect(registerController, &RegisterController::simpleTutorialFinished, this,
		&DeviceRegisterMap::simpleTutorialFinished);
}

void DeviceRegisterMap::abortTutorial() { disconnect(controllerTutorialFinish); }
