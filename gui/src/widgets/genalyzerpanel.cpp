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

#include "genalyzerpanel.h"
#include <style.h>
#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QTableWidgetItem>

#include <algorithm>

using namespace scopy;

GenalyzerChannelDisplay::GenalyzerChannelDisplay(const QString &channelName, QColor channelColor, QWidget *parent)
	: QTableWidget(parent)
	, m_channelName(channelName)
	, m_channelColor(channelColor)
{
	setObjectName("GenalyzerChannelDisplay");

	setColumnCount(2);
	setAlternatingRowColors(false);
	setShowGrid(false);
	setSelectionMode(QAbstractItemView::ExtendedSelection);
	setEditTriggers(QAbstractItemView::NoEditTriggers);
	setFocusPolicy(Qt::ClickFocus);

	horizontalHeader()->hide();
	verticalHeader()->hide();
	verticalHeader()->setDefaultSectionSize(20);

	setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

	setChannelColor(channelColor);
}

void GenalyzerChannelDisplay::setResults(const QStringList &labels, const QStringList &values)
{
	if(labels != m_labels) {
		const QFontMetrics fm(font());
		int labelWidth = 0;
		for(const QString &l : labels) {
			labelWidth = std::max(labelWidth, fm.horizontalAdvance(l + ":"));
		}
		// The first values stand for the rest: a key keeps its unit, so only the digits change
		int valueWidth = fm.horizontalAdvance("-000000.000");
		for(const QString &v : values) {
			valueWidth = std::max(valueWidth, fm.horizontalAdvance(v));
		}
		m_pairWidth = labelWidth + valueWidth + fm.horizontalAdvance("M");
		m_labels = labels;
	}
	m_values = values;
	m_pairs = pairsForWidth();
	relayout();
}

int GenalyzerChannelDisplay::pairsForWidth() const
{
	return std::clamp(width() / m_pairWidth, 1, std::max<int>(1, m_labels.size()));
}

void GenalyzerChannelDisplay::relayout()
{
	setUpdatesEnabled(false);
	const int n = m_labels.size();
	const int rows = (n + m_pairs - 1) / m_pairs;
	const bool rowsChanged = rows != rowCount();
	setColumnCount(2 * m_pairs);
	for(int c = 0; c < columnCount(); ++c) {
		horizontalHeader()->setSectionResizeMode(c,
							 c % 2 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
	}
	setRowCount(rows);
	for(int i = 0; i < rows * m_pairs; ++i) {
		const int row = i / m_pairs;
		const int col = 2 * (i % m_pairs);
		const bool has = i < n && i < m_values.size();
		setCell(row, col, has ? m_labels[i] + ":" : QString());
		setCell(row, col + 1, has ? m_values[i] : QString());
	}
	setUpdatesEnabled(true);
	if(rowsChanged) {
		updateGeometry();
	}
}

void GenalyzerChannelDisplay::setCell(int row, int col, const QString &text)
{
	QTableWidgetItem *cell = item(row, col);
	if(!cell) {
		cell = new QTableWidgetItem();
		cell->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
		cell->setForeground(m_channelColor);
		setItem(row, col, cell);
	}
	cell->setText(text);
}

QSize GenalyzerChannelDisplay::sizeHint() const
{
	return QSize(QTableWidget::sizeHint().width(), verticalHeader()->length() + 2 * frameWidth());
}

void GenalyzerChannelDisplay::resizeEvent(QResizeEvent *event)
{
	QTableWidget::resizeEvent(event);
	const int pairs = pairsForWidth();
	if(pairs != m_pairs) {
		m_pairs = pairs;
		relayout();
	}
}

void GenalyzerChannelDisplay::setChannelColor(QColor color)
{
	m_channelColor = color;
	setStyleSheet("QTableWidget { border: none; background: transparent; }"
		      "QTableWidget::item { border: none; padding: 2px; }");

	for(int r = 0; r < rowCount(); ++r) {
		for(int c = 0; c < columnCount(); ++c) {
			if(QTableWidgetItem *cell = item(r, c)) {
				cell->setForeground(color);
			}
		}
	}
}

QString GenalyzerChannelDisplay::channelName() const { return m_channelName; }

void GenalyzerChannelDisplay::setChannelName(const QString &name) { m_channelName = name; }

QString GenalyzerChannelDisplay::getTableContent() const
{
	QString content;
	for(int i = 0; i < m_labels.size() && i < m_values.size(); ++i) {
		content += m_labels[i] + ":\t" + m_values[i] + "\n";
	}
	return content;
}

QString GenalyzerChannelDisplay::getSelectedContent() const
{
	QList<QTableWidgetItem *> selectedItems = this->selectedItems();
	if(selectedItems.isEmpty()) {
		return QString();
	}

	// Group items by row
	QMap<int, QStringList> rowContent;
	for(QTableWidgetItem *item : selectedItems) {
		rowContent[item->row()].append(item->text());
	}

	QString content;
	for(auto it = rowContent.begin(); it != rowContent.end(); ++it) {
		content += it.value().join(" ") + "\n";
	}
	return content;
}

void GenalyzerChannelDisplay::keyPressEvent(QKeyEvent *event)
{
	if(event->matches(QKeySequence::Copy)) {
		QString content = getSelectedContent();
		if(!content.isEmpty()) {
			QApplication::clipboard()->setText(content);
		}
		event->accept();
		return;
	}
	QTableWidget::keyPressEvent(event);
}

GenalyzerPanel::GenalyzerPanel(QWidget *parent)
	: QWidget(parent)
	, m_mpf(new MetricPrefixFormatter(this))
{
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
	setMinimumWidth(250);
	Style::setBackgroundColor(this, json::theme::background_subtle);
	// Fixed decimals, so a value does not change width as it drifts
	m_mpf->setTrimZeroes(false);

	m_mainLayout = new QVBoxLayout(this);
	m_mainLayout->setContentsMargins(0, 0, 0, 0);
	m_mainLayout->setSpacing(0);
	m_mainLayout->addStretch();
}

GenalyzerPanel::~GenalyzerPanel() {}

const QList<GenalyzerMetric> &GenalyzerPanel::summaryMetrics()
{
	// ffinal rather than freq: it is where the tone sits on the plot's axis
	static const QList<GenalyzerMetric> metrics = {
		{"A:ffinal", tr("Fundamental"), "Hz"},
		{"A:mag_dbfs", tr("Amplitude"), "dBFS"},
		{"snr", tr("SNR"), "dB"},
		{"sinad", tr("SINAD"), "dB"},
		{"sfdr", tr("SFDR"), "dBc"},
		{"thd", tr("THD"), "dBc"},
		{"fsnr", tr("FSNR"), "dBFS"},
		{"nsd", tr("NSD"), "dBFS/Hz"},
		{"abn", tr("Avg bin noise"), "dBFS"},
	};
	return metrics;
}

void GenalyzerPanel::setMetrics(const QList<GenalyzerMetric> &metrics) { m_metrics = metrics; }

QString GenalyzerPanel::formatValue(double value, const QString &unit) const
{
	// dB is a ratio: an SI prefix on it would be wrong
	if(unit.startsWith("dB")) {
		return QLocale().toString(value, 'f', 2) + " " + unit;
	}
	return m_mpf->format(value, unit, 3);
}

QWidget *GenalyzerPanel::findOrCreateChannel(const QString &channelName, QColor channelColor)
{
	if(QWidget *w = m_channels.value(channelName)) {
		return w;
	}

	QWidget *w = new QWidget(this);
	QVBoxLayout *lay = new QVBoxLayout(w);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(0);
	QLabel *title = new QLabel(channelName, w);
	Style::setStyle(title, style::properties::label::menuSmall);
	title->setStyleSheet(QString("color: %1").arg(channelColor.name()));
	lay->addWidget(title);
	lay->addWidget(new GenalyzerChannelDisplay(channelName, channelColor, w));

	m_mainLayout->insertWidget(m_mainLayout->count() - 1, w);
	m_channels[channelName] = w;
	return w;
}

void GenalyzerPanel::updateResults(const QString &channelName, QColor channelColor, size_t results_size, char **rkeys,
				   double *rvalues)
{
	QStringList keys;
	QVector<double> values;
	for(size_t i = 0; i < results_size; ++i) {
		keys.append(QString(rkeys[i]));
		values.append(rvalues[i]);
	}
	setResults(channelName, channelColor, keys, values);
}

void GenalyzerPanel::setResults(const QString &channelName, QColor channelColor, const QStringList &keys,
				const QVector<double> &values)
{
	QStringList labels;
	QStringList texts;
	if(m_metrics.isEmpty()) {
		labels = keys;
		for(double v : values) {
			texts.append(QString::number(v, 'f', 3));
		}
	}
	for(const GenalyzerMetric &m : m_metrics) {
		if(const int i = keys.indexOf(m.key); i >= 0) {
			labels.append(m.label);
			texts.append(formatValue(values[i], m.unit));
		}
	}
	findOrCreateChannel(channelName, channelColor)
		->findChild<GenalyzerChannelDisplay *>()
		->setResults(labels, texts);
}

void GenalyzerPanel::clearChannel(const QString &channelName)
{
	if(QWidget *w = m_channels.take(channelName)) {
		w->deleteLater();
	}
}

void GenalyzerPanel::clear()
{
	for(QWidget *w : std::as_const(m_channels)) {
		w->deleteLater();
	}
	m_channels.clear();
}

void GenalyzerPanel::setChannelVisible(const QString &channelName, bool visible)
{
	if(QWidget *w = m_channels.value(channelName)) {
		w->setVisible(visible);
	}
}

void GenalyzerPanel::renameChannel(const QString &oldName, const QString &newName)
{
	if(!m_channels.contains(oldName) || oldName == newName) {
		return;
	}
	QWidget *w = m_channels.take(oldName);
	w->findChild<QLabel *>()->setText(newName);
	w->findChild<GenalyzerChannelDisplay *>()->setChannelName(newName);
	m_channels[newName] = w;
}

#include "moc_genalyzerpanel.cpp"
