/*
 * Copyright (c) 2021 Analog Devices Inc.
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

package org.adi.scopy;

// Qt6: the bindings package is org.qtproject.qt.android.bindings (Qt5 used qt5).
import org.qtproject.qt.android.bindings.QtApplication;

import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.system.Os;
import android.system.ErrnoException;
import android.util.Log;

public class ScopyApplication extends QtApplication {

  private static final String TAG = "ScopyApplication";

  @Override
  public void onCreate() {
    Log.d(TAG, "QtApplication started");
    String appData = getFilesDir() + "/appdata";
    Log.d(TAG, "SourceDir: " + getApplicationInfo().sourceDir);
    Log.d(TAG, "Public SourceDir: " + getApplicationInfo().publicSourceDir);
    String libdir = getApplicationInfo().nativeLibraryDir;
    Log.d(TAG, "Native Library dir:" + libdir);
    Log.d(TAG, "Application data dir:" + appData);
    Log.d(TAG, "Hello Scopy !");

    // scopyconfig.cpp resolves style/translations/packages under APPDATA. LD_LIBRARY_PATH lets
    // the extracted plugin .so's find their dependencies in nativeLibraryDir.
    try {
      Os.setenv("APPDATA", appData, true);
      Os.setenv("SCOPY_ASSETS_STAMP", assetsStamp(), true);
      Os.setenv("LD_LIBRARY_PATH", libdir, true);
      // Qt uses screen density as the device pixel ratio (3.0 at 480 dpi), tripling the fixed-px UI.
      Os.setenv("QT_SCALE_FACTOR", "0.5", true);
    } catch (ErrnoException x) {
      Log.e(TAG, "Cannot set environment variables", x);
    }

    super.onCreate();
  }

  private String assetsStamp() {
    try {
      PackageInfo info = getPackageManager().getPackageInfo(getPackageName(), 0);
      return info.getLongVersionCode() + "-" + info.lastUpdateTime;
    } catch (PackageManager.NameNotFoundException e) {
      Log.e(TAG, "Cannot read the package info", e);
      return "";
    }
  }

}
