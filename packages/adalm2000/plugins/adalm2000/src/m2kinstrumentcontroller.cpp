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

#include "m2kinstrumentcontroller.h"

#include "m2kcalibration.h"
#include "m2kcontext.h"

#include <core/acq_engine/acquisitionengine.h>
#include <core/acq_ui/acqinstrument.h>
#include <gui/instrumenttemplate.h>
#include <gui/semiexclusivebuttongroup.h>
#include <gui/style.h>
#include <gui/widgets/hoverwidget.h>
#include <gui/widgets/menucontrolbutton.h>
#include <gui/widgets/toolbuttons.h>
#include <pluginbase/statusbarmanager.h>

#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

using namespace scopy;
using namespace scopy::adalm2000;

namespace {
constexpr int kMaxFps = 60;
} // namespace

M2kInstrumentController::M2kInstrumentController(ToolMenuEntry *tme, M2kContext *ctx, const QString &resourceKey,
						 const QString &title, QObject *parent)
	: AcqInstrumentController(tme, parent)
	, m_ctx(ctx)
	, m_resourceKey(resourceKey)
	, m_title(title)
{
	m_ui->setRunGuard([this]() { return canRun() && claim(); });
	m_ui->setBufferControlVisible(false);
	m_ui->engine()->setMaxFPS(kMaxFps);
	m_ui->shell()->setTargetFps(kMaxFps);
	connect(m_ui, &scopy::adc::AcqInstrument::stopped, this, [this]() {
		if(!m_ui->engine()->isRunning()) {
			release();
		}
	});
}

M2kInstrumentController::~M2kInstrumentController()
{
	AcqInstrumentController::stop();
	release();
}

void M2kInstrumentController::stop()
{
	m_claimed = false;
	AcqInstrumentController::stop();
}

void M2kInstrumentController::setupCalibrationGate()
{
	auto *calibration = m_ctx ? m_ctx->findChild<M2kCalibration *>() : nullptr;
	if(!calibration) {
		return;
	}
	auto gate = [this](bool calibrating) {
		m_calibrating = calibrating;
		if(calibrating) {
			AcqInstrumentController::stop();
		}
		updateRunEnabled();
	};
	connect(calibration, &M2kCalibration::started, this, [gate]() { gate(true); });
	connect(calibration, &M2kCalibration::finished, this, [gate](bool) { gate(false); });
	gate(calibration->isRunning());
}

void M2kInstrumentController::updateRunEnabled()
{
	const bool can = canRun() && !m_calibrating;
	m_ui->shell()->runBtn()->setEnabled(can);
	m_ui->shell()->singleBtn()->setEnabled(can);
	if(m_tme) {
		m_tme->setRunEnabled(can);
	}
	if(!canRun()) {
		AcqInstrumentController::stop();
	}
}

void M2kInstrumentController::addHoverButton(const QString &label, QWidget *content)
{
	InstrumentTemplate *it = m_ui->shell();
	auto *btn = new QPushButton(label, it);
	btn->setCheckable(true);
	Style::setStyle(btn, style::properties::button::blueGrayButton);
	Style::setStyle(btn, style::properties::label::menuMedium);
	it->tool()->addWidgetToBottomContainerHelper(btn, TTA_RIGHT);
	if(!m_hoverGroup) {
		m_hoverGroup = new SemiExclusiveButtonGroup(this);
	}
	m_hoverGroup->addButton(btn);

	content->setMinimumWidth(Style::getDimension(json::global::unit_6) * 2 +
				 Style::getDimension(json::global::unit_4));
	auto *hover = new HoverWidget(content, btn, it);
	hover->setPopup(true);
	hover->setAnchorPos(HP_TOPRIGHT);
	hover->setContentPos(HP_TOPLEFT);
	hover->setVisible(false);
	connect(btn, &QAbstractButton::toggled, hover, [hover](bool on) {
		hover->setVisible(on);
		hover->raise();
	});
}

bool M2kInstrumentController::claim()
{
	if(m_calibrating) {
		StatusBarManager::pushMessage(tr("%1: wait for calibration to finish").arg(m_title));
		return false;
	}
	if(!m_claimed) {
		m_claimedKeys = QStringList{m_resourceKey} + m_extraKeys;
		for(const QString &key : std::as_const(m_claimedKeys)) {
			ResourceManager::open(key, this, true);
		}
		m_claimed = true;
	}
	return true;
}

void M2kInstrumentController::release()
{
	if(m_claimed) {
		m_claimed = false;
		for(const QString &key : std::as_const(m_claimedKeys)) {
			ResourceManager::close(key);
		}
	}
}

QWidget *M2kInstrumentController::page(const QList<QWidget *> &content)
{
	auto *w = new QWidget();
	auto *lay = new QVBoxLayout(w);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);
	for(QWidget *c : content) {
		lay->addWidget(c);
	}
	lay->addStretch();
	return w;
}

QLabel *M2kInstrumentController::addRowStatus(MenuControlButton *row)
{
	auto *status = new QLabel(row);
	status->setAttribute(Qt::WA_TransparentForMouseEvents);
	Style::setStyle(status, style::properties::label::subtle);
	connect(row, &QAbstractButton::toggled, status, [status](bool selected) {
		Style::setStyle(status, style::properties::label::subtle,
				selected ? QVariant(QStringLiteral("selected")) : QVariant(true));
	});
	auto *nameCol = new QVBoxLayout();
	nameCol->setSpacing(0);
	const int at = row->layout()->indexOf(row->label());
	row->layout()->removeWidget(row->label());
	row->layout()->insertLayout(at, nameCol);
	nameCol->addWidget(row->label());
	nameCol->addWidget(status);
	QMargins m = row->layout()->contentsMargins();
	m.setTop(m.top() / 2);
	m.setBottom(m.bottom() / 2);
	row->layout()->setContentsMargins(m);
	return status;
}

void M2kInstrumentController::restartIfRunning(const std::function<void()> &change)
{
	const bool running = m_ui->engine()->isRunning();
	const bool wasSingle = m_ui->engine()->remainingCycles() > 0;
	if(running) {
		m_ui->stop();
	}
	change();
	if(running) {
		wasSingle ? single() : m_ui->run();
	}
}

#include "moc_m2kinstrumentcontroller.cpp"
