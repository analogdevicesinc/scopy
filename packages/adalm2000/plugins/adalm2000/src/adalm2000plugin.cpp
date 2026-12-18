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
 */

#include "adalm2000plugin.h"

#include "digitalio/adalm2000digitaliotool.h"
#include "logic/adalm2000logic_api.h"
#include "logic/m2klogiccontroller.h"
#include "oscilloscope/adalm2000osc_api.h"
#include "oscilloscope/m2kosccontroller.h"
#include "powersupply/adalm2000powersupplytool.h"
#include "spectrum/adalm2000spectrum_api.h"
#include "spectrum/m2kspectrumcontroller.h"
#include "voltmeter/adalm2000voltmetertool.h"
#ifdef ADALM2000_DEVTEST
#include "devtest/adalm2000devtesttool.h"
#endif
#include <core/acq_ui/acqinstrument.h>
#include "m2kcalibration.h"
#include "m2kcontext.h"
#include "libm2kemitter.h"
#include "m2kcontextfactory.h"

#include <component/backends/iio/iioctxbackend.h>
#include <component/codeemitterregistry.h>
#include <component/device.h>
#include <iio-widgets/iiowidgetgroup.h>
#include <pluginbase/scopyjs.h>
#include <pluginbase/statusbarmanager.h>
#include <style.h>

#include <QLabel>
#include <QLoggingCategory>
#include <QPushButton>

Q_LOGGING_CATEGORY(CAT_ADALM2000PLUGIN, "Adalm2000Plugin")

// The Power Supply is absent on purpose: its rails are enabled individually from its
// settings menu, so it has no run button for a ToolMenuEntry run state to mirror.
static const QStringList RUN_CAPABLE_TOOL_IDS = {"adalm2000_dmm", "adalm2000_dio", "adalm2000_spectrum",
						 "adalm2000_logic", "adalm2000_osc"};

using namespace scopy;
using namespace scopy::adalm2000;

void Adalm2000Plugin::init()
{
	component::Controller::GetInstance()->registerBackend(std::make_shared<M2kContextFactory>());
	// The command log turns the traced libm2k calls (m2ktrace.h) into C++ / Python.
	for(const auto &emitter : Libm2kEmitter::create()) {
		component::CodeEmitterRegistry::GetInstance()->add(emitter);
	}
}

bool Adalm2000Plugin::compatible(QString param, QString category)
{
	Q_UNUSED(category)
	component::ContextHandle ctx = component::Controller::context(param, component::iio::IIOCtxBackend::ID);
	if(!ctx) {
		return false;
	}
	return ctx->findChild<component::Device *>("m2k-adc", Qt::FindDirectChildrenOnly) &&
		ctx->findChild<component::Device *>("m2k-dac-a", Qt::FindDirectChildrenOnly) &&
		ctx->findChild<component::Device *>("m2k-dac-b", Qt::FindDirectChildrenOnly);
}

bool Adalm2000Plugin::loadPage() { return false; }

bool Adalm2000Plugin::loadExtraButtons()
{
	m_btnCalibrate = new QPushButton("Calibrate");
	Style::setStyle(m_btnCalibrate, style::properties::button::basicButton);
	m_btnCalibrate->setEnabled(false);
	m_extraButtons.append(m_btnCalibrate);
	return true;
}

bool Adalm2000Plugin::loadIcon()
{
	SCOPY_PLUGIN_ICON(":/gui/icons/adalm.svg");
	return true;
}

void Adalm2000Plugin::loadToolList()
{
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY("adalm2000_osc", "Oscilloscope",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_oscilloscope.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY("adalm2000_spectrum", "Spectrum Analyzer",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_spectrum_analyzer.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY("adalm2000_logic", "Logic Analyzer",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_logic_analyzer.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY("adalm2000_dio", "Digital I/O",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_io.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY("adalm2000_dmm", "Voltmeter",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_voltmeter.svg"));
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY("adalm2000_power", "Power Supply",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_power_supply.svg"));
#ifdef ADALM2000_DEVTEST
	m_toolList.append(SCOPY_NEW_TOOLMENUENTRY("adalm2000_devtest", "Dev Test (throwaway)",
						  ":/gui/icons/" + Style::getAttribute(json::theme::icon_theme_folder) +
							  "/icons/tool_debugger.svg"));
#endif
}

void Adalm2000Plugin::unload() {}

QString Adalm2000Plugin::description() { return "ADALM2000 (libm2k backend)"; }

bool Adalm2000Plugin::onConnect()
{
	m_context = component::Controller::context(m_param, M2kContextFactory::ID);
	if(!m_context) {
		qWarning(CAT_ADALM2000PLUGIN) << "No context for" << m_param;
		return false;
	}

	if(!qobject_cast<M2kContext *>(m_context.get())) {
		qWarning(CAT_ADALM2000PLUGIN) << "Context for" << m_param << "is not an M2kContext:"
					      << "libm2k could not open this device";
		m_context = {};
		return false;
	}

	m_widgetGroup = new IIOWidgetGroup(this);

	auto *tool = new Adalm2000VoltmeterTool(m_toolList[4], m_context.get(), m_param);
	m_toolList[4]->setTool(tool);

	auto *powerTool = new Adalm2000PowerSupplyTool(m_context.get(), m_widgetGroup);
	m_toolList[5]->setTool(powerTool);

	auto *dioTool = new Adalm2000DigitalIoTool(m_toolList[3], m_context.get(), m_widgetGroup);
	m_toolList[3]->setTool(dioTool);

	m_spectrum =
		new M2kSpectrumController(m_toolList[1], qobject_cast<M2kContext *>(m_context.get()), m_param, this);
	m_toolList[1]->setTool(m_spectrum->ui());
	m_spectrum->init(m_context.get());
	m_spectrumApi = new Adalm2000Spectrum_API(m_spectrum);
	m_spectrumApi->setObjectName("spectrum");
	ScopyJS::GetInstance()->registerApi(m_spectrumApi);

	m_logic = new M2kLogicController(m_toolList[2], qobject_cast<M2kContext *>(m_context.get()), m_param, this);
	m_toolList[2]->setTool(m_logic->ui());
	m_logic->init(m_context.get());
	m_logicApi = new Adalm2000Logic_API(m_logic);
	m_logicApi->setObjectName("logic");
	ScopyJS::GetInstance()->registerApi(m_logicApi);

	m_osc = new M2kOscController(m_toolList[0], qobject_cast<M2kContext *>(m_context.get()), m_param, this);
	m_toolList[0]->setTool(m_osc->ui());
	m_osc->init(m_context.get());
	m_oscApi = new Adalm2000Osc_API(m_osc);
	m_oscApi->setObjectName("osc");
	ScopyJS::GetInstance()->registerApi(m_oscApi);
#ifdef ADALM2000_DEVTEST
	auto *devTestTool = new Adalm2000DevTestTool(m_context.get());
	m_toolList[6]->setTool(devTestTool);
#endif

	for(auto &entry : m_toolList) {
		entry->setEnabled(true);
	}
	setToolsRunLocked(true);

	auto *calibration = m_context->findChild<M2kCalibration *>();
	if(!calibration) {
		qWarning(CAT_ADALM2000PLUGIN) << "no calibration service on the context";
		setToolsRunLocked(false);
		return true;
	}

	m_calibrationStartedConn = connect(calibration, &M2kCalibration::started, this, [this]() {
		setToolsRunLocked(true);
		if(m_btnCalibrate) {
			m_btnCalibrate->setEnabled(false);
		}
		StatusBarManager::pushMessage("ADALM2000: calibrating...");
	});
	m_calibrationFinishedConn = connect(calibration, &M2kCalibration::finished, this, [this](bool ok) {
		setToolsRunLocked(false);
		if(m_btnCalibrate) {
			m_btnCalibrate->setEnabled(true);
		}
		if(!ok) {
			qWarning(CAT_ADALM2000PLUGIN) << "calibration failed; proceeding with uncalibrated readings";
			StatusBarManager::pushUrgentMessage("Calibration failed", 15000);
			return;
		}
		StatusBarManager::pushMessage("ADALM2000: calibration done");
	});
	if(m_btnCalibrate) {
		m_calibrateConn = connect(m_btnCalibrate, &QPushButton::clicked, calibration,
					  [calibration]() { calibration->run(true); });
	}
	calibration->run();
	return true;
}

void Adalm2000Plugin::setToolsRunLocked(bool locked)
{
	for(ToolMenuEntry *tme : std::as_const(m_toolList)) {
		if(!RUN_CAPABLE_TOOL_IDS.contains(tme->id())) {
			continue;
		}
		tme->setRunEnabled(!locked);
		tme->setRunBtnVisible(!locked);
	}
}

bool Adalm2000Plugin::onDisconnect()
{
	if(m_spectrumApi) {
		ScopyJS::GetInstance()->unregisterApi(m_spectrumApi);
		delete m_spectrumApi;
		m_spectrumApi = nullptr;
	}
	if(m_spectrum) {
		// Owns its instrument widget: unhook it so the loop below does not delete it too.
		m_toolList[1]->setTool(nullptr);
		delete m_spectrum;
		m_spectrum = nullptr;
	}
	if(m_logicApi) {
		ScopyJS::GetInstance()->unregisterApi(m_logicApi);
		delete m_logicApi;
		m_logicApi = nullptr;
	}
	if(m_logic) {
		m_toolList[2]->setTool(nullptr);
		delete m_logic;
		m_logic = nullptr;
	}
	if(m_oscApi) {
		ScopyJS::GetInstance()->unregisterApi(m_oscApi);
		delete m_oscApi;
		m_oscApi = nullptr;
	}
	if(m_osc) {
		m_toolList[0]->setTool(nullptr);
		delete m_osc;
		m_osc = nullptr;
	}

	disconnect(m_calibrateConn);
	disconnect(m_calibrationStartedConn);
	disconnect(m_calibrationFinishedConn);
	if(m_btnCalibrate) {
		m_btnCalibrate->setEnabled(false);
	}

	for(auto &tool : m_toolList) {
		tool->setEnabled(false);
		tool->setRunning(false);
		tool->setRunBtnVisible(false);
		QWidget *w = tool->tool();
		if(w) {
			tool->setTool(nullptr);
			delete w;
		}
	}

	if(m_widgetGroup) {
		delete m_widgetGroup;
		m_widgetGroup = nullptr;
	}

	m_context = {};
	return true;
}

void Adalm2000Plugin::saveSettings(QSettings &s)
{
	if(m_spectrumApi) {
		m_spectrumApi->save(s);
	}
	if(m_logicApi) {
		m_logicApi->save(s);
	}
	if(m_oscApi) {
		m_oscApi->save(s);
	}
}

void Adalm2000Plugin::loadSettings(QSettings &s)
{
	if(m_spectrumApi) {
		m_spectrumApi->load(s);
	}
	if(m_logicApi) {
		m_logicApi->load(s);
	}
	if(m_oscApi) {
		m_oscApi->load(s);
	}
}

void Adalm2000Plugin::initMetadata()
{
	loadMetadata(R"plugin(
	{
	   "disconnectDevOnConnectFailure":true,
	   "priority":100,
	   "category":[
	      "iio",
	      "m2k"
	   ],
	   "exclude":["*", "!dcdebuggerplugin"]
	}
)plugin");
}

#include "moc_adalm2000plugin.cpp"
