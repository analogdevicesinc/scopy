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

#include "scopypreferencespage.h"
#include <QTabWidget>
#include <QVBoxLayout>
#include <QPushButton>
#include <QLabel>
#include <QTabBar>
#include <QDesktopServices>
#include <QUrl>
#include <QCoreApplication>
#include <QScrollArea>
#include <QAbstractButton>
#include <QShortcut>
#include <QKeySequence>
#include <stylehelper.h>
#include <deviceautoconnect.h>
#include "gui/preferenceshelper.h"
#include <QFileDialog>
#include <style.h>
#include "application_restarter.h"
#include "smallOnOffSwitch.h"
#include <QDir>
#include <QDebug>
#include <QLoggingCategory>
#include <common/scopyconfig.h>
#include <translationsrepository.h>
#include <widgets/menucollapsesection.h>
#include <widgets/menusectionwidget.h>
#include <verticaltabwidget.h>
#include <mousewheelwidgetguard.h>

Q_LOGGING_CATEGORY(CAT_PREFERENCESPAGE, "ScopyPreferencesPage");

using namespace scopy;

namespace {
// Marks widgets hidden by the search filter, so widgets hidden by their owners are never re-shown
const char *SEARCH_HIDDEN_PROP = "prefSearchHidden";

bool matchesTokens(const QString &haystack, const QStringList &tokens)
{
	for(const QString &t : tokens) {
		if(!haystack.contains(t, Qt::CaseInsensitive)) {
			return false;
		}
	}
	return true;
}

QString searchableText(QWidget *w)
{
	QStringList parts;
	auto collect = [&parts](QWidget *x) {
		if(QLabel *l = qobject_cast<QLabel *>(x)) {
			parts.append(l->text());
		} else if(QAbstractButton *b = qobject_cast<QAbstractButton *>(x)) {
			parts.append(b->text());
		}
	};
	collect(w);
	const QList<QWidget *> children = w->findChildren<QWidget *>();
	for(QWidget *c : children) {
		collect(c);
	}
	return parts.join(' ');
}

bool hiddenByOwner(QWidget *w) { return w->isHidden() && !w->property(SEARCH_HIDDEN_PROP).toBool(); }

void setFilterVisible(QWidget *w, bool visible)
{
	if(visible) {
		if(w->property(SEARCH_HIDDEN_PROP).toBool()) {
			w->setProperty(SEARCH_HIDDEN_PROP, false);
			w->show();
		}
	} else if(!w->isHidden()) {
		w->setProperty(SEARCH_HIDDEN_PROP, true);
		w->hide();
	}
}
} // namespace

ScopyPreferencesPage::ScopyPreferencesPage(QWidget *parent)
	: QWidget(parent)
	, tabWidget(new VerticalTabWidget(this))
	, layout(new QVBoxLayout(this))
	, m_searchBar(nullptr)
	, m_noResultsLabel(nullptr)
{
	initUI();
	initRestartWidget();

	addHorizontalTab(buildGeneralPreferencesPage(), "General");
}

void ScopyPreferencesPage::initUI()
{
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	this->setLayout(layout);
	initSearchBar();
	layout->addWidget(tabWidget);

	m_noResultsLabel = new QWidget(this);
	QVBoxLayout *labelLay = new QVBoxLayout(m_noResultsLabel);
	QLabel *label = new QLabel("No preferences match the search.", this);
	label->setAlignment(Qt::AlignCenter);
	labelLay->addWidget(label);
	m_noResultsLabel->setVisible(false);
	layout->addWidget(m_noResultsLabel, 1);

	Style::setBackgroundColor(m_noResultsLabel, json::theme::background_subtle);
	Style::setBackgroundColor(tabWidget, json::theme::background_primary);
}

void ScopyPreferencesPage::initSearchBar()
{
	QWidget *container = new QWidget(this);
	QHBoxLayout *lay = new QHBoxLayout(container);
	lay->setContentsMargins(10, 10, 10, 10);
	Style::setBackgroundColor(container, json::theme::background_subtle);

	m_searchBar = new QLineEdit(container);
	m_searchBar->setPlaceholderText("Search preferences");
	m_searchBar->setClearButtonEnabled(true);
	m_searchBar->setMinimumHeight(31);
	Style::setStyle(m_searchBar, style::properties::widget::genericSearchBar);
	lay->addWidget(m_searchBar);
	layout->addWidget(container);

	connect(m_searchBar, &QLineEdit::textChanged, this, &ScopyPreferencesPage::applySearchFilter);

	QShortcut *findShortcut = new QShortcut(QKeySequence::Find, this);
	findShortcut->setContext(Qt::WidgetWithChildrenShortcut);
	connect(findShortcut, &QShortcut::activated, this, [this]() {
		m_searchBar->setFocus();
		m_searchBar->selectAll();
	});
}

bool ScopyPreferencesPage::filterPage(QWidget *page, const QString &tabName, const QStringList &tokens)
{
	QList<QWidget *> blocks;
	if(page->layout()) {
		for(int i = 0; i < page->layout()->count(); i++) {
			if(QWidget *w = page->layout()->itemAt(i)->widget()) {
				blocks.append(w);
			}
		}
	} else {
		blocks.append(page);
	}

	bool pageVisible = false;
	for(QWidget *block : std::as_const(blocks)) {
		QList<MenuCollapseSection *> sections = block->findChildren<MenuCollapseSection *>();
		if(MenuCollapseSection *self = qobject_cast<MenuCollapseSection *>(block)) {
			sections.prepend(self);
		}

		bool blockVisible = false;
		if(sections.isEmpty()) {
			blockVisible = matchesTokens(tabName + " " + searchableText(block), tokens);
		}

		for(MenuCollapseSection *section : std::as_const(sections)) {
			const QString sectionText = tabName + " " + section->title();
			const bool sectionMatch = matchesTokens(sectionText, tokens);
			bool sectionVisible = false;
			QVBoxLayout *content = section->contentLayout();
			for(int i = 0; i < content->count(); i++) {
				QWidget *row = content->itemAt(i)->widget();
				if(!row) {
					continue;
				}
				const bool rowVisible =
					sectionMatch || matchesTokens(sectionText + " " + searchableText(row), tokens);
				setFilterVisible(row, rowVisible);
				if(rowVisible && !hiddenByOwner(row)) {
					sectionVisible = true;
				}
			}
			if(section != block) {
				setFilterVisible(section, sectionVisible);
			}
			blockVisible |= sectionVisible;
		}

		setFilterVisible(block, blockVisible);
		if(blockVisible && !hiddenByOwner(block)) {
			pageVisible = true;
		}
	}
	return pageVisible;
}

void ScopyPreferencesPage::applySearchFilter(const QString &text)
{
	const QStringList tokens = text.split(' ', Qt::SkipEmptyParts);
	int firstVisible = -1;
	for(const TabPage &tab : std::as_const(m_tabPages)) {
		int idx = tabWidget->indexOf(tab.pane);
		if(idx < 0) {
			continue;
		}
		bool visible = filterPage(tab.page, tab.name, tokens) || tokens.isEmpty();
		tabWidget->setTabVisible(idx, visible);
		if(visible && (firstVisible < 0 || idx < firstVisible)) {
			firstVisible = idx;
		}
	}

	const bool anyVisible = firstVisible >= 0;
	tabWidget->setVisible(anyVisible);
	m_noResultsLabel->setVisible(!anyVisible);
	if(anyVisible && !tabWidget->isTabVisible(tabWidget->currentIndex())) {
		tabWidget->setCurrentIndex(firstVisible);
	}
}

void ScopyPreferencesPage::addHorizontalTab(QWidget *w, QString text)
{
	w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	QWidget *pane = new QWidget();
	Style::setBackgroundColor(pane, json::theme::background_subtle);
	QHBoxLayout *lay = new QHBoxLayout();
	lay->setContentsMargins(10, 0, 10, 10);
	pane->setLayout(lay);

	QScrollArea *scrollArea = new QScrollArea();
	scrollArea->setWidget(w);
	scrollArea->setWidgetResizable(true);
	MouseWheelWidgetGuard *wheelGuard = new MouseWheelWidgetGuard(w);
	wheelGuard->installEventRecursively(w);
	scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	lay->addWidget(scrollArea);
	Style::setBackgroundColor(scrollArea->viewport(), json::theme::background_subtle);
	tabWidget->addTab(pane, text);
	m_tabPages.append({pane, w, text});

	if(m_searchBar && !m_searchBar->text().isEmpty()) {
		applySearchFilter(m_searchBar->text());
	}
}

void ScopyPreferencesPage::initSessionDevices()
{
	QMap<QString, QStringList> prevSession;
	QMap<QString, QVariant> devicesMap = Preferences::get("autoconnect_devices").toMap();
	for(QMap<QString, QVariant>::iterator it = devicesMap.begin(); it != devicesMap.end(); ++it) {
		QStringList plugins = it.value().toString().split(";");
		prevSession[it.key()] = plugins;
	}
	updateSessionDevices(prevSession);
}

void ScopyPreferencesPage::updateSessionDevices(QMap<QString, QStringList> devices)
{
	int btnIdx = m_autoConnectWidget->contentLayout()->indexOf(m_devRefresh);
	QStringList keys = devices.keys();
	for(const QString &uri : std::as_const(keys)) {
		if(!m_connDevices.contains(uri)) {
			QString prefId = uri + "_sticky";
			QCheckBox *devCb = new QCheckBox(uri, m_autoConnectWidget);
			devCb->setObjectName(uri);
			devCb->setChecked(Preferences::get(prefId).toBool());
			m_connDevices[uri] = devCb;
			m_autoConnectWidget->contentLayout()->insertWidget(btnIdx, devCb);
			connect(devCb, &QCheckBox::toggled, this, [uri, prefId, devices](bool en) {
				if(en) {
					DeviceAutoConnect::addDevice(uri, devices[uri]);
				} else {
					DeviceAutoConnect::removeDevice(uri);
				}
				Preferences::set(prefId, en);
			});
		}
	}
}

ScopyPreferencesPage::~ScopyPreferencesPage() {}

void ScopyPreferencesPage::initRestartWidget()
{
	restartWidget = new QWidget();
	QHBoxLayout *lay = new QHBoxLayout();
	lay->setSpacing(0);
	lay->setContentsMargins(10, 10, 10, 10);
	restartWidget->setLayout(lay);
	restartWidget->setVisible(false);
	QLabel *lab = new QLabel("An application restart is required for these settings to take effect. ");
	QSpacerItem *space1 = new QSpacerItem(6, 20, QSizePolicy::Expanding, QSizePolicy::Fixed);
	QSpacerItem *space2 = new QSpacerItem(6, 20, QSizePolicy::Preferred, QSizePolicy::Fixed);
	QPushButton *btn = new QPushButton("Restart");
	Style::setStyle(btn, style::properties::button::basicButton, true, true);
	StyleHelper::BackgroundWidget(restartWidget, "restartWidget");
	btn->setFixedWidth(100);

	lay->addWidget(btn);
	lay->addSpacerItem(space2);
	lay->addWidget(lab);
	lay->addSpacerItem(space1);
	layout->addWidget(restartWidget);

	connect(btn, &QPushButton::clicked, btn, []() { ApplicationRestarter::triggerRestart(); });
	connect(Preferences::GetInstance(), &Preferences::restartRequired, this,
		[this]() { restartWidget->setVisible(true); });
}

QWidget *ScopyPreferencesPage::buildSaveSessionPreference()
{
	Preferences *p = Preferences::GetInstance();
	QWidget *w = new QWidget(this);
	QHBoxLayout *lay = new QHBoxLayout(w);
	lay->setContentsMargins(0, 0, 0, 0);

	lay->addWidget(PREFERENCE_CHECK_BOX(p, "general_save_session", "Save/Load Scopy session",
					    "Allow Scopy to automatically save/load the session "
					    "using .ini files into a predefined location.",
					    this));
	lay->addSpacerItem(new QSpacerItem(40, 40, QSizePolicy::Expanding, QSizePolicy::Fixed));
	lay->addWidget(new QLabel("Settings files location ", this));
	QPushButton *navigateBtn = new QPushButton("Open", this);
	Style::setStyle(navigateBtn, style::properties::button::borderButton);
	navigateBtn->setMaximumWidth(Style::getDimension(json::global::unit_5));
	connect(navigateBtn, &QPushButton::clicked, this,
		[]() { QDesktopServices::openUrl(QUrl("file:" + scopy::config::settingsFolderPath())); });
	lay->addWidget(navigateBtn);
	return w;
}

void ScopyPreferencesPage::removeIniFiles(bool backup)
{
	QString dir = scopy::config::settingsFolderPath();
	QDir loc(dir);
	QFileInfoList plugins = loc.entryInfoList(QDir::Files);
	QStringList settingsFiles;

	for(const QFileInfo &p : plugins) {
		if(p.suffix() == "ini")
			settingsFiles.append(p.absoluteFilePath());
	}
	qInfo(CAT_PREFERENCESPAGE) << "Removing ini files .. ";
	for(auto &&file : settingsFiles) {
		if(backup) {
			QFile(file + ".bak").remove();
			QFile(file).rename(file + ".bak");
			qDebug(CAT_PREFERENCESPAGE) << "Renamed" << file << "to" << file << ".bak";
		} else {
			QFile(file).remove();
			qDebug(CAT_PREFERENCESPAGE) << "Removed" << file;
		}
	}
}

void ScopyPreferencesPage::resetScopyPreferences()
{
	Preferences *p = Preferences::GetInstance();
	removeIniFiles();
	p->clear();
	Q_EMIT Preferences::GetInstance()->restartRequired();
}

QWidget *ScopyPreferencesPage::buildResetScopyDefaultButton()
{
	QWidget *w = new QWidget(this);
	QHBoxLayout *lay = new QHBoxLayout(w);

	QPushButton *resetBtn = new QPushButton("Reset", this);
	Style::setStyle(resetBtn, style::properties::button::borderButton);
	resetBtn->setMaximumWidth(Style::getDimension(json::global::unit_5));
	connect(resetBtn, &QPushButton::clicked, this, &ScopyPreferencesPage::resetScopyPreferences);
	lay->addWidget(resetBtn);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->addSpacerItem(new QSpacerItem(6, 40, QSizePolicy::Preferred, QSizePolicy::Fixed));
	lay->addWidget(new QLabel("Reset to settings and plugins to default"));
	lay->addSpacerItem(new QSpacerItem(40, 40, QSizePolicy::Expanding, QSizePolicy::Fixed));

	return w;
}

QWidget *ScopyPreferencesPage::buildGeneralPreferencesPage()
{
	QWidget *page = new QWidget(this);
	QVBoxLayout *lay = new QVBoxLayout(page);
	Preferences *p = Preferences::GetInstance();
	TranslationsRepository *t = scopy::TranslationsRepository::GetInstance();

	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);
	page->setLayout(lay);

	// General preferences
	MenuSectionWidget *generalWidget = new MenuSectionWidget(page);
	MenuCollapseSection *generalSection = new MenuCollapseSection(
		"General", MenuCollapseSection::MHCW_NONE, MenuCollapseSection::MHW_BASEWIDGET, generalWidget);
	generalWidget->contentLayout()->setSpacing(10);
	generalWidget->contentLayout()->addWidget(generalSection);
	generalSection->contentLayout()->setSpacing(10);
	lay->addWidget(generalWidget);
	lay->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_save_attached", "Save/Load tool attached state",
				     "Allow Scopy to save the state of all instruments, whether they were "
				     "detached/attached when the application was closed, and load this "
				     "state accordingly when the application restarts.",
				     generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_doubleclick_attach", "Doubleclick to attach/detach tool",
				     "Indicates whether double-clicking attaches instruments in the application. "
				     "Enabling this option allows the user to quickly attach instruments by "
				     "double-clicking on them.",
				     generalSection));
	generalSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "general_doubleclick_ctrl_opens_menu", "Doubleclick control buttons to open menu",
		"Enable the double click action for menu opening.", generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_use_opengl", "Enable OpenGL plotting",
				     "Use OpenGL accelerated plotting in order to speed-up the process and "
				     "avoid blocking the application while large numbers of samples are "
				     "displayed. This feature may not be supported on all systems.",
				     generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_use_animations", "Enable menu animations",
				     "Enable a smooth sliding transition effect for menus when they are "
				     "opened or closed.",
				     generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_check_online_version", "Enable automatic online check for updates.",
				     "Indicates whether the application should check for online version updates. "
				     "Enabling this option allows the application to automatically check for and "
				     "notify the user of available updates at startup.",
				     generalSection));
	generalSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "general_show_status_bar", "Enable the status bar for displaying important messages.",
		"Indicates whether the status bar should be displayed in the application. This setting "
		"allows the user to enable or disable the status bar, which provides information about "
		"the current state of the application. "
		"Important messages such as connection done or alerts are displayed here.",
		generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "show_grid", "Show Grid",
				     "Indicates whether the plot grid is visible across the application. "
				     "The user can enable or disable this in order to configure the ",
				     generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "show_graticule", "Show Graticule",
				     "This setting allows the user to enable or disable the display of the graticule "
				     "on all the plots in the application for better signal visualization.",
				     generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "plot_labels_inside", "Draw plot labels inside the canvas",
				     "Draw the axis labels inside the plot canvas instead of in a margin beside "
				     "it, which gives the plot itself the space the labels would otherwise occupy.",
				     generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "iiowidgets_use_lazy_loading", "Use Lazy Loading",
				     "Indicates whether lazy loading should be used for IIO widgets. "
				     "Enabling this option allows the application to load IIO widgets only "
				     "when they are needed, improving startup performance.",
				     generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_use_native_dialogs", "Use native dialogs",
				     "Indicates whether native dialogs should be used in the application. "
				     "This setting allows the user to enable or disable the use of native file "
				     "dialogs and other system dialogs within the application.",
				     generalSection));

	QStringList font_scale_options = {"0.7", "0.85", "1", "1.15", "1.3", "1.45", "1.6", "1.75", "1.9"};
	generalSection->contentLayout()->addWidget(
		PREFERENCE_COMBO(p, "font_scale", "Font scale (EXPERIMENTAL)",
				 "Scale factor for the font size used across the application, suitable for "
				 "different display settings.",
				 font_scale_options, generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_COMBO(p, "general_theme", "Theme",
				 "Theme setting for the application interface. "
				 "The user can choose between Harmonic style (light or dark) or Scopy style.",
				 Style::GetInstance()->getThemeList(), generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_COMBO(p, "general_language", "Language",
				 "Language setting for the application interface. "
				 "Multiple options available, check out the documentation if a new language is needed.",
				 t->getLanguages(), generalSection));
	generalSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "general_connect_to_multiple_devices", "Connect to multiple devices",
		"Allows the application to connect to multiple devices simultaneously, providing a mechanism "
		"to handle them separately using different sections in the left side menu.",
		generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_scan_for_devices", "Regularly scan for new devices",
				     "Select whether Scopy should be able to search for new devices periodically, "
				     "allowing the application to automatically populate the device list with connected"
				     "devices. Otherwise, all devices need to be added manually from the Add page.",
				     generalSection));
	generalSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "general_show_warning_on_connection_lost", "Show warning before disconnecting on connection lost",
		"When enabled, shows a warning in the status bar with a disconnect button when "
		"connection to a device is lost. When disabled, the device will be automatically disconnected.",
		generalSection));
	generalSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "device_menu_item", "Show detailed device header in tool menu",
		"Toggle the display of a detailed device header in the tool menu. "
		"This header includes the device name, URI, icon, and status indicators. "
		"Clicking the device icon navigates to the device configuration page, if available. "
		"Note: Enabling this option requires removing and re-adding all devices in the tool menu.",
		generalSection));
	generalSection->contentLayout()->addWidget(PREFERENCE_FILE_BROWSER(
		p, "iio_emu_dir_path", "Set the iio-emu location",
		"Specifies the location of the iio-emu executable. By default, iio-emu is located next "
		"to the scopy executable. However, if it cannot be found or is not installed on the "
		"system, this preference offers the possibility to manually set the path to it.",
		FileBrowserWidget::DIRECTORY, generalSection));
	generalSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "general_use_docking_if_available", "Use docking elements if available",
		"If the application was built with the docking feature, enable it. This will make some plots and "
		"elements detachable, thus enabling the user to configure the position of these elements in the "
		"application.",
		generalSection));

	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_scripting_enabled", "Enable the use of Scripting Tool",
				     "When disabled, the Scripting Tool will not be accessible.", generalSection));

	generalSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "general_mcp_server_enabled", "Enable the MCP server",
		"When enabled, Scopy exposes a local MCP control socket for AI agents.", generalSection));
	generalSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "dc_cmd_execution_parallel", "Enable parallel command execution",
				     "When enabled, Scopy's plugins execute backend commands in parallel using an "
				     "optimal number of threads. Otherwise, a single thread is used."
				     "If the device has already been added to the Device Browser, changing this "
				     "preference will have no "
				     "effect. The preference is applied when a new device is added.",
				     generalSection));

	// Packages preferences
	MenuSectionWidget *pkgWidget = new MenuSectionWidget(page);
	MenuCollapseSection *pkgSection = new MenuCollapseSection("Packages", MenuCollapseSection::MHCW_NONE,
								  MenuCollapseSection::MHW_BASEWIDGET, pkgWidget);
	pkgWidget->contentLayout()->setSpacing(10);
	pkgWidget->contentLayout()->addWidget(pkgSection);
	pkgSection->contentLayout()->setSpacing(10);
	lay->addWidget(pkgWidget);
	lay->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

	pkgSection->contentLayout()->addWidget(PREFERENCE_EDIT_VALIDATION(
		p, "pkg_menu_columns", "Number of columns in the package menu",
		"This preference impacts the organization of the packages in the package menu. The default value is 1.",
		[](const QString &text) {
			// check if input is an positive integer
			bool ok;
			auto value = text.toInt(&ok);
			return ok && value > 0;
		},
		pkgSection));
	pkgSection->contentLayout()->addWidget(PREFERENCE_CHECK_BOX(
		p, "packages_path_custom", "Use custom packages path",
		"When enabled, packages are loaded first from the custom path, replacing the bundled ones with the "
		"same name. Applies to every Scopy instance using these preferences.",
		pkgSection));
	QWidget *pkgPathBrowser =
		PREFERENCE_FILE_BROWSER(p, "packages_path", "Custom packages path",
					"Specifies the location from which the packages should be loaded.",
					FileBrowserWidget::DIRECTORY, pkgSection);
	pkgPathBrowser->setEnabled(p->get("packages_path_custom").toBool());
	connect(p, &Preferences::preferenceChanged, pkgPathBrowser, [pkgPathBrowser](QString id, QVariant val) {
		if(id == "packages_path_custom") {
			pkgPathBrowser->setEnabled(val.toBool());
		}
	});
	pkgSection->contentLayout()->addWidget(pkgPathBrowser);

	// Auto-connect
	m_autoConnectWidget = new MenuSectionCollapseWidget("Session ", MenuCollapseSection::MHCW_NONE,
							    MenuCollapseSection::MHW_COMPOSITEWIDGET, page);
	MenuCollapseHeader *autoConnectHeader =
		dynamic_cast<MenuCollapseHeader *>(m_autoConnectWidget->collapseSection()->header());
	m_autoConnectWidget->contentLayout()->setSpacing(10);
	lay->addWidget(m_autoConnectWidget);
	lay->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

	QWidget *autoConnectCb = PREFERENCE_CHECK_BOX(p, "autoconnect_previous", "Auto-connect to previous session",
						      "Automatically use the saved URI to connect to previous devices, "
						      "if available, when the application starts. This speeds up the "
						      "connection process and reduces the number of necessary steps.",
						      generalSection);
	m_autoConnectWidget->contentLayout()->addWidget(autoConnectCb);

	m_autoConnectWidget->contentLayout()->addWidget(buildSaveSessionPreference());

	m_devRefresh = new QPushButton("Refresh", m_autoConnectWidget);
	m_devRefresh->setMaximumWidth(Style::getDimension(json::global::unit_5));
	Style::setStyle(m_devRefresh, style::properties::button::borderButton);
	QWidget *refreshWidget = new QWidget(m_autoConnectWidget);
	QHBoxLayout *refreshLayout = new QHBoxLayout(refreshWidget);
	refreshLayout->setContentsMargins(0, 0, 0, 0);
	refreshLayout->addWidget(
		new QLabel("At each auto-connect session, it will try to connect to the checked devices"));
	refreshLayout->addWidget(m_devRefresh);
	m_autoConnectWidget->contentLayout()->addWidget(refreshWidget);

	connect(m_devRefresh, &QPushButton::pressed, this, &ScopyPreferencesPage::refreshDevicesPressed);

	// Debug preferences
	MenuSectionWidget *debugWidget = new MenuSectionWidget(page);
	MenuCollapseSection *debugSection = new MenuCollapseSection("Debug", MenuCollapseSection::MHCW_NONE,
								    MenuCollapseSection::MHW_BASEWIDGET, debugWidget);
	debugWidget->contentLayout()->setSpacing(10);
	debugWidget->contentLayout()->addWidget(debugSection);
	debugSection->contentLayout()->setSpacing(10);
	lay->addWidget(debugWidget);
	lay->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

	debugSection->contentLayout()->addWidget(
		PREFERENCE_CHECK_BOX(p, "general_show_plot_fps", "Show plot FPS",
				     "Indicates whether the frames per second should be displayed in plots "
				     "across the entire application.",
				     debugSection));

	QStringList fps_options = {"15", "20", "30", "60"};
	debugSection->contentLayout()->addWidget(
		PREFERENCE_COMBO(p, "general_plot_target_fps", "Plot target FPS",
				 "Select the Frames per second value for rendering plots in the entire application.",
				 fps_options, debugSection));
	debugSection->contentLayout()->addWidget(buildResetScopyDefaultButton());

	return page;
}

#include "moc_scopypreferencespage.cpp"
