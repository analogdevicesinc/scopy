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

#include "blockregistry.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(CAT_BLOCKREGISTRY, "BlockRegistry")

namespace scopy {
namespace acq {

BlockRegistry &BlockRegistry::instance()
{
	// Function-local, so it is constructed on the first add() rather than in an
	// unspecified position among the blocks' own static initializers.
	static BlockRegistry registry;
	return registry;
}

bool BlockRegistry::add(BlockType t)
{
	if(t.id.isEmpty()) {
		qWarning(CAT_BLOCKREGISTRY) << "Block type rejected: empty id";
		return false;
	}
	if(!t.make) {
		qWarning(CAT_BLOCKREGISTRY) << "Block type" << t.id << "rejected: no factory";
		return false;
	}
	if(m_types.contains(t.id)) {
		qWarning(CAT_BLOCKREGISTRY) << "Block type" << t.id << "rejected: id already taken";
		return false;
	}
	m_types.insert(t.id, std::move(t));
	return true;
}

const BlockType *BlockRegistry::find(const QString &id) const
{
	auto it = m_types.constFind(id);
	return it == m_types.constEnd() ? nullptr : &it.value();
}

QList<BlockType> BlockRegistry::all() const { return m_types.values(); }

} // namespace acq
} // namespace scopy
