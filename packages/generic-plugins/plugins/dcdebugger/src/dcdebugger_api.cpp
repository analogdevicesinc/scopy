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

#include "dcdebugger_api.h"

#include "componenttreemodel.h"
#include "dcdebuggerplugin.h"
#include "dcdebuggertool.h"
#include "log/codegeneratorpanel.h"
#include "log/commandlogmodel.h"
#include "log/commandlogview.h"
#include "nodepanel.h"
#include "nodeviewregistry.h"
#include "ping/pingview.h"
#include "registers/registersession.h"
#include "registers/registerview.h"
#include "sidesplitter.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QStackedWidget>
#include <QTimer>

#include <component/attribute.h>
#include <component/attributereader.h>
#include <component/attributewriter.h>
#include <component/commandmonitor.h>
#include <component/connection.h>
#include <component/ping.h>
#include <gui/docking/dockwrapperinterface.h>
#include <menucombo.h>
#include <menuonoffswitch.h>
#include <pluginbase/preferences.h>
#include <pluginbase/scopyjs.h>
#include <qcoro/qcorotask.h>
#include <widgets/searchbar.h>

#include <optional>

Q_LOGGING_CATEGORY(CAT_DCDEBUGGER_API, "DCDebugger_API")

using namespace scopy;
using namespace scopy::dcdebugger;

DCDebugger_API *DCDebugger_API::s_api = nullptr;

namespace {
constexpr const char *API_NAME = "dcdebugger";

// Runs `trigger`, then the event loop until `finish(code)` or the timeout (code 1). A finish
// during `trigger` itself is kept: no wait then.
template <typename Arm>
int waitFor(int timeoutMs, Arm arm)
{
	QEventLoop loop;
	int rc = -1;
	auto finish = [&rc, &loop](int code) {
		if(rc < 0) {
			rc = code;
			loop.quit();
		}
	};
	arm(&loop, finish);
	if(rc < 0) {
		QTimer::singleShot(timeoutMs, &loop, [&finish]() { finish(1); });
		loop.exec();
	}
	return rc;
}

// The response of an async device command, or none on timeout. The UI keeps running meanwhile.
template <typename T>
std::optional<T> await(QCoro::Task<T> &&task, int timeoutMs)
{
	std::optional<T> result;
	waitFor(timeoutMs, [&](QEventLoop *loop, auto finish) {
		QCoro::connect(std::move(task), loop, [&result, finish](T &&value) {
			result.emplace(std::move(value));
			finish(0);
		});
	});
	return result;
}

QString originPath(const QObject *obj) { return obj ? component::CommandMonitor::originOf(obj).path : QString(); }

bool writeFile(const QString &path, const QString &text)
{
	QFile f(path);
	if(!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
		qWarning(CAT_DCDEBUGGER_API) << "Cannot write" << path << f.errorString();
		return false;
	}
	f.write(text.toUtf8());
	return true;
}

QString toJson(const QJsonArray &array)
{
	return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}
} // namespace

DCDebugger_API::DCDebugger_API()
	: ApiObject()
{}

DCDebugger_API *DCDebugger_API::attach(DCDebuggerPlugin *plugin)
{
	if(!s_api) {
		s_api = new DCDebugger_API();
		s_api->setObjectName(API_NAME);
		ScopyJS::GetInstance()->registerApi(s_api);
	}
	s_api->m_plugins.removeAll(plugin);
	s_api->m_plugins.append(plugin);
	s_api->m_current = plugin;
	return s_api;
}

void DCDebugger_API::detach(DCDebuggerPlugin *plugin)
{
	if(!s_api) {
		return;
	}
	s_api->m_plugins.removeAll(plugin);
	s_api->m_plugins.removeAll(nullptr);
	if(s_api->m_current == plugin || !s_api->m_current) {
		s_api->m_current = s_api->m_plugins.isEmpty() ? nullptr : s_api->m_plugins.last();
	}
	if(s_api->m_plugins.isEmpty()) {
		ScopyJS::GetInstance()->unregisterApi(s_api);
		delete s_api;
		s_api = nullptr;
	}
}

DCDebuggerTool *DCDebugger_API::tool() const
{
	if(!m_current || !m_current->m_tool) {
		qWarning(CAT_DCDEBUGGER_API) << "No connected device";
		return nullptr;
	}
	return m_current->m_tool;
}

NodePanel *DCDebugger_API::panel() const
{
	DCDebuggerTool *t = tool();
	return t ? qobject_cast<NodePanel *>(t->m_panels->currentWidget()) : nullptr;
}

template <typename View>
View *DCDebugger_API::view() const
{
	NodePanel *p = panel();
	if(!p) {
		return nullptr;
	}
	if(View *v = p->findChild<View *>()) {
		return v;
	}
	// A floating dock is not a child of the panel.
	for(DockWrapperInterface *dock : std::as_const(p->m_docks)) {
		if(auto *w = dynamic_cast<QWidget *>(dock)) {
			if(View *v = w->findChild<View *>()) {
				return v;
			}
		}
	}
	return nullptr;
}

QModelIndex DCDebugger_API::find(const QString &path, const QString &backend) const
{
	DCDebuggerTool *t = tool();
	if(!t) {
		return {};
	}
	const QModelIndex idx = t->m_model->indexOfOrigin(path, backend, 0);
	if(!idx.isValid()) {
		qWarning(CAT_DCDEBUGGER_API) << "No node" << path << (backend.isEmpty() ? QString() : "in " + backend);
	}
	return idx;
}

QObject *DCDebugger_API::node(const QString &path, const QString &backend) const
{
	const QModelIndex idx = find(path, backend);
	return idx.isValid() ? tool()->m_model->objectAt(idx) : nullptr;
}

CommandLogView *DCDebugger_API::log() const
{
	DCDebuggerTool *t = tool();
	return t ? t->m_log : nullptr;
}

#define REQUIRE_VIEW(Type, name, fail)                                                                                 \
	Type *name = view<Type>();                                                                                     \
	if(!name) {                                                                                                    \
		qWarning(CAT_DCDEBUGGER_API) << "The selected node has no" << #Type;                                   \
		return fail;                                                                                           \
	}

// Layout

QVariantMap DCDebugger_API::layout() const
{
	if(m_current && m_current->m_tool) {
		m_current->m_tool->storeLayout();
	}
	return layoutstate::values();
}

void DCDebugger_API::setLayout(const QVariantMap &layout)
{
	layoutstate::setValues(layout);
	if(m_current && m_current->m_tool) {
		m_current->m_tool->restoreLayout();
	}
}

void DCDebugger_API::resetLayout() { setLayout({}); }

// Devices

QStringList DCDebugger_API::getDevices() const
{
	QStringList uris;
	for(const QPointer<DCDebuggerPlugin> &p : m_plugins) {
		if(p) {
			uris.append(p->param());
		}
	}
	return uris;
}

QString DCDebugger_API::getDevice() const { return m_current ? m_current->param() : QString(); }

bool DCDebugger_API::setDevice(const QString &uri)
{
	for(const QPointer<DCDebuggerPlugin> &p : m_plugins) {
		if(p && p->param() == uri) {
			m_current = p;
			return true;
		}
	}
	qWarning(CAT_DCDEBUGGER_API) << "No connected device" << uri << "- connected:" << getDevices();
	return false;
}

QStringList DCDebugger_API::getTools() const { return m_current ? QStringList{"DC Debugger"} : QStringList(); }

// Tree

QStringList DCDebugger_API::getBackends() const
{
	if(!m_current || !m_current->m_conn) {
		return {};
	}
	QStringList ids;
	for(const component::BackendId &id : m_current->m_conn->backends()) {
		ids.append(id);
	}
	return ids;
}

QStringList DCDebugger_API::getNodes(const QString &backend) const
{
	DCDebuggerTool *t = tool();
	if(!t) {
		return {};
	}
	QStringList paths;
	ComponentTreeModel *model = t->m_model;
	std::function<void(const QModelIndex &)> walk = [&](const QModelIndex &parent) {
		for(int r = 0; r < model->rowCount(parent); ++r) {
			const QModelIndex idx = model->index(r, 0, parent);
			if(!model->isGroup(idx)) {
				if(QObject *obj = model->objectAt(idx)) {
					const CommandOrigin origin = component::CommandMonitor::originOf(obj);
					if(backend.isEmpty() || origin.backendId == backend) {
						paths.append(origin.path);
					}
				}
			}
			walk(idx);
		}
	};
	walk({});
	return paths;
}

bool DCDebugger_API::selectNode(const QString &path, const QString &backend)
{
	const QModelIndex idx = find(path, backend);
	if(!idx.isValid()) {
		return false;
	}
	tool()->selectIndex(idx);
	// The attribute editors are built a few at a time: let them come, then build what is left
	// (e.g. the panel is not shown), so a script never sees a half built panel.
	if(NodePanel *p = panel(); p && !p->isLoaded()) {
		waitFor(DEFAULT_TIMEOUT_MS, [p](QEventLoop *loop, auto finish) {
			QObject::connect(p, &NodePanel::loaded, loop, [finish]() { finish(0); });
		});
		if(NodePanel *again = panel()) {
			again->finishLoading();
		}
	}
	return true;
}

QString DCDebugger_API::getSelectedNode() const
{
	NodePanel *p = panel();
	return p ? originPath(p->node()) : QString();
}

QStringList DCDebugger_API::getViews() const
{
	NodePanel *p = panel();
	return p ? p->viewTitles() : QStringList();
}

QStringList DCDebugger_API::getRegisteredViews() const
{
	QStringList ids;
	for(NodeViewFactory *factory : NodeViewRegistry::instance()->factories()) {
		ids.append(factory->id());
	}
	return ids;
}

bool DCDebugger_API::setViewEnabled(const QString &id, bool enabled)
{
	if(!NodeViewRegistry::instance()->factory(id)) {
		qWarning(CAT_DCDEBUGGER_API) << "No view" << id << "- views:" << getRegisteredViews();
		return false;
	}
	Preferences::set(NodeViewRegistry::preferenceKey(id), enabled);
	return true;
}

bool DCDebugger_API::isViewEnabled(const QString &id) const
{
	return NodeViewRegistry::instance()->factory(id) && NodeViewRegistry::isEnabled(id);
}

void DCDebugger_API::setFilter(const QString &text)
{
	if(DCDebuggerTool *t = tool()) {
		t->m_search->getLineEdit()->setText(text);
	}
}

QString DCDebugger_API::getFilter() const
{
	DCDebuggerTool *t = tool();
	return t ? t->m_search->getLineEdit()->text() : QString();
}

void DCDebugger_API::refresh()
{
	if(NodePanel *p = panel()) {
		p->refresh();
	}
}

void DCDebugger_API::rebuild()
{
	if(DCDebuggerTool *t = tool()) {
		t->rebuild();
	}
}

// Attributes

QStringList DCDebugger_API::getAttributes(const QString &path, const QString &backend) const
{
	QObject *obj = node(path, backend);
	if(!obj) {
		return {};
	}
	QStringList paths;
	for(component::Attribute *attr :
	    obj->findChildren<component::Attribute *>(QString(), Qt::FindDirectChildrenOnly)) {
		paths.append(originPath(attr));
	}
	return paths;
}

QString DCDebugger_API::readAttribute(const QString &path, const QString &backend, int timeoutMs)
{
	auto *attr = qobject_cast<component::Attribute *>(node(path, backend));
	if(!attr || !attr->readCapability()) {
		qWarning(CAT_DCDEBUGGER_API) << path << "is not a readable attribute";
		return {};
	}
	const auto response = await(attr->readCapability()->readAsync(), timeoutMs);
	if(!response) {
		qWarning(CAT_DCDEBUGGER_API) << "Reading" << path << "timed out";
		return {};
	}
	if(!*response) {
		qWarning(CAT_DCDEBUGGER_API) << "Reading" << path << "failed:" << response->error().errorString();
		return {};
	}
	return attr->cachedValue();
}

bool DCDebugger_API::writeAttribute(const QString &path, const QString &value, const QString &backend, int timeoutMs)
{
	auto *attr = qobject_cast<component::Attribute *>(node(path, backend));
	if(!attr || !attr->writeCapability()) {
		qWarning(CAT_DCDEBUGGER_API) << path << "is not a writable attribute";
		return false;
	}
	const auto response = await(attr->writeCapability()->writeAsync(value), timeoutMs);
	if(!response) {
		qWarning(CAT_DCDEBUGGER_API) << "Writing" << path << "timed out";
		return false;
	}
	if(!*response) {
		qWarning(CAT_DCDEBUGGER_API) << "Writing" << path << "failed:" << response->error().errorString();
		return false;
	}
	return true;
}

QString DCDebugger_API::getCachedValue(const QString &path, const QString &backend) const
{
	auto *attr = qobject_cast<component::Attribute *>(node(path, backend));
	return attr ? attr->cachedValue() : QString();
}

QStringList DCDebugger_API::getAttributeOptions(const QString &path, const QString &backend) const
{
	auto *attr = qobject_cast<component::Attribute *>(node(path, backend));
	return attr ? attr->options() : QStringList();
}

// Registers

QStringList DCDebugger_API::getRegisterTargets() const
{
	REQUIRE_VIEW(RegisterView, v, {});
	QStringList targets;
	for(int i = 0; i < v->m_target->combo()->count(); ++i) {
		targets.append(v->m_target->combo()->itemText(i));
	}
	return targets;
}

bool DCDebugger_API::setRegisterTarget(int index)
{
	REQUIRE_VIEW(RegisterView, v, false);
	if(index < 0 || index >= v->m_target->combo()->count()) {
		qWarning(CAT_DCDEBUGGER_API)
			<< "Invalid register target" << index << "- targets:" << getRegisterTargets();
		return false;
	}
	v->m_target->combo()->setCurrentIndex(index);
	return true;
}

QString DCDebugger_API::readRegister(const QString &address, int timeoutMs)
{
	REQUIRE_VIEW(RegisterView, v, {});
	RegisterSession *session = v->m_session;
	uint32_t addr = 0;
	if(!session->canRead() || !RegisterSession::parseHex(address, session->addressBits(), addr)) {
		qWarning(CAT_DCDEBUGGER_API) << "Cannot read register" << address;
		return {};
	}
	v->m_address->setText(RegisterSession::hex(addr, session->addressBits()));
	uint32_t value = 0;
	const int rc = waitFor(timeoutMs, [&](QEventLoop *loop, auto finish) {
		connect(session, &RegisterSession::readDone, loop, [&value, addr, finish](uint32_t a, uint32_t val) {
			if(a == addr) {
				value = val;
				finish(0);
			}
		});
		connect(session, &RegisterSession::entryAdded, loop, [addr, finish](const RegisterEntry &e) {
			if(e.address == addr && !e.ok) {
				finish(2);
			}
		});
		session->read(addr);
	});
	if(rc != 0) {
		qWarning(CAT_DCDEBUGGER_API) << "Reading register" << address << (rc == 1 ? "timed out" : "failed");
		return {};
	}
	return RegisterSession::hex(value, session->valueBits());
}

bool DCDebugger_API::writeRegister(const QString &address, const QString &value, int timeoutMs)
{
	REQUIRE_VIEW(RegisterView, v, false);
	RegisterSession *session = v->m_session;
	uint32_t addr = 0;
	uint32_t val = 0;
	if(!session->canWrite() || !RegisterSession::parseHex(address, session->addressBits(), addr) ||
	   !RegisterSession::parseHex(value, session->valueBits(), val)) {
		qWarning(CAT_DCDEBUGGER_API) << "Cannot write register" << address << "=" << value;
		return false;
	}
	v->m_address->setText(RegisterSession::hex(addr, session->addressBits()));
	v->m_value->setText(RegisterSession::hex(val, session->valueBits()));
	const int rc = waitFor(timeoutMs, [&](QEventLoop *loop, auto finish) {
		connect(session, &RegisterSession::entryAdded, loop, [addr, finish](const RegisterEntry &e) {
			if(e.address == addr && e.op == QLatin1String("write")) {
				finish(e.ok ? 0 : 2);
			}
		});
		session->write(addr, val);
	});
	if(rc != 0) {
		qWarning(CAT_DCDEBUGGER_API) << "Writing register" << address << (rc == 1 ? "timed out" : "failed");
	}
	return rc == 0;
}

// Ping

bool DCDebugger_API::ping(int timeoutMs)
{
	REQUIRE_VIEW(PingView, v, false);
	if(!v->m_ping) {
		return false;
	}
	const auto response = await(v->m_ping->checkReachableAsync(), timeoutMs);
	if(!response) {
		qWarning(CAT_DCDEBUGGER_API) << "Ping timed out";
		return false;
	}
	QCoreApplication::processEvents(); // the outcome is reported through reachabilityChecked
	return bool(*response) && v->m_ping->lastReachable();
}

bool DCDebugger_API::setPingMonitoring(bool enabled)
{
	REQUIRE_VIEW(PingView, v, false);
	v->m_monitoring->onOffswitch()->setChecked(enabled);
	return true;
}

// Command log

bool DCDebugger_API::setLogEnabled(bool enabled)
{
	CommandLogView *l = log();
	if(!l) {
		return false;
	}
	l->m_log->onOffswitch()->setChecked(enabled);
	return l->isRecording() == enabled;
}

bool DCDebugger_API::isLogEnabled() const
{
	CommandLogView *l = log();
	return l && l->isRecording();
}

void DCDebugger_API::clearLog()
{
	if(CommandLogView *l = log()) {
		l->m_clearBtn->click();
	}
}

int DCDebugger_API::getLogEntryCount() const
{
	CommandLogView *l = log();
	return l ? l->model()->entryCount() : 0;
}

QString DCDebugger_API::getLogCsv() const
{
	CommandLogView *l = log();
	return l ? l->model()->toCsv() : QString();
}

bool DCDebugger_API::exportLogCsv(const QString &path) const
{
	CommandLogView *l = log();
	return l && writeFile(path, l->model()->toCsv());
}

void DCDebugger_API::setLogFilter(const QString &component, const QString &library, const QString &function,
				  bool errorsOnly)
{
	CommandLogView *l = log();
	if(!l) {
		return;
	}
	l->m_component->setText(component);
	l->m_library->setText(library);
	l->m_function->setText(function);
	l->m_errorsOnly->onOffswitch()->setChecked(errorsOnly);
	l->applyFilter();
}

QStringList DCDebugger_API::getCodeLanguages()
{
	CommandLogView *l = log();
	if(!l) {
		return {};
	}
	l->refreshCodeGenerator();
	return l->m_codegen->languages();
}

QString DCDebugger_API::generateCode(const QString &language)
{
	CommandLogView *l = log();
	if(!l) {
		return {};
	}
	l->refreshCodeGenerator();
	if(!language.isEmpty()) {
		if(!l->m_codegen->languages().contains(language)) {
			qWarning(CAT_DCDEBUGGER_API)
				<< "Invalid language" << language << "- valid:" << l->m_codegen->languages();
			return {};
		}
		l->m_codegen->setLanguage(language);
	}
	return l->m_codegen->script();
}

bool DCDebugger_API::saveCode(const QString &path, const QString &language)
{
	CommandLogView *l = log();
	if(!l || generateCode(language).isEmpty()) {
		return false;
	}
	return l->m_codegen->saveTo(path);
}

#include "moc_dcdebugger_api.cpp"
