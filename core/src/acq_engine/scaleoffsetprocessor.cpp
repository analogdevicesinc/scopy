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

#include "scaleoffsetprocessor.h"
#include "scaleoffsetprocessorwidget.h"

#include "datastore.h"

#include <QWidget>

#include <numeric>

namespace scopy {
namespace acq {

ScaleOffsetProcessor::ScaleOffsetProcessor(const QString &name, QObject *parent)
	: ProcessorBlock(name, parent)
{}

ScaleOffsetProcessor::~ScaleOffsetProcessor() { qDeleteAll(m_channels); }

ScaleOffsetProcessor::ChannelConfig *ScaleOffsetProcessor::addChannel(const DataKey &inputKey, const DataKey &outputKey,
								      const QString &label)
{
	auto *cfg = new ChannelConfig(inputKey, outputKey, label.isEmpty() ? inputKey.toString() : label);
	m_channels.append(cfg);
	storeWatchedKeys(watchedKeys() << inputKey);
	return cfg;
}

QList<DataKey> ScaleOffsetProcessor::outputKeys() const
{
	QList<DataKey> result;
	result.reserve(m_channels.size());
	for(const ChannelConfig *cfg : m_channels)
		result.append(cfg->outputKey);
	return result;
}

void ScaleOffsetProcessor::process(DataStore *store)
{
	const QList<DataKey> watched = watchedKeys();
	for(ChannelConfig *cfg : m_channels) {
		if(!watched.contains(cfg->inputKey))
			continue;
		const auto src = store->latestFloat(cfg->inputKey);
		if(!src || src->isEmpty())
			continue;

		const float scale = cfg->scale.load(std::memory_order_relaxed);
		if(cfg->acCoupled.load(std::memory_order_relaxed)) {
			cfg->dcSum += std::accumulate(src->cbegin(), src->cend(), 0.0);
			cfg->dcCount += src->size();
			cfg->dc = cfg->dcSum / cfg->dcCount;
		} else {
			cfg->dcSum = 0.0;
			cfg->dcCount = 0;
			cfg->dc = 0.0;
		}
		const float offset = cfg->offset.load(std::memory_order_relaxed) - scale * cfg->dc.load();

		QVector<float> out(src->size());
		for(int i = 0; i < src->size(); ++i)
			out[i] = scale * (*src)[i] + offset;

		store->write(cfg->outputKey, std::move(out));
	}
}

void ScaleOffsetProcessor::reset()
{
	for(ChannelConfig *cfg : m_channels) {
		cfg->dcSum = 0.0;
		cfg->dcCount = 0;
	}
}

QWidget *ScaleOffsetProcessor::createSettingsWidget(QWidget *parent)
{
	return withBaseSettings(new ScaleOffsetProcessorWidget(this), parent);
}

} // namespace acq
} // namespace scopy

#include "moc_scaleoffsetprocessor.cpp"
