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

#include "elidedlabel.hpp"

#include <QEvent>
#include <QFontMetrics>
#include <QStringList>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
using namespace scopy::regmap;

ElidedLabel::ElidedLabel(const QString &text, QWidget *parent)
	: QLabel(parent)
	, m_fullText(text)
{
	// the lines are made here, each one fits the width: QLabel must not wrap them again
	setWordWrap(false);
	setAlignment(Qt::AlignLeft | Qt::AlignTop);
	setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
	updateShownText();
}

QString ElidedLabel::fullText() const { return m_fullText; }

void ElidedLabel::setFullText(const QString &text)
{
	if(m_fullText == text) {
		return;
	}
	m_fullText = text;
	updateShownText();
}

QString ElidedLabel::elide(const QString &text, const QFont &font, int width, int maxLines)
{
	if(text.isEmpty() || width <= 0) {
		return text;
	}
	maxLines = std::max(1, maxLines);
	const QFontMetrics metrics(font);

	// wrap as QLabel would, and break a word only when it is wider than the line
	QTextLayout layout(text, font);
	QTextOption option;
	option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
	layout.setTextOption(option);

	QStringList lines;
	int lastLineStart = 0;
	bool fits = true;
	layout.beginLayout();
	while(true) {
		QTextLine line = layout.createLine();
		if(!line.isValid()) {
			break;
		}
		line.setLineWidth(width);
		if(lines.size() == maxLines - 1) {
			// the last line that fits: it takes the rest of the text, elided if needed
			lastLineStart = line.textStart();
			fits = line.textStart() + line.textLength() >= text.length();
			break;
		}
		lines.append(text.mid(line.textStart(), line.textLength()).trimmed());
		lastLineStart = text.length();
	}
	layout.endLayout();

	if(lastLineStart < text.length()) {
		const QString rest = text.mid(lastLineStart).trimmed();
		lines.append(fits ? rest : metrics.elidedText(rest, Qt::ElideRight, width));
	}
	return lines.join('\n');
}

QSize ElidedLabel::sizeHint() const { return minimumSizeHint(); }

// the label asks for one short line: the tile decides its size, the text follows
QSize ElidedLabel::minimumSizeHint() const
{
	const QFontMetrics metrics(font());
	const QMargins margins = contentsMargins();
	return QSize(metrics.horizontalAdvance("W…") + margins.left() + margins.right(),
		     metrics.height() + margins.top() + margins.bottom());
}

bool ElidedLabel::hasHeightForWidth() const { return false; }

void ElidedLabel::resizeEvent(QResizeEvent *event)
{
	QLabel::resizeEvent(event);
	updateShownText();
}

void ElidedLabel::changeEvent(QEvent *event)
{
	QLabel::changeEvent(event);
	if(event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
		updateShownText();
	}
}

void ElidedLabel::updateShownText()
{
	const QRect area = contentsRect();
	const int lineSpacing = QFontMetrics(font()).lineSpacing();
	const int maxLines = lineSpacing > 0 ? area.height() / lineSpacing : 1;
	const QString shown = elide(m_fullText, font(), area.width(), maxLines);
	if(shown != text()) {
		setText(shown);
	}
}
