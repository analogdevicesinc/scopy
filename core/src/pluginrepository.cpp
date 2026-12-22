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

#include "pluginrepository.h"
#include <pkg-manager/pkgmanager.h>

#ifdef Q_OS_WINDOWS
#include <windows.h>
#include <Winbase.h>
#endif

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QJsonDocument>
#include <QLibrary>
#include <QLoggingCategory>
#include <QPluginLoader>
#include <QtGlobal>

Q_LOGGING_CATEGORY(CAT_PLUGINREPOSTIORY, "PluginRepository");

using namespace scopy;

static QMap<QString, QString> &staticPluginPackages()
{
	static QMap<QString, QString> packages;
	return packages;
}

static bool isShadowedByStaticPlugin(const QString &file)
{
	if(staticPluginPackages().isEmpty() || !QLibrary::isLibrary(file)) {
		return false;
	}
	const QString className = QPluginLoader(file).metaData().value("className").toString();
	return !className.isEmpty() && staticPluginPackages().contains(className);
}

PluginRepository *PluginRepository::pinstance_{nullptr};

PluginRepository::PluginRepository(QObject *parent)
	: QObject(parent)
{
	pm = new PluginManager(this);
}

PluginRepository::~PluginRepository() {}

PluginRepository *PluginRepository::GetInstance()
{
	if(pinstance_ == nullptr) {
		pinstance_ = new PluginRepository(QApplication::instance());
	}
	return pinstance_;
}

void PluginRepository::init(QString location) { pinstance_->_init(location); }

void PluginRepository::_init(QString location)
{
	qInfo(CAT_PLUGINREPOSTIORY) << "initializing plugins from: " << location;
	const QString pluginMetaFileName = "plugin.json";
	QString pluginMetaFilePath = "";
	QFileInfoList plugins = PkgManager::listFilesInfo(QStringList() << "plugins");
	if(!location.isEmpty() && QFile::exists(location)) {
		QDir loc(location);
		plugins.append(loc.entryInfoList(QDir::Files));
	}
	QStringList pluginFiles;

	if(plugins.isEmpty()) {
		qWarning(CAT_PLUGINREPOSTIORY) << "Could not access any plugin files at: " << location;
	}

	for(const QFileInfo &p : std::as_const(plugins)) {
		if(p.fileName() == pluginMetaFileName) {
			pluginMetaFilePath = p.absoluteFilePath();
			continue;
		}
		if(isShadowedByStaticPlugin(p.absoluteFilePath())) {
			qWarning(CAT_PLUGINREPOSTIORY)
				<< "Skipping" << p.absoluteFilePath() << ": the plugin is linked statically";
			continue;
		}
		pluginFiles.append(p.absoluteFilePath());
	}

	// Plugins linked into the executable have no file: list them as "static:<class name>".
	// See PluginManager::loadPlugin().
	for(QObject *inst : QPluginLoader::staticInstances()) {
		if(qobject_cast<Plugin *>(inst)) { // the list also holds Qt's own static plugins
			pluginFiles.append(QString("static:%1").arg(inst->metaObject()->className()));
		}
	}

	if(!pluginMetaFilePath.isEmpty()) {
		QFile f(pluginMetaFilePath);
		f.open(QFile::ReadOnly);
		QString json = f.readAll();
		QJsonParseError err;
		QJsonDocument pluginMetaDocument = QJsonDocument::fromJson(json.toUtf8(), &err);
		if(err.error != QJsonParseError::NoError) {
			qCritical(CAT_PLUGINREPOSTIORY) << "JSON Parse error !" << err.errorString();
			qCritical(CAT_PLUGINREPOSTIORY) << json;
			qCritical(CAT_PLUGINREPOSTIORY) << QString(" ").repeated(err.offset) + "^";
		} else {
			qDebug(CAT_PLUGINREPOSTIORY) << "Found valid json @ " << pluginMetaFilePath;
		}
		metadata = pluginMetaDocument.object();
		pm->setMetadata(metadata);
	}

#ifdef Q_OS_WINDOWS
	// Qt6 drops the exe dir from the DLL search path; re-add it so plugins find their deps there.
	const QString appDir = QDir::toNativeSeparators(QApplication::applicationDirPath());
	qInfo(CAT_PLUGINREPOSTIORY) << "Windows DLL search: adding application dir to search path:" << appDir;
	if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)) {
		DWORD error = ::GetLastError();
		std::string message = std::system_category().message(error);
		qWarning(CAT_PLUGINREPOSTIORY)
			<< "SetDefaultDllDirectories failed - " << QString::fromStdString(message);
	} else {
		qInfo(CAT_PLUGINREPOSTIORY) << "SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS) ok";
	}
	if(!AddDllDirectory(reinterpret_cast<PCWSTR>(appDir.utf16()))) {
		DWORD error = ::GetLastError();
		std::string message = std::system_category().message(error);
		qWarning(CAT_PLUGINREPOSTIORY)
			<< "cannot add .exe folder to library search path - " << QString::fromStdString(message);
	} else {
		qInfo(CAT_PLUGINREPOSTIORY) << "AddDllDirectory ok for" << appDir;
	}
#endif

	pm->clear();
	pm->add(pluginFiles);
	pm->sort();
}

PluginManager *PluginRepository::getPluginManager() { return pinstance_->_getPluginManager(); }

PluginManager *PluginRepository::_getPluginManager() { return pm; }

QList<Plugin *> PluginRepository::getOriginalPlugins()
{
	PluginManager *pm = getPluginManager();
	return pm->getOriginalPlugins();
}

QList<Plugin *> PluginRepository::getPlugins(QString category)
{
	PluginManager *pm = getPluginManager();
	return pm->getPlugins(category);
}

QList<Plugin *> PluginRepository::getCompatiblePlugins(const QString &param, const QString &category,
						       const QStringList &backends)
{
	PluginManager *pm = getPluginManager();
	return pm->getCompatiblePlugins(param, category, backends);
}

QList<PluginInfo> PluginRepository::getPluginsInfo()
{
	PluginManager *pm = getPluginManager();
	return pm->getPluginsInfo();
}

Plugin *PluginRepository::getCompatiblePluginByName(const QString &param, const QString &category,
						    const QString &pluginName)
{
	PluginManager *pm = getPluginManager();
	const QList<Plugin *> plugins = pm->getCompatiblePlugins(param, category);
	for(Plugin *p : plugins) {
		if(p->name() == pluginName) {
			return p;
		}
	}
	return nullptr;
}

void PluginRepository::registerStaticPluginPackage(const QString &pluginClass, const QString &packageName)
{
	staticPluginPackages().insert(pluginClass, packageName);
}

bool PluginRepository::isStatic(const QString &pluginFile) { return pluginFile.startsWith("static:"); }

QString PluginRepository::packageName(const QString &pluginFile)
{
	const QString staticPrefix("static:");
	if(pluginFile.startsWith(staticPrefix)) {
		const QString className = pluginFile.mid(staticPrefix.size()).section("::", -1);
		return staticPluginPackages().value(className);
	}
	return PkgManager::reverseSearch(pluginFile).baseName();
}

#include "moc_pluginrepository.cpp"
