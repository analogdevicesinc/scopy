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

#pragma once

#include <QList>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

namespace scopy::adalm2000::sweep {

struct Sweep
{
	double sampleRate{1e6};
	int bufferSize{1000};
	int plotWindow{1000};
	int delay{0};

	double span() const { return plotWindow / sampleRate; }
	double timeBase(int divs) const { return span() / divs; }
	double position() const { return (delay + plotWindow / 2.0) / sampleRate; }

	bool operator==(const Sweep &o) const
	{
		return sampleRate == o.sampleRate && bufferSize == o.bufferSize && plotWindow == o.plotWindow &&
			delay == o.delay;
	}
};

struct Limits
{
	QList<double> rates;
	int minSamples{100};
	int maxBuffer{1 << 20};
	int maxWindow{1 << 20};
	int timeBaseSamples{1 << 16};
	int delayMin{-8192};
	int delayMax{8191};
	double streamTimeBase{0.0};
};

inline constexpr int STREAM_BUFFERS_PER_WINDOW = 10;
inline constexpr int MIN_KERNEL_BUFFERS = 4;
inline constexpr int MAX_KERNEL_BUFFERS = 64;
inline constexpr long long MAX_KERNEL_SAMPLES = MAX_KERNEL_BUFFERS * (1LL << 21);

inline unsigned kernelBuffers(long long window, int buffer)
{
	if(window <= buffer) {
		return 1;
	}
	const long long needed = (window + buffer - 1) / buffer;
	const long long fit = std::min<long long>(MAX_KERNEL_BUFFERS, MAX_KERNEL_SAMPLES / buffer);
	return static_cast<unsigned>(std::clamp<long long>(needed, MIN_KERNEL_BUFFERS, fit));
}

inline QList<double> series125(double min, double max)
{
	QList<double> out;
	for(double decade = 1.0; decade <= max; decade *= 10.0) {
		for(double m : {1.0, 2.0, 5.0}) {
			const double r = m * decade;
			if(r >= min && r <= max) {
				out.append(r);
			}
		}
	}
	return out;
}

inline int align4(long long n, long long lo, long long hi)
{
	const long long q = n >= 0 ? (n + 2) / 4 : -((-n + 1) / 4);
	const long long first = lo >= 0 ? (lo + 3) / 4 : -(-lo / 4);
	const long long last = hi >= 0 ? hi / 4 : -((-hi + 3) / 4);
	return static_cast<int>(4 * std::clamp(q, first, last));
}

inline Sweep normalized(Sweep s, const Limits &l)
{
	s.sampleRate = std::clamp(s.sampleRate, l.rates.first(), l.rates.last());
	s.bufferSize = align4(s.bufferSize, l.minSamples, l.maxBuffer);
	s.plotWindow = align4(s.plotWindow, s.bufferSize, std::max(l.maxWindow, s.bufferSize));
	s.delay = align4(s.delay, l.delayMin, l.delayMax);
	return s;
}

inline Sweep withWindow(Sweep s, int buffer, int window, const Limits &l)
{
	const double frac = s.plotWindow > 0 ? double(s.delay) / s.plotWindow : 0.0;
	s.bufferSize = buffer;
	s.plotWindow = window;
	s = normalized(s, l);
	s.delay = align4(std::lround(frac * s.plotWindow), l.delayMin, l.delayMax);
	return s;
}

inline Sweep withBuffer(const Sweep &s, int buffer, const Limits &l)
{
	const bool streaming = s.plotWindow > s.bufferSize;
	return withWindow(s, buffer, streaming ? std::max(s.plotWindow, buffer) : buffer, l);
}

inline Sweep fromTimeBase(double secPerDiv, double position, int divs, const Limits &l)
{
	const double span = secPerDiv * divs;
	if(l.streamTimeBase > 0 && secPerDiv >= l.streamTimeBase * (1 - 1e-9)) {
		double rate = l.rates.first();
		for(double r : l.rates) {
			if(span * r <= l.timeBaseSamples) {
				rate = r;
			}
		}
		Sweep s;
		s.sampleRate = rate;
		s.plotWindow =
			static_cast<int>(std::clamp(std::llround(span * rate), static_cast<long long>(l.minSamples),
						    static_cast<long long>(l.maxWindow)));
		s.bufferSize = std::clamp(s.plotWindow / STREAM_BUFFERS_PER_WINDOW, l.minSamples, l.maxBuffer);
		s.delay = 0;
		return normalized(s, l);
	}
	auto window = [&](double rate) {
		return static_cast<int>(std::clamp(std::llround(span * rate), static_cast<long long>(l.minSamples),
						   static_cast<long long>(l.timeBaseSamples)));
	};
	auto delay = [&](double rate) { return std::llround(position * rate - window(rate) / 2.0); };
	double rate = l.rates.first();
	for(double r : l.rates) {
		const long long d = delay(r);
		if(span * r <= l.timeBaseSamples && d >= l.delayMin && d <= l.delayMax) {
			rate = r;
		}
	}
	Sweep s;
	s.sampleRate = rate;
	s.bufferSize = window(rate);
	s.plotWindow = s.bufferSize;
	s.delay = static_cast<int>(
		std::clamp(delay(rate), static_cast<long long>(l.delayMin), static_cast<long long>(l.delayMax)));
	return normalized(s, l);
}

} // namespace scopy::adalm2000::sweep
