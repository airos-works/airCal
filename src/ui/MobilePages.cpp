#include "MobilePages.h"

#include "App.h"
#include "Dialogs.h"
#include "EventEditor.h"
#include "Format.h"
#include "MainWindow.h"
#include "Messages.h"
#include "MobilePlanner.h"
#include "Theme.h"
#include "core/QuickEntry.h"

#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <MobileKit.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <TextControl.h>

#include <vector>

#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MobilePages"


using namespace aircal;
namespace mk = BMobileKit;

namespace {

enum {
	kBack = 'mpbk',
	kBarButton = 'mpbb',
	// Accounts
	kOpenAccount = 'mpac',
	kAddAccount = 'mpad',		// "type": "google" | "caldav" | "todoist"
	kAccountEnabled = 'mpen',
	kAccountSync = 'mpsy',
	kAccountSignIn = 'mpsi',
	kAccountRemove = 'mprm',
	kCalendarVisible = 'mpcv',	// "calendar"
	// Settings
	kPickSetting = 'mpps',		// "setting": a row to choose a value for
	kSetSetting = 'mpst',		// "setting", "value", "calendar"
	kToggleSetting = 'mpts',	// "setting"
	// Quick entry
	kEntryChanged = 'mpqc',
	kEntryAdd = 'mpqa',
	kEntryDetails = 'mpqd'		// "task" (bool)
};


// An item of a TableView group: rows send their messages to the page.
void
AddHeader(mk::TableView* table, const char* title)
{
	auto* row = new mk::TableRow(title);
	row->SetHeader(true);
	table->AddItem(row);
}


mk::TableRow*
AddRow(mk::TableView* table, const char* title, const char* detail,
	BMessage* message, mk::RowAccessory accessory = mk::B_ROW_CHEVRON)
{
	auto* row = new mk::TableRow(title, detail, message);
	row->SetAccessory(message != nullptr ? accessory : mk::B_ROW_NO_ACCESSORY);
	table->AddItem(row);
	return row;
}


mk::TableRow*
AddSwitch(mk::TableView* table, const char* title, bool on, BMessage* message,
	const char* detail = nullptr)
{
	auto* row = new mk::TableRow(title, detail, message);
	row->SetAccessory(mk::B_ROW_SWITCH);
	row->SetSwitch(on);
	table->AddItem(row);
	return row;
}


// Keeps the scroll position across a rebuild of a table.
class TableRebuild {
public:
	explicit TableRebuild(mk::TableView* table)
		: fTable(table), fTop(table->Bounds().top)
	{
		fTable->RemoveRows();
	}
	~TableRebuild()
	{
		if (auto* bar = fTable->ScrollBar(B_VERTICAL))
			bar->SetValue(fTop);
	}

private:
	mk::TableView* fTable;
	float fTop;
};


BMessage
PageMessage(uint32 what, BView* page)
{
	BMessage message(what);
	message.AddPointer("mobile:page", page);
	return message;
}


// #pragma mark - Calendars


class CalendarsPage : public MobilePage {
public:
	CalendarsPage(MobilePlanner* planner, const char* backLabel)
		: MobilePage(planner, "calendarsPage", B_TRANSLATE("Calendars"), backLabel)
	{
		Table()->SetEmptyText(B_TRANSLATE("No calendars"));
		Refresh();
	}

	void Refresh() override
	{
		TableRebuild rebuild(fTable);
		Store& store = TheApp()->Store();
		std::lock_guard<std::recursive_mutex> lock(store.Mutex());
		for (auto& account : store.Accounts()) {
			auto calendars = store.CalendarsOf(account->id);
			if (calendars.empty())
				continue;
			std::string header = std::string(AccountKit::TypeLabel(account->type));
			if (account->type != AccountType::Local)
				header += " · " + account->name;
			AddHeader(fTable, header.c_str());
			for (Calendar* calendar : calendars) {
				auto* message = new BMessage(kCalendarVisible);
				message->AddString("calendar", calendar->id.c_str());
				const char* kind = calendar->events && calendar->tasks ? B_TRANSLATE("Events and tasks")
					: calendar->tasks ? B_TRANSLATE("Tasks") : B_TRANSLATE("Events");
				std::string detail = kind;
				if (calendar->readOnly)
					detail += std::string(" · ") + B_TRANSLATE("read-only");
				if (!account->enabled)
					detail += std::string(" · ") + B_TRANSLATE("account turned off");
				auto* row = AddSwitch(fTable, calendar->name.c_str(), calendar->visible,
					message, detail.c_str());
				row->SetGlyph(calendar->events ? mk::B_GLYPH_CLOCK : mk::B_GLYPH_FOLDER,
					Theme::FromHex(calendar->color));
			}
		}
	}

	void MessageReceived(BMessage* message) override
	{
		if (message->what == kCalendarVisible) {
			AccountKit::ToggleCalendar(message->GetString("calendar", ""));
			Refresh();
			return;
		}
		MobilePage::MessageReceived(message);
	}
};


// #pragma mark - Accounts


class AccountPage : public MobilePage {
public:
	AccountPage(MobilePlanner* planner, const std::string& id)
		: MobilePage(planner, "accountPage", B_TRANSLATE("Account"), B_TRANSLATE("Accounts")), fId(id)
	{
		Table();
		Refresh();
	}

	void Refresh() override
	{
		Store& store = TheApp()->Store();
		std::unique_lock<std::recursive_mutex> lock(store.Mutex());
		Account* account = store.FindAccount(fId);
		if (account == nullptr) {
			lock.unlock();
			fTable->RemoveRows();
			return;
		}
		Account copy = *account;
		auto calendars = store.CalendarsOf(fId);
		std::vector<Calendar> lists;
		for (Calendar* calendar : calendars)
			lists.push_back(*calendar);
		lock.unlock();

		static_cast<mk::TitleView*>(fBar->FindView("pageTitle"))->SetTitle(copy.name.c_str());
		TableRebuild rebuild(fTable);
		bool local = copy.type == AccountType::Local;
		AddHeader(fTable, AccountKit::TypeLabel(copy.type));
		std::string detail = copy.user.empty() ? copy.server : copy.user;
		AddRow(fTable, AccountKit::SyncText(copy).c_str(),
			detail.empty() ? nullptr : detail.c_str(), nullptr);
		if (!local) {
			AddSwitch(fTable, B_TRANSLATE("Sync this account"), copy.enabled,
				new BMessage(kAccountEnabled));
			if (copy.enabled)
				AddRow(fTable, B_TRANSLATE("Sync Now"), nullptr, new BMessage(kAccountSync),
					mk::B_ROW_NO_ACCESSORY)->SetGlyph(mk::B_GLYPH_RELOAD);
			if (AccountKit::NeedsSignIn(copy))
				AddRow(fTable, B_TRANSLATE("Sign In Again…"), nullptr, new BMessage(kAccountSignIn));
		}
		AddHeader(fTable, B_TRANSLATE("Calendars and lists"));
		for (const auto& calendar : lists) {
			auto* message = new BMessage(kCalendarVisible);
			message->AddString("calendar", calendar.id.c_str());
			auto* row = AddSwitch(fTable, calendar.name.c_str(), calendar.visible, message,
				calendar.tasks && !calendar.events ? B_TRANSLATE("Tasks") : nullptr);
			row->SetGlyph(calendar.events ? mk::B_GLYPH_CLOCK : mk::B_GLYPH_FOLDER,
				Theme::FromHex(calendar.color));
		}
		if (!local) {
			AddHeader(fTable, "");
			auto* remove = AddRow(fTable, B_TRANSLATE("Remove Account"), nullptr,
				new BMessage(kAccountRemove), mk::B_ROW_NO_ACCESSORY);
			remove->SetDestructive(true);
		}
	}

	void MessageReceived(BMessage* message) override
	{
		switch (message->what) {
			case kAccountEnabled:
			{
				bool enabled = true;
				{
					Store& store = TheApp()->Store();
					std::lock_guard<std::recursive_mutex> lock(store.Mutex());
					if (Account* account = store.FindAccount(fId))
						enabled = !account->enabled;
				}
				AccountKit::SetEnabled(fId, enabled);
				Refresh();
				break;
			}
			case kAccountSync:
				TheApp()->Sync().Request(fId, false);
				mk::ShowToast(Window(), B_TRANSLATE("Syncing…"), mk::B_GLYPH_RELOAD);
				break;
			case kAccountSignIn:
			{
				AccountType type = AccountType::Local;
				{
					Store& store = TheApp()->Store();
					std::lock_guard<std::recursive_mutex> lock(store.Mutex());
					if (Account* account = store.FindAccount(fId))
						type = account->type;
				}
				AccountKit::OpenSignIn(type, fId, Window());
				break;
			}
			case kCalendarVisible:
				AccountKit::ToggleCalendar(message->GetString("calendar", ""));
				Refresh();
				break;
			case kAccountRemove:
				if (AccountKit::Remove(fId))
					fPlanner->PopPage();
				break;
			default:
				MobilePage::MessageReceived(message);
		}
	}

private:
	std::string fId;
};


class AccountsPage : public MobilePage {
public:
	AccountsPage(MobilePlanner* planner, const char* backLabel)
		: MobilePage(planner, "accountsPage", B_TRANSLATE("Accounts"), backLabel)
	{
		Table();
		Refresh();
	}

	void Refresh() override
	{
		TableRebuild rebuild(fTable);
		AddHeader(fTable, B_TRANSLATE("Accounts"));
		{
			Store& store = TheApp()->Store();
			std::lock_guard<std::recursive_mutex> lock(store.Mutex());
			for (auto& account : store.Accounts()) {
				auto* open = new BMessage(kOpenAccount);
				open->AddString("account", account->id.c_str());
				std::string detail = std::string(AccountKit::TypeLabel(account->type))
					+ " · " + AccountKit::SyncText(*account);
				auto* row = AddRow(fTable, account->name.c_str(), detail.c_str(), open);
				if (!account->lastError.empty() && account->enabled)
					row->SetGlyph(mk::B_GLYPH_STOP, make_color(214, 48, 40));
			}
		}
		AddHeader(fTable, B_TRANSLATE("Add Account"));
		struct { const char* type; const char* title; const char* detail; } kinds[] = {
			{"google", "Google", B_TRANSLATE("Google Calendar and Google Tasks")},
			{"caldav", "CalDAV", B_TRANSLATE("iCloud, Fastmail, Nextcloud, Radicale and others")},
			{"todoist", "Todoist", B_TRANSLATE("Projects and tasks")}};
		for (auto& kind : kinds) {
			auto* add = new BMessage(kAddAccount);
			add->AddString("type", kind.type);
			AddRow(fTable, kind.title, kind.detail, add)->SetGlyph(mk::B_GLYPH_ADD);
		}
	}

	void MessageReceived(BMessage* message) override
	{
		switch (message->what) {
			case kOpenAccount:
				fPlanner->PushPage(NewAccountPage(fPlanner,
					message->GetString("account", "")));
				break;
			case kAddAccount:
				AccountKit::OpenSignIn(AccountTypeFromName(
					message->GetString("type", "")), "", Window());
				break;
			default:
				MobilePage::MessageReceived(message);
		}
	}
};


// #pragma mark - Settings


struct Choice {
	std::string label;
	int32 value;
	std::string calendar;
};


class SettingsPage : public MobilePage {
public:
	SettingsPage(MobilePlanner* planner, const char* backLabel)
		: MobilePage(planner, "settingsPage", B_TRANSLATE("Settings"), backLabel)
	{
		Table();
		Refresh();
	}

	void Refresh() override
	{
		Preferences prefs;
		std::string calendar, list;
		{
			Store& store = TheApp()->Store();
			std::lock_guard<std::recursive_mutex> lock(store.Mutex());
			prefs = store.Prefs();
			if (Calendar* found = store.DefaultCalendar(false))
				calendar = found->name;
			if (Calendar* found = store.DefaultCalendar(true))
				list = found->name;
		}
		TableRebuild rebuild(fTable);
		auto pick = [this](Setting setting, const char* title, const std::string& value) {
			auto* message = new BMessage(kPickSetting);
			message->AddInt32("setting", (int32)setting);
			AddRow(fTable, title, value.c_str(), message);
		};
		auto toggle = [this](Setting setting, const char* title, bool on) {
			auto* message = new BMessage(kToggleSetting);
			message->AddInt32("setting", (int32)setting);
			AddSwitch(fTable, title, on, message);
		};
		AddHeader(fTable, B_TRANSLATE("Calendar"));
		pick(Setting::WeekStart, B_TRANSLATE("Week starts on"), Format::WeekdayLong(prefs.weekStart));
		pick(Setting::DayStart, B_TRANSLATE("Day starts at"), Format::Hour(prefs.dayStartHour));
		pick(Setting::Duration, B_TRANSLATE("Default event length"), Format::Duration(prefs.defaultDuration));
		pick(Setting::Alarm, B_TRANSLATE("Default alert"), Format::AlarmText(prefs.defaultAlarm));
		pick(Setting::Calendar, B_TRANSLATE("Default calendar"), calendar.empty() ? B_TRANSLATE("None") : calendar);
		pick(Setting::TaskList, B_TRANSLATE("Default task list"), list.empty() ? B_TRANSLATE("None") : list);
		AddHeader(fTable, B_TRANSLATE("Display"));
		toggle(Setting::Use24Hour, B_TRANSLATE("24-hour time"), prefs.use24Hour);
		toggle(Setting::ShowTasks, B_TRANSLATE("Show tasks in calendar"), prefs.showTasksInCalendar);
		toggle(Setting::ShowCompleted, B_TRANSLATE("Show completed tasks"), prefs.showCompleted);
		AddHeader(fTable, B_TRANSLATE("Sync and alerts"));
		pick(Setting::SyncEvery, B_TRANSLATE("Sync every"), MinutesText(prefs.syncMinutes));
		toggle(Setting::Notifications, B_TRANSLATE("Notifications for alerts"), prefs.notifications);
	}

	void MessageReceived(BMessage* message) override
	{
		Setting setting = (Setting)message->GetInt32("setting", 0);
		switch (message->what) {
			case kPickSetting:
				OpenPicker(setting);
				break;
			case kSetSetting:
				ApplySetting(setting, message->GetInt32("value", 0),
					message->GetString("calendar", ""));
				Refresh();
				break;
			case kToggleSetting:
			{
				bool on = false;
				{
					Store& store = TheApp()->Store();
					std::lock_guard<std::recursive_mutex> lock(store.Mutex());
					const Preferences& prefs = store.Prefs();
					switch (setting) {
						case Setting::Use24Hour: on = prefs.use24Hour; break;
						case Setting::ShowTasks: on = prefs.showTasksInCalendar; break;
						case Setting::ShowCompleted: on = prefs.showCompleted; break;
						case Setting::Notifications: on = prefs.notifications; break;
						default: break;
					}
				}
				ApplySetting(setting, !on);
				Refresh();
				break;
			}
			default:
				MobilePage::MessageReceived(message);
		}
	}

private:
	static std::string MinutesText(int minutes)
	{
		if (minutes == 60)
			return B_TRANSLATE("1 hour");
		return Format::Plural(B_TRANSLATE("{0, plural, one{# minute} other{# minutes}}"), minutes);
	}

	// The choices of a menu built by the desktop helpers (alerts, calendars).
	static void FromMenu(BMenu* menu, const char* field, std::vector<Choice>& choices,
		int32& current, std::string& currentCalendar)
	{
		for (int32 i = 0; i < menu->CountItems(); i++) {
			BMenuItem* item = menu->ItemAt(i);
			if (item->Message() == nullptr || !item->IsEnabled())
				continue;
			Choice choice{item->Label(), item->Message()->GetInt32(field, 0),
				item->Message()->GetString("calendar", "")};
			if (item->IsMarked()) {
				current = choice.value;
				currentCalendar = choice.calendar;
			}
			choices.push_back(choice);
		}
		delete menu;
	}

	void OpenPicker(Setting setting)
	{
		Preferences prefs;
		std::string calendar, list;
		{
			Store& store = TheApp()->Store();
			std::lock_guard<std::recursive_mutex> lock(store.Mutex());
			prefs = store.Prefs();
			if (Calendar* found = store.DefaultCalendar(false))
				calendar = found->id;
			if (Calendar* found = store.DefaultCalendar(true))
				list = found->id;
		}
		std::vector<Choice> choices;
		int32 current = -2;
		std::string currentCalendar;
		const char* title = "";
		switch (setting) {
			case Setting::WeekStart:
				title = B_TRANSLATE("Week starts on");
				choices = {{B_TRANSLATE("Sunday"), 0, ""}, {B_TRANSLATE("Monday"), 1, ""}};
				current = prefs.weekStart;
				break;
			case Setting::DayStart:
				title = B_TRANSLATE("Day starts at");
				for (int hour = 0; hour <= 12; hour++)
					choices.push_back({Format::Hour(hour), hour, ""});
				current = prefs.dayStartHour;
				break;
			case Setting::Duration:
				title = B_TRANSLATE("Default event length");
				for (int minutes : {15, 30, 45, 60, 90, 120})
					choices.push_back({Format::Duration(minutes), minutes, ""});
				current = prefs.defaultDuration;
				break;
			case Setting::SyncEvery:
				title = B_TRANSLATE("Sync every");
				for (int minutes : {1, 5, 15, 30, 60})
					choices.push_back({MinutesText(minutes), minutes, ""});
				current = prefs.syncMinutes;
				break;
			case Setting::Alarm:
			{
				title = B_TRANSLATE("Default alert");
				auto* menu = new BPopUpMenu("alert");
				DialogKit::AddAlarmItems(menu, prefs.defaultAlarm, 'tmp ');
				FromMenu(menu, "minutes", choices, current, currentCalendar);
				break;
			}
			case Setting::Calendar:
			case Setting::TaskList:
			{
				bool tasks = setting == Setting::TaskList;
				title = tasks ? B_TRANSLATE("Default task list") : B_TRANSLATE("Default calendar");
				auto* menu = new BPopUpMenu("calendar");
				DialogKit::AddCalendarItems(menu, tasks, tasks ? list : calendar, 'tmp ');
				FromMenu(menu, "value", choices, current, currentCalendar);
				current = -2;
				break;
			}
			default:
				return;
		}
		auto* sheet = new mk::ActionSheet(Window(), title);
		for (const auto& choice : choices) {
			BMessage message = PageMessage(kSetSetting, this);
			message.AddInt32("setting", (int32)setting);
			message.AddInt32("value", choice.value);
			message.AddString("calendar", choice.calendar.c_str());
			bool marked = choice.calendar.empty() ? choice.value == current
				: choice.calendar == currentCalendar;
			sheet->AddAction(((marked ? "✓  " : "") + choice.label).c_str(), message);
		}
		sheet->Open();
	}
};


// #pragma mark - Quick entry


class QuickEntryPage : public MobilePage {
public:
	QuickEntryPage(MobilePlanner* planner, const char* backLabel, bool task)
		: MobilePage(planner, "quickEntryPage", B_TRANSLATE("New"), backLabel)
	{
		auto* add = new mk::MetalButton("add", B_TRANSLATE("Add"), new BMessage(kEntryAdd));
		SetBarButton(add);

		BFont big(be_plain_font);
		big.SetSize(ceilf(big.Size() * 1.35f));
		fEntry = new BTextControl("entry", NULL, task ? "todo " : "",
			new BMessage(kEntryAdd));
		fEntry->SetModificationMessage(new BMessage(kEntryChanged));
		fEntry->TextView()->SetFontAndColor(&big);
		// A field as tall as a touch target, the line in its middle.
		float natural = fEntry->MinSize().height;
		float height = mk::TargetSize();
		if (natural < height) {
			float left, top, right, bottom;
			fEntry->TextView()->GetInsets(&left, &top, &right, &bottom);
			float pad = floorf((height - natural) / 2);
			fEntry->TextView()->SetInsets(left, top + pad, right, bottom + pad);
		}
		fEntry->SetExplicitMinSize(BSize(B_SIZE_UNSET, height));
		fEntry->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
		fPreview = new BStringView("preview", "");
		fPreview->SetTruncation(B_TRUNCATE_END);
		fPreview->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

		auto* hint = new BGroupView("hints", B_VERTICAL, 0);
		for (const char* line : {B_TRANSLATE("Examples:"),
				"Lunch with Sam at Cafe Rio tomorrow 12:30pm",
				"Dentist on Friday from 3-4pm alert 30 minutes before",
				"Team sync every Monday at 9am /Work",
				"todo Pay rent due Nov 1 !!"}) {
			auto* text = new BStringView(NULL, line);
			text->SetHighUIColor(B_PANEL_TEXT_COLOR, line[0] == 'E' ? B_NO_TINT : B_DISABLED_LABEL_TINT);
			text->SetTruncation(B_TRUNCATE_END);
			text->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
			hint->GroupLayout()->AddView(text);
		}

		fTable = new mk::TableView("entryDetails");
		auto* event = new BMessage(kEntryDetails);
		event->AddBool("task", false);
		AddRow(fTable, B_TRANSLATE("New Event with Details…"), nullptr, event)->SetGlyph(mk::B_GLYPH_CLOCK);
		auto* todo = new BMessage(kEntryDetails);
		todo->AddBool("task", true);
		AddRow(fTable, B_TRANSLATE("New Task with Details…"), nullptr, todo)->SetGlyph(mk::B_GLYPH_CHECK);

		auto* form = new BGroupView("entryForm", B_VERTICAL, B_USE_SMALL_SPACING);
		form->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		BLayoutBuilder::Group<>(form)
			.SetInsets(B_USE_WINDOW_SPACING)
			.Add(fEntry)
			.Add(fPreview)
			.AddStrut(be_plain_font->Size())
			.Add(hint);
		GroupLayout()->AddView(form);
		GroupLayout()->AddView(mk::Scroll("entryScroll", fTable), 1);
		UpdatePreview();
	}

	void AttachedToWindow() override
	{
		MobilePage::AttachedToWindow();
		fEntry->SetTarget(this);
		fTable->SetTarget(this);
		fEntry->MakeFocus(true);
		BTextView* text = fEntry->TextView();
		text->Select(text->TextLength(), text->TextLength());
	}

	void MessageReceived(BMessage* message) override
	{
		switch (message->what) {
			case kEntryChanged:
				UpdatePreview();
				break;
			case kEntryAdd:
			{
				std::string text = DialogKit::Trim(fEntry->Text());
				if (text.empty() || text == "todo")
					break;
				bool task = Parse().isTask;
				MainWindow* owner = static_cast<MainWindow*>(Window());
				std::string id = owner->QuickEntry(text);
				if (!id.empty())
					mk::ShowToast(Window(), task ? B_TRANSLATE("Task added") : B_TRANSLATE("Event added"));
				fPlanner->PopPage();
				break;
			}
			case kEntryDetails:
			{
				bool task = message->GetBool("task", false);
				QuickEntryResult result = Parse();
				BMessage create(task ? kMsgNewTask : kMsgNewEvent);
				if (!task && !result.title.empty())
					create.AddString("title", result.title.c_str());
				Window()->PostMessage(&create);
				fPlanner->PopPage();
				break;
			}
			default:
				MobilePage::MessageReceived(message);
		}
	}

private:
	QuickEntryResult Parse() const
	{
		int duration, weekStart;
		{
			Store& store = TheApp()->Store();
			std::lock_guard<std::recursive_mutex> lock(store.Mutex());
			duration = store.Prefs().defaultDuration;
			weekStart = store.Prefs().weekStart;
		}
		return ParseQuickEntry(fEntry->Text(), Now(), duration, weekStart);
	}

	void UpdatePreview()
	{
		std::string text = DialogKit::Trim(fEntry->Text());
		if (text.empty() || text == "todo") {
			fPreview->SetText(B_TRANSLATE("Type an event or a task in your own words."));
			return;
		}
		fPreview->SetText(Parse().Describe().c_str());
	}

	BTextControl* fEntry;
	BStringView* fPreview;
};

}	// namespace


// #pragma mark - MobilePage


MobilePage::MobilePage(MobilePlanner* planner, const char* name, const char* title,
	const char* backLabel)
	: BGroupView(name, B_VERTICAL, 0), fPlanner(planner)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fBar = new mk::MetalBar("pageBar");
	fBack = new mk::MetalButton("back", backLabel, new BMessage(kBack),
		mk::B_BACK_BUTTON);
	BLayoutBuilder::Group<>(fBar).Add(fBack)
		.Add(new mk::TitleView("pageTitle", title), 1);
	GroupLayout()->AddView(fBar);
}


void
MobilePage::SetBarButton(mk::MetalButton* button)
{
	fBarButton = button;
	fBar->GroupLayout()->AddView(button);
}


mk::TableView*
MobilePage::Table()
{
	if (fTable == nullptr) {
		fTable = new mk::TableView("pageTable");
		GroupLayout()->AddView(mk::Scroll("pageScroll", fTable), 1);
	}
	return fTable;
}


void
MobilePage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fBack->SetTarget(this);
	if (fBarButton != nullptr)
		fBarButton->SetTarget(this);
	if (fTable != nullptr)
		fTable->SetTarget(this);
}


void
MobilePage::MessageReceived(BMessage* message)
{
	if (message->what == kBack) {
		fPlanner->PopPage();
		return;
	}
	BGroupView::MessageReceived(message);
}


MobilePage*
NewCalendarsPage(MobilePlanner* planner, const char* backLabel)
{
	return new CalendarsPage(planner, backLabel);
}


MobilePage*
NewAccountsPage(MobilePlanner* planner, const char* backLabel)
{
	return new AccountsPage(planner, backLabel);
}


MobilePage*
NewAccountPage(MobilePlanner* planner, const std::string& accountId)
{
	return new AccountPage(planner, accountId);
}


MobilePage*
NewSettingsPage(MobilePlanner* planner, const char* backLabel)
{
	return new SettingsPage(planner, backLabel);
}


MobilePage*
NewQuickEntryPage(MobilePlanner* planner, const char* backLabel, bool task)
{
	return new QuickEntryPage(planner, backLabel, task);
}
