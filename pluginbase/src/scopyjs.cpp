/*
 * Copyright (c) 2019 Analog Devices Inc.
 *
 * This file is part of Scopy
 * (see http://www.github.com/analogdevicesinc/scopy).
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
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "scopyjs.h"

#include "jsfileio.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QMetaProperty>
#include <QThread>
#include <QtConcurrent>

#include <common/common.h>
#include <preferences.h>
#include <iostream>
#include <thread>
#include <unistd.h>

Q_LOGGING_CATEGORY(CAT_JS, "Scopy_JS")

using std::cout;
using namespace scopy;

QLoggingCategory::CategoryFilter ScopyJS::oldCategoryFilter{nullptr};

ScopyJS *ScopyJS::pinstance_{nullptr};
ScopyJS::ScopyJS(QObject *parent)
	: QObject(parent)
{}

ScopyJS::~ScopyJS() { cleanupMcpServer(); }

ScopyJS *ScopyJS::GetInstance()
{
	if(pinstance_ == nullptr) {
		pinstance_ = new ScopyJS(QApplication::instance()); // singleton has the app as parent
		pinstance_->init();
	}
	return pinstance_;
}

void ScopyJS::exit() { QApplication::closeAllWindows(); }

void ScopyJS::init()
{
	QJSValue js_obj = m_engine.newQObject(this);
	auto meta = metaObject();
	input = "";

	for(int i = meta->methodOffset(); i < meta->methodCount(); i++) {
		QString name(meta->method(i).name());

		m_engine.globalObject().setProperty(name, js_obj.property(name));
	}

	m_engine.globalObject().setProperty(
		"inspect()", m_engine.evaluate("(function(o) { for (var each in o) { print(each); } })"));
	m_engine.installExtensions(QJSEngine::ConsoleExtension);
	m_engine.globalObject().setProperty("fileIO", m_engine.newQObject(new JsFileIo(this)));

	if(isatty(STDIN_FILENO)) {
		// verify if stdin is a true TTY - prevents QtCreator Application output from flooding the application
		// notifier->setEnabled(false);
		notifier = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read);
		connect(notifier, &QSocketNotifier::activated, this, [this]() { hasText(); });
	}

	if(Preferences::get("general_mcp_server_enabled").toBool()) {
		initMcpServer();
	}

	Preferences *prefs = Preferences::GetInstance();
	connect(prefs, &Preferences::preferenceChanged, this, [this](QString key, QVariant val) {
		if(key == "general_mcp_server_enabled") {
			if(val.toBool()) {
				initMcpServer();
			} else {
				cleanupMcpServer();
			}
		}
	});
}

void ScopyJS::returnToApplication()
{
	bool done;
	connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, [&done]() { done = true; });

	while(!done) {
		QCoreApplication::processEvents();
		QThread::msleep(1);
	}
}

void ScopyJS::suppressScopyMessages(bool b)
{
	if(b) {
		QLoggingCategory::installFilter(jsCategoryFilter);
	} else {
		QLoggingCategory::installFilter(oldCategoryFilter);
	}
}

QJSEngine *ScopyJS::engine() { return &m_engine; }

QString ScopyJS::errorText(const QJSValue &error)
{
	const QString text = error.toString();
	const QJSValue line = error.property("lineNumber");
	if(line.isUndefined()) {
		return text;
	}
	const QString file = error.property("fileName").toString();
	if(file.isEmpty() || file == "undefined") {
		return text + " at line " + line.toString();
	}
	return text + " at " + file + ":" + line.toString();
}

void ScopyJS::logPendingError()
{
	if(m_engine.hasError()) {
		qWarning(CAT_JS).noquote() << errorText(m_engine.catchError());
	}
}

void ScopyJS::registerApi(ApiObject *obj) { registerApi(obj, m_engine.globalObject()); }

void ScopyJS::unregisterApi(ApiObject *obj) { unregisterApi(obj, m_engine.globalObject()); }

void ScopyJS::registerApi(ApiObject *obj, QJSValue parentObj)
{
	auto newjsobj = m_engine.newQObject(obj);
	parentObj.setProperty(obj->objectName(), newjsobj);

	//	auto meta = obj->metaObject();

	//	for (int i = meta->propertyOffset();
	//			i < meta->propertyCount(); i++) {
	//		auto prop = meta->property(i);

	//		auto data = prop.read(obj);
	//		if (data.canConvert<ApiObject *>()) {
	//			registerApi(data.value<ApiObject*>(),newjsobj);
	//		}
	//	}

	//	QList<ApiObject*> list = obj->findChildren<ApiObject*>(QString(),Qt::FindDirectChildrenOnly);
	//	for(auto &&apiobj : list) {
	//		registerApi(apiobj,newjsobj);
	//	}
}

void ScopyJS::unregisterApi(ApiObject *obj, QJSValue parentObj) { parentObj.deleteProperty(obj->objectName()); }

void ScopyJS::sleep(unsigned long s) { msleep(s * 1000); }

void ScopyJS::msleep(unsigned long ms)
{
	QElapsedTimer timer;

	timer.start();
	while(!timer.hasExpired(ms)) {
		QCoreApplication::processEvents();
		QThread::msleep(1);
	}
}

QString ScopyJS::printToConsole(const QString &text)
{
	cout << text.toStdString() << std::endl;
	return text;
}

QString ScopyJS::readFromConsole(const QString &request)
{
	done = false;
	input = "";

	std::cout << request.toStdString() << std::endl;
	connect(&watcher, &QFutureWatcher<QString>::finished, this, [&]() {
		input = watcher.result();
		done = true;
	});
	future = QtConcurrent::run(std::bind(&ScopyJS::readInput, this));
	watcher.setFuture(future);

	do {
		QCoreApplication::processEvents();
		QThread::msleep(10);
	} while(!done && (input == ""));

	return input;
}

QString ScopyJS::readInput()
{
	std::string in;
	std::cin >> in;
	return QString::fromStdString(in);
}

void ScopyJS::hasText()
{
	QTextStream in(stdin);
	QTextStream out(stdout);

	QString str = in.readLine();
	js_cmd.append(str);

	qWarning() << str;
	unsigned int nb_open_braces = js_cmd.count(QChar('{'));
	unsigned int nb_closing_braces = js_cmd.count(QChar('}'));

	if(nb_open_braces == nb_closing_braces) {
		QJSValue val = m_engine.evaluate(js_cmd);

		if(val.isError()) {
			out << "Exception: " << errorText(val) << Qt::endl;
		} else if(!val.isUndefined()) {
			out << val.toString() << Qt::endl;
		}

		js_cmd.clear();
		out << "scopy > ";
	} else {
		js_cmd.append(QChar('\n'));

		out << "> ";
	}

	out.flush();
}

void ScopyJS::jsCategoryFilter(QLoggingCategory *category)
{
	if(oldCategoryFilter) {
		oldCategoryFilter(category);
	}
	category->setEnabled(QtDebugMsg, false);
	category->setEnabled(QtInfoMsg, false);
	category->setEnabled(QtWarningMsg, false);
	category->setEnabled(QtCriticalMsg, false);
	category->setEnabled(QtFatalMsg, false);

	if(qstrcmp(category->categoryName(), "Scopy_JS") == 0) {
		category->setEnabled(QtDebugMsg, true);
		category->setEnabled(QtInfoMsg, true);
		category->setEnabled(QtWarningMsg, true);
		category->setEnabled(QtCriticalMsg, true);
		category->setEnabled(QtFatalMsg, true);
	}

	if(qstrcmp(category->categoryName(), "Scopy_API") == 0) {
		category->setEnabled(QtWarningMsg, true);
	}
}

QJSValue ScopyJS::evaluateFile(const QString &path)
{
	QTextStream out(stdout);
	QFile file(path);
	if(!file.open(QFile::ReadOnly)) {
		out << "Unable to open the script file: " << path << Qt::endl;
		return "";
	}
	const QString scriptContent = getScriptContent(&file);
	QJSValue val = ScopyJS::GetInstance()->engine()->evaluate(scriptContent, path);
	if(val.isError()) {
		out << "Exception: " << errorText(val) << Qt::endl;
	} else if(!val.isUndefined()) {
		out << val.toString() << Qt::endl;
	}

	out.flush();

	return val;
}

const QString ScopyJS::getScriptContent(QFile *file)
{
	QTextStream stream(file);
	QString firstLine = stream.readLine();
	if(!firstLine.startsWith("#!"))
		stream.seek(0);

	QString content = stream.readAll();
	file->close();
	return content;
}

void ScopyJS::initMcpServer()
{
	QLocalServer::removeServer(MCP_SERVER_NAME);

	m_mcpServer = new QLocalServer(this);
	if(!m_mcpServer->listen(MCP_SERVER_NAME)) {
		qWarning(CAT_JS) << "MCP: Failed to start local server:" << m_mcpServer->errorString();
		delete m_mcpServer;
		m_mcpServer = nullptr;
		return;
	}

	connect(m_mcpServer, &QLocalServer::newConnection, this, &ScopyJS::onMcpConnection);
	qInfo(CAT_JS) << "MCP server listening on" << m_mcpServer->fullServerName();
}

void ScopyJS::onMcpConnection()
{
	while(m_mcpServer->hasPendingConnections()) {
		QLocalSocket *client = m_mcpServer->nextPendingConnection();
		if(!client)
			continue;

		// Wait for the command to arrive (short timeout — commands are tiny)
		if(!client->waitForReadyRead(5000)) {
			client->deleteLater();
			continue;
		}

		QByteArray data = client->readAll();
		QString cmd = QString::fromUtf8(data).trimmed();
		if(cmd.isEmpty()) {
			client->deleteLater();
			continue;
		}

		QJSValue val = m_engine.evaluate(cmd);
		QString result;
		if(val.isError()) {
			result = "ERROR:" + errorText(val);
		} else if(val.isUndefined()) {
			result = "OK:undefined";
		} else if((val.isArray() || val.isObject()) && !val.isQObject() && !val.isCallable()) {
			// toString() of a map is "[object Object]"; the MCP client needs the content.
			QJSValue json = m_engine.globalObject().property("JSON").property("stringify").call({val});
			result = "OK:" + (json.isString() ? json.toString() : val.toString());
		} else {
			result = "OK:" + val.toString();
		}

		client->write((result + "\n").toUtf8());
		client->flush();
		client->waitForBytesWritten(3000);
		client->disconnectFromServer();
		client->deleteLater();
	}
}

void ScopyJS::cleanupMcpServer()
{
	if(m_mcpServer) {
		m_mcpServer->close();
		delete m_mcpServer;
		m_mcpServer = nullptr;
	}
}

#include "moc_scopyjs.cpp"
