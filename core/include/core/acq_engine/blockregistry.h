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

#pragma once

#include "scopy-core_export.h"

#include <functional>
#include <QList>
#include <QMap>
#include <QString>

namespace scopy {
namespace component {
class Context;
} // namespace component

namespace acq {

class AcquisitionEngine;
class Block;

// What a factory gets to build one block.
struct BlockArgs
{
	// An already-open device-controller context, owned by component::Controller: a factory
	// must not open it, close it, or take ownership. It is null when the instrument was
	// opened without one. A factory hands it to the block regardless and never probes:
	// whether the device is there is the block's answer, given through
	// SourceBlock::isAvailable(), so a device name is written once in the whole codebase.
	scopy::component::Context *ctx = nullptr;

	// The block's parent, so the block can reach the store through Block::engineStore().
	AcquisitionEngine *engine = nullptr;

	// The block's name, Block::id(). A factory uses it as given and hard-codes none.
	QString name;
};

// One kind of block the acquisition engine can build.
struct BlockType
{
	enum Kind
	{
		Source,
		Processor
	};

	// Stable type id. The copy built when the instrument opens is named after it.
	QString id;
	Kind kind = Source;
	// Rail text of the copy named after the id; empty = the name. Other copies always
	// show their own name, so two copies never read the same. The page title is the
	// rail text upper-cased.
	QString label;
	// How many copies may exist at once; 0 = no limit.
	int maxInstances = 0;
	// Built when the instrument opens.
	bool atInit = false;
	std::function<Block *(const BlockArgs &)> make;
};

// Every block type the acquisition engine knows how to build, from core and from plugins.
// Each type registers itself at static init from its own .cpp, so when its library loads;
// the instrument's setup builds the atInit types and keeps the sources that report
// themselves available.
//
// Registering is one statement at file scope in the block's own .cpp:
//
//   static const bool s_dcRegistered = scopy::acq::BlockRegistry::instance().add({
//           .id = QStringLiteral("dc"),
//           .kind = scopy::acq::BlockType::Source,
//           .atInit = true,
//           .make = [](const scopy::acq::BlockArgs &a) -> scopy::acq::Block * {
//                   return new DcSource(a.ctx, a.name, a.engine);
//           },
//   });
//
// The test for the design: adding a block type is that block plus nothing else: no edit
// here, none to the instrument controller and none to CMake, which globs the sources.
//
// No lock: libraries load on the main thread, and the registry is only read there.
class SCOPY_CORE_EXPORT BlockRegistry
{
public:
	// Defined in the .cpp, so core and every plugin share one instance.
	static BlockRegistry &instance();

	// Returns whether it was taken, so the caller can be a static initializer. Rejects an
	// empty id, an id already taken and an empty factory, with a warning.
	bool add(BlockType t);

	// Null for an unknown id. Valid for the program's life: types are never removed.
	const BlockType *find(const QString &id) const;

	// Sorted by id, so the order does not depend on which library loaded first.
	QList<BlockType> all() const;

private:
	BlockRegistry() = default;

	QMap<QString, BlockType> m_types;
};

} // namespace acq
} // namespace scopy
