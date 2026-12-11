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

#include "v1contextops.h"
#include "core/calltrace.h"
#include <iio/iio.h>
#include <cerrno>

namespace scopy::iio {

#ifdef __EMSCRIPTEN__
// iiod sends Linux errno values, and Emscripten's ENOENT/ENOSYS differ from them
static constexpr int kEnoent = 2;
static constexpr int kEnosys = 38;
#else
static constexpr int kEnoent = ENOENT;
static constexpr int kEnosys = ENOSYS;
#endif

static iio_context *ctx(ContextHandle h) { return static_cast<iio_context *>(h.ptr); }

ContextHandle V1ContextOps::createContext(const QString &uri, const ContextParams &params)
{
	iio_context_params iioParams = {};
	iioParams.timeout_ms = params.timeoutMs;
	QByteArray uriBytes = uri.toUtf8();
	iio_context *c =
		DC_TRACE_EX("libiio", "iio_create_context", nullptr,
			    iio_create_context(&iioParams, uriBytes.constData()), iio_err(dcRc), CallTrace::outOf(dcRc),
			    CallArg::string("uri", uri), CallArg::integer("timeout_ms", params.timeoutMs));
	if(iio_err(c)) {
		return {};
	}
	return {c};
}

void V1ContextOps::destroyContext(ContextHandle h)
{
	if(h.ptr) {
		DC_TRACE("libiio", "iio_context_destroy", h.ptr, iio_context_destroy(ctx(h)));
	}
}

QString V1ContextOps::name(ContextHandle h) const
{
	const char *n = iio_context_get_name(ctx(h));
	return n ? QString::fromUtf8(n) : QString();
}

QString V1ContextOps::description(ContextHandle h) const
{
	const char *d = iio_context_get_description(ctx(h));
	return d ? QString::fromUtf8(d) : QString();
}

void V1ContextOps::version(ContextHandle h, unsigned int &major, unsigned int &minor, QString &tag) const
{
	const char *s = iio_context_get_version_tag(ctx(h));
	major = iio_context_get_version_major(ctx(h));
	minor = iio_context_get_version_minor(ctx(h));
	tag = s ? QString::fromUtf8(s) : QString();
}

ContextVersion V1ContextOps::getVersion(ContextHandle h) const
{
	ContextVersion v;
	const char *s = iio_context_get_version_tag(ctx(h));
	v.major = iio_context_get_version_major(ctx(h));
	v.minor = iio_context_get_version_minor(ctx(h));
	v.gitTag = s ? QString::fromUtf8(s) : QString();
	return v;
}

unsigned int V1ContextOps::devicesCount(ContextHandle h) const { return iio_context_get_devices_count(ctx(h)); }

DeviceHandle V1ContextOps::getDevice(ContextHandle h, unsigned int index) const
{
	return {const_cast<iio_device *>(iio_context_get_device(ctx(h), index))};
}

DeviceHandle V1ContextOps::findDevice(ContextHandle h, const QString &name) const
{
	return {const_cast<iio_device *>(iio_context_find_device(ctx(h), name.toUtf8().constData()))};
}

unsigned int V1ContextOps::attrsCount(ContextHandle h) const { return iio_context_get_attrs_count(ctx(h)); }

QString V1ContextOps::attrName(ContextHandle h, unsigned int index) const
{
	const struct iio_attr *attr = iio_context_get_attr(ctx(h), index);
	const char *s = iio_attr_get_name(attr);
	return s ? QString::fromUtf8(s) : QString();
}

bool V1ContextOps::ping(ContextHandle h) const
{
	if(iio_context_get_devices_count(ctx(h)) == 0) {
		return true;
	}
	const iio_device *dev = iio_context_get_device(ctx(h), 0);
	if(!dev) {
		return false;
	}
	// The trigger lookup is the one round trip of the ping.
	const iio_device *trig = DC_TRACE_EX("libiio", "iio_device_get_trigger", dev, iio_device_get_trigger(dev),
					     iio_err(dcRc), CallOut());
	int err = iio_err(trig);
	// -ENOSYS: the server answered but has no trigger support (e.g. iiod-emu).
	return err == 0 || err == -kEnoent || err == -kEnosys;
}

} // namespace scopy::iio
