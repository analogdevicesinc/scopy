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

#pragma once

#include "scopy-core_export.h"

#include "datakey.h"
#include "processorblock.h"

#include <atomic>
#include <QList>

namespace scopy {
namespace acq {

// Processor that applies per-channel linear transform: output[i] = scale * input[i] + offset.
// Channels whose input is not watched are skipped.
// Reads <inputKey> from the DataStore, writes the result to <outputKey>.
// scale and offset are set from the GUI thread and read from the worker thread via atomics.
class SCOPY_CORE_EXPORT ScaleOffsetProcessor : public ProcessorBlock
{
	Q_OBJECT
public:
	struct ChannelConfig
	{
		DataKey inputKey;
		DataKey outputKey;
		QString label;
		std::atomic<float> scale{1.0f};
		std::atomic<float> offset{0.0f};
		// Subtracts the input's mean since the run started, before the scale.
		std::atomic<bool> acCoupled{false};
		std::atomic<double> dc{0.0};
		double dcSum{0.0};
		qint64 dcCount{0};

		// Non-copyable, non-movable (atomic members)
		ChannelConfig(const ChannelConfig &) = delete;
		ChannelConfig &operator=(const ChannelConfig &) = delete;
		ChannelConfig(DataKey in, DataKey out, QString lbl)
			: inputKey(std::move(in))
			, outputKey(std::move(out))
			, label(std::move(lbl))
		{}
	};

	explicit ScaleOffsetProcessor(const QString &name, QObject *parent = nullptr);
	~ScaleOffsetProcessor() override;

	// Register a channel. Returns the config so the widget can bind spinboxes directly.
	ChannelConfig *addChannel(const DataKey &inputKey, const DataKey &outputKey, const QString &label = {});

	QList<ChannelConfig *> channels() const { return m_channels; }

	QList<DataKey> outputKeys() const override;

	void process(DataStore *store) override;
	void reset() override;
	QWidget *createSettingsWidget(QWidget *parent = nullptr) override;

private:
	QList<ChannelConfig *> m_channels; // owned
};

} // namespace acq
} // namespace scopy
