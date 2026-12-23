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

#include "acqinstrumentcontroller.h"

#include "acqinstrument.h"
#include "acqplotmanager.h"
#include "filesourceblock.h"
#include "logview.h"

#include <core/acq_engine/acquisitionengine.h>
#include <core/acq_engine/block.h>
#include <core/acq_engine/blockregistry.h>
#include <core/acq_engine/datastore.h>
#include <core/acq_engine/genalyzerfftprocessor.h>
#include <core/acq_engine/pipelineinspector.h>
#include <core/acq_engine/sourceblock.h>
#include <core/acq_engine/triggermarker.h>
#include <core/acq_engine/triggerprocessor.h>
#include <core/acq_engine/triggerprocessorwidget.h>
#include <core/decoder/decoderlogger.h>
#include <core/decoder/decodermanager.h>
#include <core/decoder/decoderpanel.h>
#include <core/decoder/sigrokclibackendfactory.h>
#include <core/decoder/sigrokclicatalog.h>
#include <gui/instrumenttemplate.h>
#include <gui/widgets/genalyzerpanel.h>
#include <gui/widgets/menucombo.h>
#include <gui/widgets/menuspinbox.h>
#include <gui/widgets/toolbuttons.h>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QLoggingCategory>
#include <QMap>
#include <QVBoxLayout>

#include <algorithm>
#include <cerrno>
#include <memory>
#include <vector>

Q_LOGGING_CATEGORY(CAT_ACQ_CONTROLLER, "AcqInstrumentController")

using namespace scopy;
using namespace scopy::adc;

namespace {

// A rail row's right-menu page: `body` inside a section with an owner pill.
QWidget *widgetPage(InstrumentTemplate *it, QWidget *body, const QString &title)
{
	QWidget *page = new QWidget();
	QVBoxLayout *lay = new QVBoxLayout(page);
	lay->setContentsMargins(0, 0, 0, 0);

	MenuSectionCollapseWidget *section = it->createMenuSection(title, SO_CH, page);
	section->add(body);
	lay->addWidget(section);
	lay->addStretch();
	return page;
}

// addChannelGroup() returns the existing group for a repeat title.
const QString kSourcesGroup = QStringLiteral("Sources");
const QString kProcessorsGroup = QStringLiteral("Processors");

const QColor kAnalysisPanelColor(0x4a, 0xb8, 0xff);

} // namespace

AcqInstrumentController::AcqInstrumentController(ToolMenuEntry *tme, QObject *parent)
	: QObject(parent)
	, m_tme(tme)
{
	// Parentless until the caller hands it to the ToolMenuEntry, before init().
	m_ui = new AcqInstrument(nullptr);
}

AcqInstrumentController::~AcqInstrumentController()
{
	stop();
	// The engine below may report its last removals while the instrument is half
	// destroyed. The store goes with it, so there is nothing left to purge.
	disconnect(m_reapConn);
	m_dying.clear();
	// The instrument first (it holds the engine and the decoder panel); the decoder members
	// then go in reverse declaration order.
	delete m_ui;
}

void AcqInstrumentController::init(scopy::component::Context *ctx)
{
	if(m_initialized) {
		return;
	}
	m_initialized = true;
	m_ctx = ctx;
	// Queued from the worker, direct from stop(): either way after the engine's lists change.
	m_reapConn = connect(m_ui->engine(), &scopy::acq::AcquisitionEngine::blocksChanged, this,
			     &AcqInstrumentController::reapDying);

	// Order matters: the block groups first, so the rail reads them before the Plots group
	// the plot manager adds; then the plots and the analysis panel (it sits beside the center
	// widget setupPlots() installs); the blocks after both, since their hooks, the trigger and
	// the decoders use them.
	m_ui->shell()->addChannelGroup(kSourcesGroup);
	m_ui->shell()->addChannelGroup(kProcessorsGroup);
	setupPlots();
	setupAnalysisPanel();
	registerOps();
	setupBlocks();
	setupTrigger();
	setupDecoders();

	connect(m_ui->shell()->singleBtn(), &QAbstractButton::toggled, this, [this](bool checked) {
		if(checked) {
			single();
		}
	});

	// Keep the tool menu's run button and the instrument's in step. The entry belongs to
	// the tool menu and can go first.
	if(m_tme) {
		connect(m_tme, &ToolMenuEntry::runToggled, m_ui, [this](bool on) { on ? m_ui->run() : m_ui->stop(); });
	}
	connect(m_ui, &AcqInstrument::started, this, [this]() {
		if(m_tme) {
			m_tme->setRunning(true);
		}
	});
	connect(m_ui, &AcqInstrument::stopped, this, [this]() {
		if(m_tme) {
			m_tme->setRunning(false);
		}
	});
}

void AcqInstrumentController::setupBlocks()
{
	for(const scopy::acq::BlockType &type : scopy::acq::BlockRegistry::instance().all()) {
		if(!type.atInit) {
			continue;
		}
		// ENODEV is the usual answer: a source whose device is not in this context.
		const BlockResult r = addBlock(type.id);
		if(r.err && r.err != ENODEV) {
			qWarning(CAT_ACQ_CONTROLLER) << "Block" << type.id << "not built:" << r.msg;
		}
	}
}

MenuControlButton *AcqInstrumentController::addBlockRow(MenuSectionCollapseWidget *group, QWidget *body,
							const QString &label, const QString &pageTitle,
							const QString &menuId)
{
	if(!group || !body) {
		return nullptr;
	}
	InstrumentTemplate *it = m_ui->shell();

	// No colour: a swatch on the rail means "the curve in that colour", and only plot
	// channels have one.
	MenuControlButton *row = it->addChannelRow(group, label, QColor(), menuId);
	it->addMenuPage(menuId, widgetPage(it, body, pageTitle));
	return row;
}

MenuControlButton *AcqInstrumentController::addBlockRow(MenuSectionCollapseWidget *group, scopy::acq::Block *block,
							const QString &label, const QString &pageTitle,
							const QString &menuId, const QString &type)
{
	if(!block) {
		return nullptr;
	}
	MenuControlButton *row = addBlockRow(group, block->settingsWidget(), label, pageTitle, menuId);
	if(!row) {
		return nullptr;
	}

	// Both ways; Block::setEnabled drops a write that changes nothing, so no loop.
	QCheckBox *chk = row->checkBox();
	chk->setChecked(block->isEnabled());
	connect(chk, &QAbstractButton::toggled, block, &scopy::acq::Block::setEnabled);
	connect(block, &scopy::acq::Block::enabledChanged, chk, &QCheckBox::setChecked);
	m_blocks.append(
		{.name = block->name(), .type = type, .block = block, .group = group, .row = row, .menuId = menuId});
	return row;
}

int AcqInstrumentController::indexOfBlock(const QString &name) const
{
	for(int i = 0; i < m_blocks.size(); ++i) {
		if(m_blocks[i].name == name) {
			return i;
		}
	}
	return -1;
}

scopy::acq::Block *AcqInstrumentController::findBlock(const QString &name) const
{
	const int i = indexOfBlock(name);
	if(i >= 0) {
		return m_blocks[i].block;
	}
	// The engine lists a removed block until its next cycle boundary.
	if(m_dying.contains(name) || !m_ui) {
		return nullptr;
	}
	// Decoders: the decoder manager adds them to the engine itself.
	for(scopy::acq::ProcessorBlock *p : m_ui->engine()->processors()) {
		if(p->name() == name) {
			return p;
		}
	}
	return nullptr;
}

QList<scopy::acq::Block *> AcqInstrumentController::blocks() const
{
	QList<scopy::acq::Block *> out;
	for(const LiveBlock &lb : m_blocks) {
		if(lb.block) {
			out.append(lb.block);
		}
	}
	if(!m_ui) {
		return out;
	}
	// Decoders, the engine processors with no rail row of their own.
	for(scopy::acq::ProcessorBlock *p : m_ui->engine()->processors()) {
		if(indexOfBlock(p->name()) < 0 && !m_dying.contains(p->name())) {
			out.append(p);
		}
	}
	return out;
}

bool AcqInstrumentController::hasBlockRow(const QString &blockName) const { return indexOfBlock(blockName) >= 0; }

bool AcqInstrumentController::isBlockVisible(const QString &blockName) const
{
	const int i = indexOfBlock(blockName);
	if(i < 0 || !m_blocks[i].row) {
		return false;
	}
	return !m_blocks[i].row->isHidden();
}

bool AcqInstrumentController::setBlockVisible(const QString &blockName, bool visible)
{
	const int i = indexOfBlock(blockName);
	if(i < 0 || !m_blocks[i].row) {
		return false;
	}
	m_blocks[i].row->setVisible(visible);
	updateGroupVisibility(m_blocks[i].group);
	return true;
}

void AcqInstrumentController::showAllBlockRows()
{
	for(LiveBlock &lb : m_blocks) {
		if(lb.row) {
			lb.row->setVisible(true);
			updateGroupVisibility(lb.group);
		}
	}
}

void AcqInstrumentController::updateGroupVisibility(MenuSectionCollapseWidget *group)
{
	if(!group) {
		return;
	}
	QLayout *l = group->collapseSection()->contentLayout();
	bool anyShown = false;
	for(int i = 0; i < l->count(); ++i) {
		QWidget *w = l->itemAt(i)->widget();
		if(w && !w->isHidden()) {
			anyShown = true;
			break;
		}
	}
	group->setVisible(anyShown);
}

AcqInstrumentController::BlockResult AcqInstrumentController::addBlock(const QString &type, const QString &name)
{
	const scopy::acq::BlockType *t = scopy::acq::BlockRegistry::instance().find(type);
	if(!t) {
		return {.err = EINVAL, .msg = QString("unknown block type '%1', see acq.getBlockTypes()").arg(type)};
	}
	// A block's keys are built from its name, and '_' separates a key's parts.
	if(name.contains('_')) {
		return {.err = EINVAL, .msg = QString("block name '%1' contains '_', the key separator").arg(name)};
	}

	// A copy still being removed counts: the engine runs it until the next cycle boundary.
	// If only such copies fill the limit, the answer is "soon", not "never".
	int live = 0;
	int dying = 0;
	for(const LiveBlock &lb : std::as_const(m_blocks)) {
		live += lb.type == type;
	}
	for(const DyingBlock &d : std::as_const(m_dying)) {
		dying += d.type == type;
	}
	if(t->maxInstances > 0 && live >= t->maxInstances) {
		return {.err = ENOSPC,
			.msg = QString("'%1' allows %2 block(s) at a time").arg(type).arg(t->maxInstances)};
	}
	if(t->maxInstances > 0 && live + dying >= t->maxInstances) {
		return {.err = EBUSY,
			.msg = QString("a '%1' block is still being removed, try again shortly").arg(type)};
	}

	QString n = name;
	if(n.isEmpty()) {
		n = type;
		for(int i = 2; findBlock(n) || m_dying.contains(n); ++i) {
			n = QString("%1-%2").arg(type).arg(i);
		}
	} else if(m_dying.contains(n)) {
		return {.err = EBUSY, .msg = QString("block '%1' is still being removed, try again later").arg(n)};
	} else if(findBlock(n)) {
		return {.err = EEXIST, .msg = QString("a block named '%1' already exists").arg(n)};
	}

	scopy::acq::AcquisitionEngine *engine = m_ui->engine();
	// Built to be asked: a source decides whether its device is in the context.
	std::unique_ptr<scopy::acq::Block> block(t->make({.ctx = m_ctx, .engine = engine, .name = n}));
	auto *src = qobject_cast<scopy::acq::SourceBlock *>(block.get());
	auto *proc = qobject_cast<scopy::acq::ProcessorBlock *>(block.get());
	if(!src && !proc) {
		return {.err = EINVAL, .msg = QString("type '%1' built no block").arg(type)};
	}
	if(src && !src->isAvailable()) {
		return {.err = ENODEV, .msg = QString("no device for '%1' in this context").arg(type)};
	}

	// Only the copy named after the type wears the type's label: two copies never read the same.
	const QString label = (n == t->id && !t->label.isEmpty()) ? t->label : n;
	MenuSectionCollapseWidget *group = m_ui->shell()->addChannelGroup(src ? kSourcesGroup : kProcessorsGroup);
	if(!addBlockRow(group, block.get(), label, label.toUpper(), QStringLiteral("block:") + n, type)) {
		return {.err = EIO, .msg = QString("no rail row for '%1'").arg(n)};
	}
	updateGroupVisibility(group);

	// The engine owns it from here.
	block.release();
	if(src) {
		engine->addSource(src);
	} else {
		engine->addProcessor(proc);
	}

	LiveBlock &lb = m_blocks.last();
	auto ops = m_ops.constFind(type);
	if(ops != m_ops.constEnd() && ops->wire) {
		ops->wire(lb.block, lb);
	}
	return {.name = n};
}

AcqInstrumentController::BlockResult AcqInstrumentController::removeBlock(const QString &name)
{
	const int i = indexOfBlock(name);
	if(i < 0) {
		if(findBlock(name)) {
			return {.err = EINVAL, .msg = QString("'%1' is a decoder, use acq.removeDecoder()").arg(name)};
		}
		return {.err = ENOENT,
			.msg = QString("no block '%1', see acq.getSources() / acq.getProcessors()").arg(name)};
	}
	if(m_blocks[i].type.isEmpty()) {
		return {.err = EINVAL, .msg = QString("block '%1' cannot be removed yet").arg(name)};
	}

	LiveBlock lb = m_blocks.takeAt(i);
	auto ops = m_ops.constFind(lb.type);
	if(lb.block && ops != m_ops.constEnd() && ops->unwire) {
		ops->unwire(lb.block, lb);
	}
	for(const QMetaObject::Connection &c : std::as_const(lb.conns)) {
		disconnect(c);
	}
	// Taken now: the block may be gone by the time its keys are purged.
	const QList<scopy::acq::DataKey> keys = lb.block ? lb.block->outputKeys() : QList<scopy::acq::DataKey>();
	m_plots->removeChannelsFor(keys);
	m_ui->shell()->removeChannelRow(lb.group.data(), lb.row.data(), lb.menuId, /*deletePage=*/true);
	updateGroupVisibility(lb.group.data());

	if(!lb.block) {
		purgeStore(name, keys);
		return {.name = name};
	}
	// The engine deletes it once its worker has let go of it.
	scopy::acq::AcquisitionEngine *engine = m_ui->engine();
	bool dropped;
	if(auto *src = qobject_cast<scopy::acq::SourceBlock *>(lb.block.data())) {
		engine->removeSource(src);
		dropped = !engine->sources().contains(src);
	} else {
		auto *proc = qobject_cast<scopy::acq::ProcessorBlock *>(lb.block.data());
		engine->removeProcessor(proc);
		dropped = !engine->processors().contains(proc);
	}

	// Stopped, the engine drops it at once and no cycle can write its keys again. Running,
	// it keeps it until the next cycle boundary, so the keys wait for reapDying().
	if(dropped) {
		purgeStore(name, keys);
	} else {
		m_dying.insert(name, {.type = lb.type, .block = lb.block, .keys = keys});
	}
	return {.name = name};
}

void AcqInstrumentController::purgeStore(const QString &name, const QList<scopy::acq::DataKey> &keys)
{
	if(!m_ui) {
		return;
	}
	// As DecoderManager::removeDecoder() does: depth claims first, then the data.
	scopy::acq::DataStore *store = m_ui->store();
	store->releaseClaimant(name);
	for(const scopy::acq::DataKey &k : keys) {
		store->remove(k);
	}
}

void AcqInstrumentController::reapDying()
{
	if(m_dying.isEmpty() || !m_ui) {
		return;
	}
	const QList<scopy::acq::SourceBlock *> sources = m_ui->engine()->sources();
	const QList<scopy::acq::ProcessorBlock *> procs = m_ui->engine()->processors();
	auto held = [&](const scopy::acq::Block *b) {
		return std::any_of(sources.begin(), sources.end(),
				   [b](const scopy::acq::Block *s) { return s == b; }) ||
			std::any_of(procs.begin(), procs.end(), [b](const scopy::acq::Block *p) { return p == b; });
	};

	// Out of every engine list means the worker cannot reach it again. Purged after the
	// walk: the store's keysChanged() reaches other code, which must not see a half-walked
	// m_dying.
	QList<std::pair<QString, QList<scopy::acq::DataKey>>> reaped;
	for(auto it = m_dying.begin(); it != m_dying.end();) {
		if(it->block && held(it->block)) {
			++it;
			continue;
		}
		reaped.append({it.key(), it->keys});
		it = m_dying.erase(it);
	}
	for(const auto &[name, keys] : reaped) {
		purgeStore(name, keys);
	}
}

void AcqInstrumentController::registerOps()
{
	// A file is published outside any cycle, so it draws with the engine stopped.
	m_ops.insert(QStringLiteral("file"), {.wire = [this](scopy::acq::Block *b, LiveBlock &lb) {
			     auto *src = qobject_cast<FileSourceBlock *>(b);
			     if(!src) {
				     return;
			     }
			     lb.conns << connect(src, &FileSourceBlock::published, m_plots, [this]() {
				     m_plots->onCycleComplete();
				     m_plots->replot();
			     });
		     }});

	// The FFT's analysis panel. Queued, since results come from the worker; a call already queued
	// still runs after a disconnect, so each slot first checks that its block is still the live one.
	BlockOps fftOps;
	fftOps.wire = [this](scopy::acq::Block *b, LiveBlock &lb) {
		auto *fft = qobject_cast<scopy::acq::GenalyzerFFTProcessor *>(b);
		if(!fft || !m_genalyzerPanel) {
			return;
		}
		const QString name = lb.name;
		const QString channelName = fft->outputKey().toString();
		lb.conns << connect(
			fft, &scopy::acq::GenalyzerFFTProcessor::analysisReady, this,
			[this, b, name, channelName](const scopy::acq::GenalyzerResultsSnapshot &snap) {
				if(!m_genalyzerPanel || findBlock(name) != b) {
					return;
				}
				// GenalyzerPanel takes genalyzer's raw char** / double* arrays.
				const int n = snap.keys.size();
				std::vector<QByteArray> keyBytes;
				keyBytes.reserve(n);
				std::vector<char *> keyPtrs;
				keyPtrs.reserve(n);
				for(const QString &k : snap.keys) {
					keyBytes.emplace_back(k.toUtf8());
					keyPtrs.push_back(keyBytes.back().data());
				}
				std::vector<double> values(snap.values.begin(), snap.values.end());
				m_genalyzerPanel->updateResults(channelName, kAnalysisPanelColor,
								static_cast<size_t>(n),
								keyPtrs.empty() ? nullptr : keyPtrs.data(),
								values.empty() ? nullptr : values.data());
			},
			Qt::QueuedConnection);
		// Cleared, not just hidden, so the next enable does not flash stale values.
		lb.conns << connect(
			fft, &scopy::acq::GenalyzerFFTProcessor::analysisEnabledChanged, this,
			[this, b, name](bool en) {
				if(!m_genalyzerPanel || findBlock(name) != b) {
					return;
				}
				if(!en) {
					m_genalyzerPanel->clear();
				}
				m_genalyzerPanel->setVisible(en);
			},
			Qt::QueuedConnection);
		m_genalyzerPanel->setVisible(fft->config().enabled);
	};
	fftOps.unwire = [this](scopy::acq::Block *b, LiveBlock &) {
		auto *fft = qobject_cast<scopy::acq::GenalyzerFFTProcessor *>(b);
		if(!fft || !m_genalyzerPanel) {
			return;
		}
		m_genalyzerPanel->clearChannel(fft->outputKey().toString());
		m_genalyzerPanel->setVisible(false);
	};
	m_ops.insert(QStringLiteral("genalyzer-fft"), fftOps);
}

void AcqInstrumentController::setupPlots()
{
	scopy::acq::AcquisitionEngine *engine = m_ui->engine();
	InstrumentTemplate *it = m_ui->shell();

	m_plots = new AcqPlotManager(m_ui->store(), engine, it, m_ui);
	it->setCenterWidget(m_plots);

	// AcqInstrument's signals are already on the GUI thread. With the trigger on, a plot
	// draws the cycle that fired, not every cycle.
	connect(m_ui, &AcqInstrument::cycleComplete, m_plots, [this]() {
		if(!m_trigProc || !m_trigProc->isEnabled()) {
			m_plots->onCycleComplete();
		}
	});
	connect(m_ui, &AcqInstrument::started, m_plots, &AcqPlotManager::onStarted);
	connect(m_ui, &AcqInstrument::stopped, m_plots, &AcqPlotManager::onStopped);

	// How much history is drawn, independent of how much arrives per cycle.
	gui::MenuSpinbox *plotSpin = new gui::MenuSpinbox("Plot window", m_plots->plotSize(), "samples", 16, 1 << 20,
							  true, false, false, it);
	plotSpin->setIncrementMode(gui::MenuSpinbox::IS_POW2);
	it->addEngineControl(plotSpin);
	connect(plotSpin, &gui::MenuSpinbox::valueChanged, m_plots,
		[this](double v) { m_plots->setPlotSize(static_cast<int>(v)); });
	connect(m_plots, &AcqPlotManager::plotSizeChanged, plotSpin,
		[plotSpin](int n) { plotSpin->setValueSilent(n); });

	// The sample-index ramp must be at least as long as the plot window.
	connect(m_plots, &AcqPlotManager::plotSizeChanged, engine,
		[engine](int n) { engine->setIndexRampLength(static_cast<std::size_t>(n)); });
	engine->setIndexRampLength(static_cast<std::size_t>(m_plots->plotSize()));
}

void AcqInstrumentController::setupTrigger()
{
	scopy::acq::AcquisitionEngine *engine = m_ui->engine();
	InstrumentTemplate *it = m_ui->shell();

	m_trigProc = new scopy::acq::TriggerProcessor(QStringLiteral("trigger"), engine);
	m_trigProc->setEnabled(false);
	m_trigProc->setWindowSize(m_plots->plotSize());
	m_trigProc->setTriggerPosition(0.5);
	// Its snapshot spans the whole store, so it runs after the FFT and the decoders.
	m_trigProc->setRunsLast(true);
	engine->addProcessor(m_trigProc);

	m_trigMarker = new scopy::acq::TriggerMarker(m_trigProc, this);

	// Draw the fire's own windows: re-reading the store would draw the newest samples
	// instead of the window the fire index names. Fires arrive on this thread, coalesced.
	connect(m_trigProc, &scopy::acq::TriggerProcessor::fired, m_plots,
		[this](quint32, const QMap<QString, scopy::acq::SampleVariant> &snap) {
			if(m_trigProc->isEnabled()) {
				m_plots->onTriggerFired(snap);
			}
		});

	// The settings page, built here and handed to the block so the Pipeline tab shows this
	// same widget. The base checkbox explicitly: TriggerProcessor's own
	// createSettingsWidget() would add a second TriggerProcessorWidget.
	QWidget *body = new QWidget();
	QVBoxLayout *lay = new QVBoxLayout(body);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->addWidget(m_trigProc->ProcessorBlock::createSettingsWidget(body));

	// Which X axis the marker rides. Every key is offered; a pick that resolves to no axis
	// hides the marker until it does.
	MenuSectionCollapseWidget *axisSection = it->createMenuSection(tr("TRIGGER AXIS"), SO_VIEW, body);
	m_trigAxisCombo = new MenuCombo(tr("Axis source"), axisSection);
	m_plots->populateKeyCombo(m_trigAxisCombo, /*withSampleIndex=*/true);
	connect(m_trigAxisCombo->combo(), &QComboBox::currentIndexChanged, this, [this](int) {
		if(m_plots) {
			m_plots->setTriggerAxisKey(AcqPlotManager::keyFromCombo(m_trigAxisCombo.data()));
		}
	});
	axisSection->add(m_trigAxisCombo);
	lay->addWidget(axisSection);

	m_trigWidget = new scopy::acq::TriggerProcessorWidget(m_trigProc, body);
	m_trigWidget->setMaxTargetSample(std::max(0, m_plots->plotSize() - 1));
	lay->addWidget(m_trigWidget);
	m_trigProc->setSettingsWidget(body);

	addBlockRow(it->addChannelGroup(kProcessorsGroup), m_trigProc, tr("Trigger"), QStringLiteral("TRIGGER"),
		    QStringLiteral("trigger"));

	// The manager resolves which axis the marker rides and reports the window it spans;
	// the processor and its spinbox follow that one number.
	connect(m_plots, &AcqPlotManager::triggerWindowChanged, this, [this](int n) {
		m_trigProc->setWindowSize(n);
		if(m_trigWidget) {
			m_trigWidget->setMaxTargetSample(std::max(0, n - 1));
		}
	});
	// Key first, then the marker: the second call is the one that resolves.
	m_plots->setTriggerAxisKey(AcqPlotManager::keyFromCombo(m_trigAxisCombo.data()));
	m_plots->setTriggerMarker(m_trigMarker);

	// Disarmed on any stop, so an aborted Single cannot stop the next run.
	connect(m_ui, &AcqInstrument::stopped, this, [this]() { disconnect(m_singleShot); });

	connect(m_ui, &AcqInstrument::started, m_trigWidget, [this]() { m_trigWidget->setAcquisitionRunning(true); });
	connect(m_ui, &AcqInstrument::stopped, m_trigWidget, [this]() { m_trigWidget->setAcquisitionRunning(false); });

	// Both key pickers follow the store's key list.
	connect(m_plots, &AcqPlotManager::keysAvailable, this, [this](const QList<scopy::acq::DataKey> &keys) {
		if(m_trigWidget) {
			QStringList names;
			names.reserve(keys.size());
			for(const scopy::acq::DataKey &k : keys) {
				names << k.toString();
			}
			m_trigWidget->setAvailableKeys(names);
		}
		if(m_trigAxisCombo && m_plots) {
			m_plots->populateKeyCombo(m_trigAxisCombo.data(), /*withSampleIndex=*/true);
		}
	});
}

void AcqInstrumentController::setupDecoders()
{
	scopy::acq::AcquisitionEngine *engine = m_ui->engine();
	InstrumentTemplate *it = m_ui->shell();
	// Its own tab, not forwarded to the engine log: per-annotation chatter would bury it.
	m_decoderLogger = std::make_unique<scopy::decoder::DecoderLogger>();
	scopy::decoder::DecoderLogger *log = m_decoderLogger.get();
	LogView *logView = new LogView("No decoder messages.", it);
	it->addDebugTab(logView, "Decoder logs");
	connect(log, &scopy::decoder::DecoderLogger::messageLogged, logView, &LogView::append, Qt::QueuedConnection);
	connect(logView, &LogView::minSeverityChanged, log,
		[log](int sev) { log->setMinLevel(static_cast<scopy::decoder::LogLevel>(sev)); });
	logView->setMinSeverity(static_cast<int>(log->minLevel()));

	auto catalog = std::make_unique<scopy::decoder::SigrokCliCatalog>();
	catalog->setLogger(log);
	auto factory = std::make_unique<scopy::decoder::SigrokCliBackendFactory>(catalog.get());
	factory->setLogger(log);

	m_decoderMgr = std::make_unique<scopy::decoder::DecoderManager>(engine, m_ui->store(), factory.get());
	m_decoderMgr->setLogger(log);
	m_decoderMgr->setDecoderWindowSize(m_plots->plotSize());

	// HostScrolls: the right menu already scrolls, and a nested scroll area would cut the
	// panel off.
	m_decoderPanel = new scopy::decoder::DecoderPanel(m_decoderMgr.get(), m_ui->store(), catalog.get(), m_ui,
							  scopy::decoder::DecoderPanel::HostScrolls);
	m_decoderPanel->setLogger(log);

	// A page with no one block behind it: the manager creates decoder blocks on demand.
	addBlockRow(it->addChannelGroup(kProcessorsGroup), m_decoderPanel, tr("Decoders"), tr("DECODERS"),
		    QStringLiteral("decoders"));

	m_decoderCatalog = std::move(catalog);
	m_decoderFactory = std::move(factory);

	connect(m_decoderMgr.get(), &scopy::decoder::DecoderManager::decoderAdded, m_decoderPanel,
		[this](const QString &) { m_decoderPanel->refreshKeys(m_ui->store()->keys()); });
	connect(m_plots, &AcqPlotManager::keysAvailable, m_decoderPanel,
		[this](const QList<scopy::acq::DataKey> &keys) { m_decoderPanel->refreshKeys(keys); });

	m_ui->pipeline()->setDecoderManager(m_decoderMgr.get());

	// A decoder's output is drawn as an annotation channel; its X is the plot's own sample
	// ramp, since annotation offsets are relative to the decoded window.
	connect(m_decoderMgr.get(), &scopy::decoder::DecoderManager::outKeyAdded, m_plots,
		[this](const scopy::acq::DataKey &key) {
			m_plots->drawOnFirstPlot(scopy::acq::ReprKind::Annotations, key);
		});
	connect(m_decoderMgr.get(), &scopy::decoder::DecoderManager::stagesRemoved, m_plots,
		[this](const QString &, const QList<scopy::acq::DataKey> &keys) { m_plots->removeChannelsFor(keys); });

	// The decode window is the plot window.
	connect(m_plots, &AcqPlotManager::plotSizeChanged, m_decoderMgr.get(),
		&scopy::decoder::DecoderManager::setDecoderWindowSize);
}

void AcqInstrumentController::setupAnalysisPanel()
{
	InstrumentTemplate *it = m_ui->shell();

	// Beside the plot rather than in the right menu: it annotates the spectrum. Hidden until
	// a block's hooks show it.
	m_genalyzerPanel = new GenalyzerPanel(it);
	it->addToSlot(PS_RIGHT, m_genalyzerPanel);
	m_genalyzerPanel->setVisible(false);
}

void AcqInstrumentController::single()
{
	if(!m_trigProc || !m_trigProc->isEnabled()) {
		const std::size_t window = m_plots ? static_cast<std::size_t>(m_plots->plotSize()) : 0;
		m_ui->single(static_cast<unsigned int>(
			scopy::acq::DataStore::depthForWindow(window, m_ui->engine()->bufferSize())));
		return;
	}
	// One cycle is wrong for a trigger: it may need many cycles to see its edge, and a
	// latched fire completes on a later cycle. So run, and stop on the first fire — after
	// the replot connection above has drawn it, since that one was made first.
	disconnect(m_singleShot);
	m_singleShot = connect(m_trigProc, &scopy::acq::TriggerProcessor::fired, this, [this]() {
		disconnect(m_singleShot);
		m_ui->stop();
	});
	m_ui->run();
}

void AcqInstrumentController::stop()
{
	if(m_ui) {
		m_ui->stop();
	}
}

AcqInstrument *AcqInstrumentController::ui() const { return m_ui; }

AcqPlotManager *AcqInstrumentController::plots() const { return m_plots; }

scopy::decoder::DecoderPanel *AcqInstrumentController::decoders() const { return m_decoderPanel; }

#include "moc_acqinstrumentcontroller.cpp"
