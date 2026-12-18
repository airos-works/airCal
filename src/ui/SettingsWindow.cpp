// The settings window. Changes apply at once, as in Haiku's preferences.
#include "EventEditor.h"

#include "App.h"
#include "Dialogs.h"
#include "Format.h"
#include "Messages.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <PopUpMenu.h>
#include <SeparatorView.h>
#include <StringView.h>

#include <map>

#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SettingsWindow"


using namespace aircal;
using namespace DialogKit;

namespace {

enum {
	kMsgWeekStart = 'swks',
	kMsgDayStart = 'sdys',
	kMsgDuration = 'sdur',
	kMsgAlarm = 'salm',
	kMsgCalendar = 'scal',
	kMsgTaskList = 'stls',
	kMsgSyncEvery = 'ssyn',
	kMsgUse24Hour = 's24h',
	kMsgShowTasks = 'stsk',
	kMsgShowCompleted = 'scmp',
	kMsgNotifications = 'snot',
	kMsgClose = 'sclo'
};

const char* kSettingsKey = "settings";


BStringView*
FieldLabel(const char* text)
{
	BStringView* label = new BStringView(NULL, text);
	label->SetAlignment(B_ALIGN_RIGHT);
	label->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT,
		B_ALIGN_VERTICAL_CENTER));
	return label;
}


BMenuField*
ChoiceField(const char* name, uint32 what, const std::vector<int>& values,
	const std::vector<std::string>& labels, int current)
{
	BPopUpMenu* menu = new BPopUpMenu(name);
	for (size_t i = 0; i < values.size(); i++) {
		BMessage* message = new BMessage(what);
		message->AddInt32("value", values[i]);
		BMenuItem* item = new BMenuItem(labels[i].c_str(), message);
		menu->AddItem(item);
		if (values[i] == current)
			item->SetMarked(true);
	}
	return new BMenuField(name, NULL, menu);
}


std::string
MinutesText(int minutes)
{
	if (minutes == 60)
		return B_TRANSLATE("1 hour");
	return Format::Plural(B_TRANSLATE("{0, plural, one{# minute} other{# minutes}}"), minutes);
}


class SettingsWindow : public BWindow {
public:
	SettingsWindow();
	~SettingsWindow() override;

	void MessageReceived(BMessage* message) override;

private:
	void Apply(BMessage* message);

	BCheckBox* fUse24Hour;
	BCheckBox* fShowTasks;
	BCheckBox* fShowCompleted;
	BCheckBox* fNotifications;
};


SettingsWindow::SettingsWindow()
	:
	BWindow(BRect(0, 0, 400, 300), B_TRANSLATE("airCal settings"), B_TITLED_WINDOW_LOOK,
		B_NORMAL_WINDOW_FEEL, B_NOT_ZOOMABLE | B_NOT_RESIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE
			| B_ASYNCHRONOUS_CONTROLS)
{
	Store& store = TheApp()->Store();
	Preferences prefs;
	std::string defaultCalendar;
	std::string defaultTaskList;
	{
		std::lock_guard<std::recursive_mutex> lock(store.Mutex());
		prefs = store.Prefs();
		Calendar* calendar = store.DefaultCalendar(false);
		if (calendar != NULL)
			defaultCalendar = calendar->id;
		Calendar* list = store.DefaultCalendar(true);
		if (list != NULL)
			defaultTaskList = list->id;
	}

	BMenuField* weekStart = ChoiceField("weekStart", kMsgWeekStart, {0, 1},
		{B_TRANSLATE("Sunday"), B_TRANSLATE("Monday")}, prefs.weekStart);

	std::vector<int> hours;
	std::vector<std::string> hourLabels;
	for (int hour = 0; hour <= 12; hour++) {
		hours.push_back(hour);
		hourLabels.push_back(Format::Hour(hour));
	}
	BMenuField* dayStart = ChoiceField("dayStart", kMsgDayStart, hours,
		hourLabels, prefs.dayStartHour);

	std::vector<int> durations = {15, 30, 45, 60, 90, 120};
	std::vector<std::string> durationLabels;
	for (int minutes : durations)
		durationLabels.push_back(Format::Duration(minutes));
	BMenuField* duration = ChoiceField("duration", kMsgDuration, durations,
		durationLabels, prefs.defaultDuration);

	BPopUpMenu* alarmMenu = new BPopUpMenu("alert");
	AddAlarmItems(alarmMenu, prefs.defaultAlarm, kMsgAlarm);
	BMenuField* alarm = new BMenuField("alert", NULL, alarmMenu);

	BPopUpMenu* calendarMenu = new BPopUpMenu("calendar");
	AddCalendarItems(calendarMenu, false, defaultCalendar, kMsgCalendar);
	BMenuField* calendar = new BMenuField("calendar", NULL, calendarMenu);

	BPopUpMenu* listMenu = new BPopUpMenu("list");
	AddCalendarItems(listMenu, true, defaultTaskList, kMsgTaskList);
	BMenuField* list = new BMenuField("list", NULL, listMenu);

	std::vector<int> intervals = {1, 5, 15, 30, 60};
	std::vector<std::string> intervalLabels;
	for (int minutes : intervals)
		intervalLabels.push_back(MinutesText(minutes));
	BMenuField* syncEvery = ChoiceField("syncEvery", kMsgSyncEvery, intervals,
		intervalLabels, prefs.syncMinutes);

	fUse24Hour = new BCheckBox("use24", B_TRANSLATE("24-hour time"),
		new BMessage(kMsgUse24Hour));
	fUse24Hour->SetValue(prefs.use24Hour);
	fShowTasks = new BCheckBox("showTasks", B_TRANSLATE("Show tasks in calendar"),
		new BMessage(kMsgShowTasks));
	fShowTasks->SetValue(prefs.showTasksInCalendar);
	fShowCompleted = new BCheckBox("showCompleted", B_TRANSLATE("Show completed tasks"),
		new BMessage(kMsgShowCompleted));
	fShowCompleted->SetValue(prefs.showCompleted);
	fNotifications = new BCheckBox("notifications", B_TRANSLATE("Notifications for alerts"),
		new BMessage(kMsgNotifications));
	fNotifications->SetValue(prefs.notifications);

	BButton* close = new BButton("close", B_TRANSLATE("Close"), new BMessage(kMsgClose));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(FieldLabel(B_TRANSLATE("Week starts on:")), 0, 0)
			.Add(weekStart, 1, 0)
			.Add(FieldLabel(B_TRANSLATE("Day starts at:")), 0, 1)
			.Add(dayStart, 1, 1)
			.Add(FieldLabel(B_TRANSLATE("Default event length:")), 0, 2)
			.Add(duration, 1, 2)
			.Add(FieldLabel(B_TRANSLATE("Default alert:")), 0, 3)
			.Add(alarm, 1, 3)
			.Add(FieldLabel(B_TRANSLATE("Default calendar:")), 0, 4)
			.Add(calendar, 1, 4)
			.Add(FieldLabel(B_TRANSLATE("Default task list:")), 0, 5)
			.Add(list, 1, 5)
			.Add(FieldLabel(B_TRANSLATE("Sync every:")), 0, 6)
			.Add(syncEvery, 1, 6)
		.End()
		.Add(new BSeparatorView(B_HORIZONTAL))
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
			.Add(fUse24Hour)
			.Add(fShowTasks)
			.Add(fShowCompleted)
			.Add(fNotifications)
		.End()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(close)
		.End();

	SetDefaultButton(close);
}


SettingsWindow::~SettingsWindow()
{
	Unregister(kSettingsKey, this);
}


void
SettingsWindow::Apply(BMessage* message)
{
	static const std::map<uint32, Setting> kSettings = {
		{kMsgWeekStart, Setting::WeekStart}, {kMsgDayStart, Setting::DayStart},
		{kMsgDuration, Setting::Duration}, {kMsgAlarm, Setting::Alarm},
		{kMsgCalendar, Setting::Calendar}, {kMsgTaskList, Setting::TaskList},
		{kMsgSyncEvery, Setting::SyncEvery}, {kMsgUse24Hour, Setting::Use24Hour},
		{kMsgShowTasks, Setting::ShowTasks}, {kMsgShowCompleted, Setting::ShowCompleted},
		{kMsgNotifications, Setting::Notifications}};
	auto found = kSettings.find(message->what);
	if (found == kSettings.end())
		return;
	int32 value = message->GetInt32("value", 0);
	switch (message->what) {
		case kMsgAlarm:
			value = message->GetInt32("minutes", -1);
			break;
		case kMsgUse24Hour:
			value = fUse24Hour->Value() == B_CONTROL_ON;
			break;
		case kMsgShowTasks:
			value = fShowTasks->Value() == B_CONTROL_ON;
			break;
		case kMsgShowCompleted:
			value = fShowCompleted->Value() == B_CONTROL_ON;
			break;
		case kMsgNotifications:
			value = fNotifications->Value() == B_CONTROL_ON;
			break;
	}
	ApplySetting(found->second, value, message->GetString("calendar", ""));
}


void
SettingsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgWeekStart:
		case kMsgDayStart:
		case kMsgDuration:
		case kMsgAlarm:
		case kMsgCalendar:
		case kMsgTaskList:
		case kMsgSyncEvery:
		case kMsgUse24Hour:
		case kMsgShowTasks:
		case kMsgShowCompleted:
		case kMsgNotifications:
			Apply(message);
			break;
		case kMsgClose:
			Quit();
			break;
		default:
			BWindow::MessageReceived(message);
	}
}

}	// namespace


void
OpenSettingsWindow()
{
	if (MobileEditor()) {
		BMessage show(kMsgShowSettings);
		PostToMain(&show);
		return;
	}
	if (ActivateRegistered(kSettingsKey))
		return;
	SettingsWindow* window = new SettingsWindow();
	Register(kSettingsKey, window);
	PlaceWindow(window, -1, -1);
	window->Show();
}


void
ApplySetting(Setting setting, int32 value, const std::string& calendar)
{
	Store& store = TheApp()->Store();
	bool use24Hour;
	{
		std::lock_guard<std::recursive_mutex> lock(store.Mutex());
		Preferences& prefs = store.Prefs();
		switch (setting) {
			case Setting::WeekStart: prefs.weekStart = value; break;
			case Setting::DayStart: prefs.dayStartHour = value; break;
			case Setting::Duration: prefs.defaultDuration = value; break;
			case Setting::Alarm: prefs.defaultAlarm = value; break;
			case Setting::Calendar: prefs.defaultCalendar = calendar; break;
			case Setting::TaskList: prefs.defaultTaskList = calendar; break;
			case Setting::SyncEvery: prefs.syncMinutes = value; break;
			case Setting::Use24Hour: prefs.use24Hour = value != 0; break;
			case Setting::ShowTasks: prefs.showTasksInCalendar = value != 0; break;
			case Setting::ShowCompleted: prefs.showCompleted = value != 0; break;
			case Setting::Notifications: prefs.notifications = value != 0; break;
		}
		use24Hour = prefs.use24Hour;
	}
	Format::SetUse24Hour(use24Hour);
	store.Changed();
	TheApp()->ScheduleSave();
	BMessage changed(kMsgPrefsChanged);
	PostToMain(&changed);
}
