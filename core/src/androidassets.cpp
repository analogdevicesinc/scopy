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

#include "androidassets.h"

#ifdef __ANDROID__
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QLoggingCategory>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(CAT_ANDROID_ASSETS, "AndroidAssets")

static const QString ASSETS_ROOT = "assets:/";
static const QString STAMP_FILE = ".assets_stamp";
static const QString PACKAGES_DIR = "packages";
static const QStringList DATA_DIRS = {"style", "translations"};

static QStringList bundledPackages()
{
	return QDir(ASSETS_ROOT + PACKAGES_DIR).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
}

static bool isInstalled(const QDir &root, const QByteArray &stamp)
{
	QFile stampFile(root.filePath(STAMP_FILE));
	if(!stampFile.open(QIODevice::ReadOnly) || stampFile.readAll().trimmed() != stamp) {
		return false;
	}
	for(const QString &dir : DATA_DIRS) {
		if(!root.exists(dir)) {
			return false;
		}
	}
	for(const QString &pkg : bundledPackages()) {
		if(!root.exists(PACKAGES_DIR + "/" + pkg + "/MANIFEST.json")) {
			return false;
		}
	}
	return true;
}

static bool copyTree(const QString &src, const QString &dst)
{
	if(!QDir(src).exists()) {
		qWarning(CAT_ANDROID_ASSETS) << "Missing asset directory" << src;
		return false;
	}

	QDir(dst).removeRecursively();
	if(!QDir().mkpath(dst)) {
		qWarning(CAT_ANDROID_ASSETS) << "Cannot create" << dst;
		return false;
	}

	bool ok = true;
	QDirIterator it(src, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while(it.hasNext()) {
		const QString path = it.next();
		const QString target = dst + path.mid(src.length());
		if(it.fileInfo().isDir()) {
			ok = QDir().mkpath(target) && ok;
			continue;
		}

		QDir().mkpath(QFileInfo(target).absolutePath());
		if(!QFile::copy(path, target)) {
			qWarning(CAT_ANDROID_ASSETS) << "Cannot copy" << path << "to" << target;
			ok = false;
			continue;
		}

		QFile::Permissions perms = QFile::ReadOwner | QFile::WriteOwner;
		if(target.endsWith(".so")) {
			perms |= QFile::ExeOwner;
		}
		QFile::setPermissions(target, perms);
	}
	return ok;
}

static void removeLegacyCacheCopy()
{
	const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
	for(const QString &dir : DATA_DIRS + QStringList{PACKAGES_DIR}) {
		QDir(cache + "/" + dir).removeRecursively();
	}
}
#endif

using namespace scopy;

void AndroidAssets::install()
{
#ifdef __ANDROID__
	const QString appData = QString::fromLocal8Bit(qgetenv("APPDATA"));
	const QByteArray stamp = qgetenv("SCOPY_ASSETS_STAMP");
	if(appData.isEmpty()) {
		qWarning(CAT_ANDROID_ASSETS) << "APPDATA is not set, assets are not installed";
		return;
	}

	QDir root(appData);
	if(!stamp.isEmpty() && isInstalled(root, stamp)) {
		qInfo(CAT_ANDROID_ASSETS) << "Assets are up to date in" << appData;
		return;
	}

	QElapsedTimer timer;
	timer.start();
	QFile::remove(root.filePath(STAMP_FILE));

	bool ok = true;
	for(const QString &dir : DATA_DIRS) {
		ok = copyTree(ASSETS_ROOT + dir, root.filePath(dir)) && ok;
	}
	for(const QString &pkg : bundledPackages()) {
		const QString pkgPath = PACKAGES_DIR + "/" + pkg;
		ok = copyTree(ASSETS_ROOT + pkgPath, root.filePath(pkgPath)) && ok;
	}
	removeLegacyCacheCopy();

	if(!ok || stamp.isEmpty()) {
		qWarning(CAT_ANDROID_ASSETS) << "Assets installed incompletely in" << appData
					     << ", they will be installed again on the next launch";
		return;
	}

	QFile stampFile(root.filePath(STAMP_FILE));
	if(!stampFile.open(QIODevice::WriteOnly | QIODevice::Truncate) || stampFile.write(stamp) != stamp.size()) {
		qWarning(CAT_ANDROID_ASSETS) << "Cannot write" << stampFile.fileName();
		return;
	}
	qInfo(CAT_ANDROID_ASSETS) << "Installed assets in" << appData << "in" << timer.elapsed() << "ms";
#endif
}
