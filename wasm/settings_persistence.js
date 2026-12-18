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

// Keeps Scopy's settings (everything under the XDG config folder) in the browser's IndexedDB across page loads.
(function () {
  if (typeof window === 'undefined') return; // pthread workers have no window and must not touch the filesystem

  // stop the worker threads when the page goes away, so the browser can release their memory sooner
  window.addEventListener('pagehide', function () {
    try { PThread.terminateAllThreads(); } catch (e) { console.warn('Scopy: terminateAllThreads failed', e); }
  });

  var configDir = '/home/web_user/.config';

  Module['preRun'] = Module['preRun'] || [];
  if (typeof Module['preRun'] === 'function') Module['preRun'] = [Module['preRun']];
  Module['preRun'].push(function () {
    FS.mkdirTree(configDir);
    FS.mount(IDBFS, {}, configDir);

    // the settings have to be in place before Scopy reads them
    addRunDependency('scopy-settings');
    FS.syncfs(true, function (err) {
      if (err) console.warn('Scopy: could not load the saved settings', err);
      removeRunDependency('scopy-settings');
    });
  });

  var saving = false;
  var saveAgain = false;
  function save() {
    if (saving) {
      saveAgain = true;
      return;
    }
    saving = true;
    FS.syncfs(false, function (err) {
      if (err) console.warn('Scopy: could not save the settings', err);
      saving = false;
      if (saveAgain) {
        saveAgain = false;
        save();
      }
    });
  }

  // syncfs only writes the files that changed, so saving on a timer is cheap
  setInterval(function () {
    if (FS.root) save();
  }, 5000);
  window.addEventListener('pagehide', save);
  document.addEventListener('visibilitychange', function () {
    if (document.visibilityState === 'hidden') save();
  });
})();
