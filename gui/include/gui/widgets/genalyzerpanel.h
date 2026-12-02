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

#ifndef GENALYZERPANEL_H
#define GENALYZERPANEL_H

#include "plot_utils.hpp"
#include "scopy-gui_export.h"
#include "utils.h"

#include <QColor>
#include <QMap>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

namespace scopy {

// How a results view shows one genalyzer key
struct SCOPY_GUI_EXPORT GenalyzerMetric
{
	QString key;
	QString label;
	QString unit;
};

// Label/value pairs laid out in as many column pairs as the width holds, so a wide dock
// spreads them out and a narrow side panel keeps the plain list.
class SCOPY_GUI_EXPORT GenalyzerChannelDisplay : public QTableWidget
{
	Q_OBJECT
public:
	GenalyzerChannelDisplay(const QString &channelName, QColor channelColor, QWidget *parent = nullptr);
	void setResults(const QStringList &labels, const QStringList &values);
	void setChannelColor(QColor color);
	void setChannelName(const QString &name);
	QString channelName() const;
	QString getTableContent() const;
	QString getSelectedContent() const;
	QSize sizeHint() const override;

protected:
	void keyPressEvent(QKeyEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;

private:
	int pairsForWidth() const;
	void relayout();
	void setCell(int row, int col, const QString &text);

	QString m_channelName;
	QColor m_channelColor;
	QStringList m_labels;
	QStringList m_values;
	int m_pairWidth{1};
	int m_pairs{1};
};

class SCOPY_GUI_EXPORT GenalyzerPanel : public QWidget
{
	Q_OBJECT
	QWIDGET_PAINT_EVENT_HELPER
public:
	GenalyzerPanel(QWidget *parent = nullptr);
	~GenalyzerPanel();

	// The headline figures of a single-tone analysis
	static const QList<GenalyzerMetric> &summaryMetrics();
	// Shows only these keys, in this order, labelled and in their units. Empty, the default,
	// shows every key as genalyzer names it.
	void setMetrics(const QList<GenalyzerMetric> &metrics);

public Q_SLOTS:
	void updateResults(const QString &channelName, QColor channelColor, size_t results_size, char **rkeys,
			   double *rvalues);
	void setResults(const QString &channelName, QColor channelColor, const QStringList &keys,
			const QVector<double> &values);
	void clear();
	void clearChannel(const QString &channelName);
	void setChannelVisible(const QString &channelName, bool visible);
	void renameChannel(const QString &oldName, const QString &newName);

private:
	QWidget *findOrCreateChannel(const QString &channelName, QColor channelColor);
	QString formatValue(double value, const QString &unit) const;
	QVBoxLayout *m_mainLayout;
	QList<GenalyzerMetric> m_metrics;
	MetricPrefixFormatter *m_mpf;
	// Each channel's title over its display
	QMap<QString, QWidget *> m_channels;
};

} // namespace scopy
#endif // GENALYZERPANEL_H
