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

#ifndef ACQINSTRUMENTCONTROLLER_H
#define ACQINSTRUMENTCONTROLLER_H

#include <QHash>
#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <pluginbase/toolmenuentry.h>
// Not forward-declared: DataKey is a struct passed by value below.
#include <core/acq_engine/datakey.h>

#include <functional>
#include <memory>

namespace scopy {
class GenalyzerPanel;
class MenuCombo;
class MenuControlButton;
class MenuSectionCollapseWidget;

namespace acq {
class Block;
class TriggerMarker;
class TriggerProcessor;
class TriggerProcessorWidget;
} // namespace acq
namespace component {
class Context;
} // namespace component
namespace decoder {
class DecoderLogger;
class DecoderManager;
class DecoderPanel;
class IDecoderBackendFactory;
class IDecoderCatalog;
} // namespace decoder
namespace adc {

class AcqInstrument;
class AcqPlotManager;

// Composition root for one AcqInstrument: builds its blocks, plots, trigger and decoders
// and wires them together. Sources and the FFT come from scopy::acq::BlockRegistry; which
// sources appear is decided by the opened context.
class AcqInstrumentController : public QObject
{
	Q_OBJECT
public:
	explicit AcqInstrumentController(ToolMenuEntry *tme, QObject *parent = nullptr);
	~AcqInstrumentController() override;

	// Call once, after ui() has a parent. `ctx` must outlive the instrument; null makes
	// every device-backed source unavailable.
	void init(scopy::component::Context *ctx = nullptr);

	// Stop the engine if running. Safe before init() and more than once.
	void stop();

	AcqInstrument *ui() const;
	AcqPlotManager *plots() const;
	scopy::decoder::DecoderPanel *decoders() const;

	// Single is one cycle, or with the trigger on, one fire: run until it stops itself.
	void single();

	// Rail rows of blocks. Hiding only changes the view; the block keeps running.
	// false = no row for that block name (unknown, or not a block, like a decoder).
	bool setBlockVisible(const QString &blockName, bool visible);
	bool isBlockVisible(const QString &blockName) const;
	bool hasBlockRow(const QString &blockName) const;
	void showAllBlockRows();
	void updateGroupVisibility(MenuSectionCollapseWidget *group);

	// What addBlock()/removeBlock() did: err is 0 or an errno value, msg says why not.
	struct BlockResult
	{
		QString name;
		int err = 0;
		QString msg;
	};

	// Builds a block of a registered type and attaches it: rail row, engine, GUI hooks.
	// An empty name is the type id, then "<id>-2", "<id>-3"... GUI thread only; allowed
	// while running. EINVAL: unknown type, or a name with '_' (the key separator).
	// EEXIST: name taken. EBUSY: that name, or a copy that keeps the type at maxInstances,
	// is still being removed. ENOSPC: the type's maxInstances reached. ENODEV: a source
	// whose device is not in the context.
	BlockResult addBlock(const QString &type, const QString &name = {});

	// Undoes addBlock(): hooks, rail row and page, plot channels, engine, store keys. The
	// keys go at once if the engine dropped the block at once, else once it drops it.
	// ENOENT: no such block. EINVAL: a decoder, or the trigger (built by hand, for now):
	// neither has a registry type to rebuild it from.
	BlockResult removeBlock(const QString &name);

	// A block by name, decoders included. Null for a block being removed.
	scopy::acq::Block *findBlock(const QString &name) const;
	// Every block findBlock() finds: the rail's in creation order, then the decoders.
	QList<scopy::acq::Block *> blocks() const;

private:
	void setupBlocks();
	void setupPlots();
	void setupTrigger();
	void setupDecoders();
	void setupAnalysisPanel();

	// A plain rail row opening `body` as its right-menu page. The block overload also
	// binds the row's checkbox to the block's enable state and records the block in
	// m_blocks; `type` is its registry id, empty for a block built by hand.
	MenuControlButton *addBlockRow(MenuSectionCollapseWidget *group, QWidget *body, const QString &label,
				       const QString &pageTitle, const QString &menuId);
	MenuControlButton *addBlockRow(MenuSectionCollapseWidget *group, scopy::acq::Block *block, const QString &label,
				       const QString &pageTitle, const QString &menuId, const QString &type = {});

	// One block on the rail.
	struct LiveBlock
	{
		QString name;
		QString type;
		QPointer<scopy::acq::Block> block;
		QPointer<MenuSectionCollapseWidget> group;
		QPointer<MenuControlButton> row;
		QString menuId;
		// Made by the type's hooks; removeBlock() disconnects them.
		QList<QMetaObject::Connection> conns;
	};
	// In creation order, which is the order scripts list them in. A handful, so a list.
	QList<LiveBlock> m_blocks;
	// -1 if none.
	int indexOfBlock(const QString &name) const;

	// Removed while running: the engine holds the block until its next cycle boundary
	// and may write its keys until then. reapDying() purges them once it has let go.
	struct DyingBlock
	{
		QString type;
		QPointer<scopy::acq::Block> block;
		QList<scopy::acq::DataKey> keys;
	};
	QHash<QString, DyingBlock> m_dying;
	void purgeStore(const QString &name, const QList<scopy::acq::DataKey> &keys);
	// On the engine's blocksChanged(): it has applied its queued removals by then. Not on
	// the block's destroyed(): a script waiting in msleep() never runs the deleteLater().
	void reapDying();
	QMetaObject::Connection m_reapConn;

	// The GUI wiring a type needs beyond its row, keyed by type id. Every hook is optional.
	struct BlockOps
	{
		std::function<void(scopy::acq::Block *, LiveBlock &)> wire;
		// Undoes what disconnecting LiveBlock::conns does not. Runs before that, with the
		// block still alive.
		std::function<void(scopy::acq::Block *, LiveBlock &)> unwire;
	};
	QHash<QString, BlockOps> m_ops;
	void registerOps();

	QPointer<ToolMenuEntry> m_tme;
	QPointer<AcqInstrument> m_ui;
	// Not owned. Outlives the instrument, see init().
	scopy::component::Context *m_ctx{nullptr};
	bool m_initialized{false};

	// Blocks are parented to the engine; everything else here to the instrument or this.
	scopy::acq::TriggerProcessor *m_trigProc{nullptr};

	QPointer<AcqPlotManager> m_plots;
	QPointer<GenalyzerPanel> m_genalyzerPanel;

	// The one-shot stop armed by a triggered Single.
	QMetaObject::Connection m_singleShot;
	QPointer<scopy::acq::TriggerProcessorWidget> m_trigWidget;
	// The draggable bar on the plot; the plot manager decides which axis it rides.
	QPointer<scopy::acq::TriggerMarker> m_trigMarker;
	QPointer<MenuCombo> m_trigAxisCombo;

	// Declared in borrow order — the factory borrows the catalog, the manager the factory,
	// all of them the logger — so members destroy each before what it borrows.
	std::unique_ptr<scopy::decoder::DecoderLogger> m_decoderLogger;
	std::unique_ptr<scopy::decoder::IDecoderCatalog> m_decoderCatalog;
	std::unique_ptr<scopy::decoder::IDecoderBackendFactory> m_decoderFactory;
	std::unique_ptr<scopy::decoder::DecoderManager> m_decoderMgr;
	QPointer<scopy::decoder::DecoderPanel> m_decoderPanel;
};

} // namespace adc
} // namespace scopy

#endif // ACQINSTRUMENTCONTROLLER_H
