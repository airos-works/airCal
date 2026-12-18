#include "MobilePlanner.h"

#include "App.h"
#include "Dialogs.h"
#include "MobilePages.h"
#include "DateNavigator.h"
#include "Drawing.h"
#include "Format.h"
#include "MainWindow.h"
#include "Messages.h"
#include "Theme.h"

#include <MobileKit.h>

#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MobilePlanner"


using namespace aircal;
namespace mk = BMobileKit;

namespace {
enum {
	kPage = 'mpag', kFilter = 'mflt', kAdd = 'madd', kMore = 'mmor', kList = 'mlst',
	kMode = 'mmod', kFind = 'mfnd', kSearch = 'msrc', kPop = 'mpop',
	kShowCalendars = 'mcls'
};

const char* kModeNames[] = {"day", "week", "month", "list"};

void
AddSection(mk::TableView* list, const std::string& title)
{
	auto* row = new mk::TableRow(title.c_str());
	row->SetHeader(true);
	list->AddItem(row);
}

// The selected day reads like the leaf of a desk calendar. Keep this in the
// list so it scrolls away with the agenda on a short screen.
class AgendaHeading : public mk::TableRow {
public:
	AgendaHeading(const Date& date, const std::string& summary)
		: TableRow(Format::DateLong(date).c_str(), summary.c_str()), fDate(date)
	{
		SetHeader(true);
	}

	void Update(BView* owner, const BFont* font) override
	{
		TableRow::Update(owner, font);
		SetHeight(ceilf(mk::TargetSize() * 1.55f));
	}

	void DrawItem(BView* owner, BRect frame, bool) override
	{
		const auto& skin = mk::CurrentSkin();
		float unit = be_plain_font->Size();
		owner->PushState();
		mk::DrawPage(owner, frame, frame);
		BRect leaf = frame.InsetByCopy(unit, unit * 0.55f);
		leaf.right = leaf.left + 4 * unit;
		mk::DrawPlate(owner, leaf, 4, skin.fieldBackground, skin.pageBottom);
		BRect cap = leaf.InsetByCopy(1, 1);
		cap.bottom = cap.top + ceilf(unit * 1.35f);
		mk::FillGradient(owner, cap, Theme::Accent(),
			Theme::Mix(Theme::Accent(), make_color(0, 0, 0), 0.3f), 2);
		BFont font(be_bold_font);
		font.SetSize(unit * 0.86f);
		owner->SetFont(&font);
		BString month(Format::MonthShort(fDate.month).c_str());
		month.ToUpper();
		mk::DrawCentered(owner, month.String(), cap, Theme::AccentText(), skin.selectedEmboss);
		BRect number = leaf;
		number.top = cap.bottom + 1;
		font.SetSize(unit * 1.9f);
		owner->SetFont(&font);
		mk::DrawCentered(owner, std::to_string(fDate.day).c_str(), number, skin.pageText,
			skin.controlEmboss);
		float left = leaf.right + unit * 1.2f;
		font.SetSize(unit * 1.6f);
		owner->SetFont(&font);
		mk::DrawEngraved(owner, Format::WeekdayLong(fDate.Weekday()).c_str(),
			BPoint(left, frame.top + Height() / 2), skin.pageText, skin.controlEmboss);
		font = *be_plain_font;
		owner->SetFont(&font);
		mk::DrawEngraved(owner, Detail(), BPoint(left,
			frame.top + Height() / 2 + unit * 1.5f), skin.pageSecondary, skin.controlEmboss);
		owner->SetHighColor(skin.barEdge);
		owner->StrokeLine(frame.LeftBottom(), frame.RightBottom());
		owner->PopState();
	}

private:
	Date fDate;
};

BMessage*
EditTaskMessage(const DisplayTask& task)
{
	auto* message = new BMessage(kMsgEditTask);
	message->AddString("task", task.taskId.c_str());
	return message;
}

class TaskRow : public mk::TableRow {
public:
	TaskRow(const DisplayTask& task, const std::string& detail)
		: mk::TableRow(task.title.c_str(), detail.c_str(), EditTaskMessage(task)),
		fColor(Theme::FromHex(task.color)), fCompleted(task.completed)
	{
		SetAccessory(mk::B_ROW_CHEVRON);
	}

	void DrawItem(BView* owner, BRect frame, bool complete) override
	{
		BRect check = frame;
		check.right = check.left + mk::TargetSize() - 1;
		frame.left = check.right + 1;
		TableRow::DrawItem(owner, frame, complete);
		owner->PushState();
		rgb_color background = ui_color(B_LIST_BACKGROUND_COLOR);
		if (IsSelected()) {
			const auto& skin = mk::CurrentSkin();
			mk::FillGradient(owner, check, skin.fillTop, skin.fillBottom);
		} else {
			owner->SetHighColor(background);
			owner->FillRect(check);
		}
		owner->SetHighColor(Theme::Mix(background, ui_color(B_LIST_ITEM_TEXT_COLOR), 0.16f));
		owner->StrokeLine(check.LeftBottom(), check.RightBottom());
		Drawing::DrawCheck(owner, BPoint((check.left + check.right) / 2,
			(check.top + check.bottom) / 2), be_plain_font->Size() * 0.8f,
			fColor, fCompleted);
		owner->PopState();
	}

	bool Completed() const { return fCompleted; }
private:
	rgb_color fColor;
	bool fCompleted;
};

class PlannerList : public mk::TableView {
public:
	PlannerList() : TableView("plannerRows") {}

	void Draw(BRect update) override
	{
		TableView::Draw(update);
		const int32 count = CountItems();
		if (count == 0)
			return;
		BRect sheet = update;
		float first = ItemFrame(count - 1).bottom + 1;
		sheet.top = std::max(first, sheet.top);
		if (!sheet.IsValid())
			return;
		const auto& skin = mk::CurrentSkin();
		rgb_color paper = Theme::Mix(ui_color(B_LIST_BACKGROUND_COLOR), skin.pageTop, 0.3f);
		SetHighColor(paper);
		FillRect(sheet);
		float spacing = ceilf(mk::TargetSize() * 0.65f);
		SetHighColor(Theme::Mix(paper, skin.pageSecondary, 0.15f));
		float y = first + ceilf((sheet.top - first + 1) / spacing) * spacing - 1;
		for (; y <= sheet.bottom; y += spacing)
			StrokeLine(BPoint(sheet.left, y), BPoint(sheet.right, y));
		float margin = floorf(mk::TargetSize());
		SetHighColor(Theme::Mix(paper, Theme::Accent(), 0.2f));
		StrokeLine(BPoint(margin, sheet.top), BPoint(margin, sheet.bottom));
	}

	void MouseDown(BPoint point) override
	{
		fPendingTask.clear();
		auto* task = CheckAt(point);
		if (task != nullptr) {
			fPendingTask = task->Message()->GetString("task", "");
			SetMouseEventMask(B_POINTER_EVENTS);
		} else
			TableView::MouseDown(point);
	}

	void MouseUp(BPoint point) override
	{
		if (fPendingTask.empty()) {
			TableView::MouseUp(point);
			return;
		}
		auto* task = CheckAt(point);
		if (task != nullptr && task->Message()->GetString("task", "") == fPendingTask) {
			BMessage toggle(kMsgToggleTask);
			toggle.AddString("task", fPendingTask.c_str());
			toggle.AddBool("completed", !task->Completed());
			Window()->PostMessage(&toggle);
		}
		fPendingTask.clear();
	}

private:
	TaskRow* CheckAt(BPoint point)
	{
		return point.x < mk::TargetSize()
			? dynamic_cast<TaskRow*>(RowAt(IndexOf(point))) : nullptr;
	}
	std::string fPendingTask;
};

mk::TableRow*
EventRow(const DisplayEvent& event, bool showDate = false)
{
	auto* edit = new BMessage(kMsgEditEvent);
	edit->AddString("event", event.eventId.c_str());
	edit->AddString("override", event.overrideId.c_str());
	edit->AddInt64("original", event.originalStart);
	edit->AddString("originalDate", event.originalDate.ToIso().c_str());
	std::string detail = event.allDay ? B_TRANSLATE("All day") : Format::TimeRange(event.start, event.end);
	if (showDate)
		detail = Format::RelativeDay(event.startDate) + " · " + detail;
	if (!event.location.empty())
		detail += " · " + event.location;
	auto* row = new mk::TableRow(event.title.c_str(), detail.c_str(), edit);
	row->SetGlyph(mk::B_GLYPH_CLOCK, Theme::FromHex(event.color));
	row->SetAccessory(mk::B_ROW_CHEVRON);
	return row;
}


std::string
DayTitle(const Date& date)
{
	std::string relative = Format::RelativeDay(date);
	std::string medium = Format::DateMedium(date);
	return relative == medium ? medium : relative + " · " + medium;
}


std::string
TaskDetail(const DisplayTask& task, bool showList)
{
	std::string detail;
	if (task.hasDue) {
		detail = Format::RelativeDay(task.dueDate);
		if (task.dueHasTime)
			detail += " · " + Format::Time(task.dueTime);
	}
	if (showList) {
		if (!detail.empty())
			detail += " · ";
		detail += task.listName;
	}
	return detail.empty() ? B_TRANSLATE("No due date") : detail;
}
}

MobilePlanner::MobilePlanner(MainWindow* owner)
	: BGroupView("mobilePlanner", B_VERTICAL, 0), fOwner(owner)
{
	SetFlags(Flags() | B_FRAME_EVENTS);
	fRoot = new BGroupView("plannerRoot", B_VERTICAL, 0);
	fDates = new DateNavigator(owner->CurrentDate(), false, 0, owner, kMsgGoToDate, true);
	fList = new PlannerList();
	fBody = new BGroupView("plannerBody", B_VERTICAL, 0);
	fLists = new mk::TableView("taskLists");
	fListSidebar = mk::Scroll("taskListScroll", fLists);
	fListSidebar->SetExplicitMaxSize(BSize(mk::TargetSize() * 6, B_SIZE_UNLIMITED));
	fListSidebar->SetExplicitMinSize(BSize(mk::TargetSize() * 4, 0));

	// Search sits over the list (List mode).
	fSearchBar = new mk::MetalBar("searchBar");
	fSearch = new mk::SearchField("search", B_TRANSLATE("Search events and tasks"), new BMessage(kSearch));
	BLayoutBuilder::Group<>(fSearchBar).Add(fSearch, 1);
	fListColumn = new BGroupView("listColumn", B_VERTICAL, 0);
	BLayoutBuilder::Group<>(fListColumn).Add(fSearchBar)
		.Add(mk::Scroll("plannerScroll", fList), 1);
	BLayoutBuilder::Group<>(fBody).Add(fDates, 0).Add(fListSidebar, 0.5f)
		.Add(fListColumn, 1);
	fListSidebar->Hide();
	fSearchBar->Hide();

	// One bar at the top: Today, the modes and search for the calendar, or
	// the open/completed filter for tasks. On a tablet it also takes the
	// bottom bar's controls (more, the tabs and add).
	fTopBar = new mk::MetalBar("plannerTopBar");
	fToday = new mk::MetalButton("today", B_TRANSLATE("Today"), new BMessage(kMsgGoToday));
	fModes = new mk::SegmentedControl("calendarModes", new BMessage(kMode));
	for (const char* label : {B_TRANSLATE("Day"), B_TRANSLATE("Week"), B_TRANSLATE("Month"), B_TRANSLATE("List")})
		fModes->AddSegment(label);
	fFind = new mk::MetalButton("find", NULL, new BMessage(kFind),
		mk::B_PLAIN_BUTTON, mk::B_GLYPH_SEARCH);
	fTaskTitle = new mk::TitleView("taskTitle", B_TRANSLATE("Tasks"));
	fFilter = new mk::SegmentedControl("taskStatus", new BMessage(kFilter));
	fFilter->AddSegment(B_TRANSLATE("Open"));
	fFilter->AddSegment(B_TRANSLATE("Completed"));
	auto makeMore = [] {
		return new mk::MetalButton("more", NULL, new BMessage(kMore),
			mk::B_ROUNDED_BUTTON, mk::B_GLYPH_MORE);
	};
	auto makeTabs = [] {
		auto* tabs = new mk::SegmentedControl("plannerTabs", new BMessage(kPage));
		tabs->AddSegment(B_TRANSLATE("Calendar"));
		tabs->AddSegment(B_TRANSLATE("Tasks"));
		return tabs;
	};
	auto makeAdd = [] {
		return new mk::MetalButton("newItem", NULL, new BMessage(kAdd),
			mk::B_ROUNDED_BUTTON, mk::B_GLYPH_ADD);
	};
	fTopMore = makeMore();
	fTopTabs = makeTabs();
	fTopAdd = makeAdd();
	BLayoutBuilder::Group<>(fTopBar).Add(fTopMore).Add(fTopTabs).Add(fToday).AddGlue()
		.Add(fModes).Add(fTaskTitle, 1).AddGlue().Add(fFilter).Add(fFind).Add(fTopAdd);

	fBottomBar = new mk::MetalBar("plannerBar", mk::B_MOBILE_BOTTOM_BAR);
	fMore = makeMore();
	fTabs = makeTabs();
	fAdd = makeAdd();
	BLayoutBuilder::Group<>(fBottomBar).Add(fMore).AddGlue().Add(fTabs).AddGlue().Add(fAdd);
	BLayoutBuilder::Group<>(fRoot).Add(fTopBar).Add(fBody, 1).Add(fBottomBar);

	fNav = new mk::NavigationView("plannerPages");
	fNav->CardLayout()->AddView(fRoot);
	fNav->CardLayout()->SetVisibleItem((int32)0);
	BLayoutBuilder::Group<>(this).Add(fNav, 1);
}


void
MobilePlanner::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	for (BControl* control : std::initializer_list<BControl*>{fFilter, fTabs, fAdd, fMore,
			fModes, fFind, fTopTabs, fTopAdd, fTopMore})
		control->SetTarget(this);
	fToday->SetTarget(fOwner);
	fSearch->SetTarget(BMessenger(this));
	fList->SetTarget(fOwner);
	fLists->SetTarget(this);
}


void
MobilePlanner::FrameResized(float width, float height)
{
	BGroupView::FrameResized(width, height);
	// A portrait phone (720 pixels at the default font) is narrower than 17
	// touch targets; a tablet in either orientation is wider.
	bool tablet = width >= 17 * mk::TargetSize() && height >= 9 * mk::TargetSize();
	if (tablet == fTablet && fLaidOut)
		return;
	fTablet = tablet;
	fLaidOut = true;
	UpdateLayout();
	if (!IsHidden())
		Reload();
}


void
MobilePlanner::UpdateLayout()
{
	auto* layout = fBody->GroupLayout();
	layout->SetOrientation(fTablet ? B_HORIZONTAL : B_VERTICAL);
	layout->SetItemWeight(0, fTablet ? 0.9f : 0);
	fDates->SetMonthLayout(fTablet || fMode == kMonthMode);
	auto setVisible = [](BView* view, bool visible) {
		if (visible == view->IsHidden(view)) {
			if (visible)
				view->Show();
			else
				view->Hide();
		}
	};
	for (BView* view : std::initializer_list<BView*>{fToday, fModes, fFind})
		setVisible(view, !fTasks);
	setVisible(fTaskTitle, fTasks);
	setVisible(fFilter, fTasks);
	for (BView* view : std::initializer_list<BView*>{fTopMore, fTopTabs, fTopAdd})
		setVisible(view, fTablet);
	setVisible(fBottomBar, !fTablet);
	setVisible(fListSidebar, fTasks && fTablet);
	setVisible(fDates, !fTasks && (fTablet || fMode != kListMode));
	setVisible(fSearchBar, !fTasks && fMode == kListMode);
	fFind->SetHighlighted(!fTasks && fMode == kListMode);
	fModes->Select(fMode);
	fTabs->Select(fTasks ? 1 : 0);
	fTopTabs->Select(fTasks ? 1 : 0);
}


void
MobilePlanner::FollowViewMode(const std::string& mode)
{
	if (fTellingOwner)
		return;
	if (mode == "tasks") {
		ShowTasks(true);
		return;
	}
	int calendarMode = mode == "day" ? kDayMode : mode == "week" ? kWeekMode : kMonthMode;
	fTasks = false;
	SetMode(calendarMode, false);
}


void
MobilePlanner::ShowTasks(bool tasks)
{
	fTasks = tasks;
	UpdateLayout();
	Reload(true);
}


void
MobilePlanner::SetMode(int mode, bool tellOwner)
{
	fMode = mode;
	fTasks = false;
	if (tellOwner && mode != kListMode) {
		// The desktop shows the same view after the shell quits.
		fTellingOwner = true;
		fOwner->SetViewMode(kModeNames[mode]);
		fTellingOwner = false;
	}
	UpdateLayout();
	Reload(true);
}


void
MobilePlanner::Reload(bool resetScroll)
{
	if (MobilePage* page = TopPage())
		page->Refresh();
	float scroll = resetScroll ? 0 : fList->Bounds().top;
	fList->RemoveRows();
	fScrollTo = -1;
	Date date = fOwner->CurrentDate();
	fOwner->SetTitle(fTasks ? B_TRANSLATE("airCal — Tasks")
		: Format::Fill(B_TRANSLATE("airCal — %1"), {Format::DateMedium(date)}).c_str());
	fList->SetEmptyText("");
	if (fTasks)
		LoadTasks();
	else {
		UpdateMarkers();
		switch (fMode) {
			case kDayMode:
				LoadDay();
				break;
			case kWeekMode:
			{
				int weekStart;
				{
					std::lock_guard<std::recursive_mutex> lock(TheApp()->Store().Mutex());
					weekStart = TheApp()->Store().Prefs().weekStart;
				}
				Date first = date.AddDays(-((date.Weekday() - weekStart + 7) % 7));
				LoadDays(first, first.AddDays(6), false);
				break;
			}
			case kMonthMode:
				if (fTablet)
					LoadDays(Date(date.year, date.month, 1),
						Date(date.year, date.month, 1).AddMonths(1).AddDays(-1), true);
				else
					LoadDay();
				break;
			case kListMode:
				if (fSearchText.empty())
					LoadDays(date, date.AddDays(59), true);
				else
					LoadSearch();
				break;
		}
	}
	// A list of several days opens at the chosen day.
	if (resetScroll && fScrollTo > 0)
		scroll = fList->ItemFrame(fScrollTo).top;
	if (auto* bar = fList->ScrollBar(B_VERTICAL))
		bar->SetValue(scroll);
}


Date
MobilePlanner::Step(int direction) const
{
	Date date = fOwner->CurrentDate();
	if (fTasks)
		return date;
	if (fTablet || fMode == kMonthMode)
		return date.AddMonths(direction);
	if (fMode == kDayMode)
		return date.AddDays(direction);
	return date.AddDays(direction * 7);
}


void
MobilePlanner::UpdateMarkers()
{
	Date date = fOwner->CurrentDate();
	Store& store = TheApp()->Store();
	Preferences prefs;
	{
		std::lock_guard<std::recursive_mutex> lock(store.Mutex());
		prefs = store.Prefs();
	}
	fDates->SetWeekStart(prefs.weekStart);
	fDates->SetDate(date);
	Date first = fDates->FirstDate(), last = first.AddDays(fDates->DayCount() - 1);
	std::map<int64_t, uint32> markers;
	for (const auto& event : store.EventsBetween(StartOfDay(first), StartOfDay(last.AddDays(1)))) {
		int64_t end = std::min(last, event.endDate).DayNumber();
		for (int64_t day = std::max(first, event.startDate).DayNumber(); day <= end; ++day)
			markers.emplace(day, event.color);
	}
	if (prefs.showTasksInCalendar) {
		for (const auto& task : store.TasksBetween(first, last, prefs.showCompleted))
			markers.emplace(task.dueDate.DayNumber(), task.color);
	}
	fDates->SetMarkers(std::move(markers));
}


void
MobilePlanner::LoadListSidebar()
{
	Store& store = TheApp()->Store();
	fLists->RemoveRows();
	AddSection(fLists, B_TRANSLATE("Task lists"));
	auto addList = [this](const std::string& id, const char* name, rgb_color color, bool writable) {
		auto* choose = new BMessage(kList);
		choose->AddString("list", id.c_str());
		auto* row = new mk::TableRow(name, NULL, choose);
		row->SetGlyph(mk::B_GLYPH_FOLDER, color);
		if (id == fSelectedList)
			row->SetAccessory(mk::B_ROW_CHECK);
		fLists->AddItem(row);
	};
	std::vector<Calendar> lists;
	{
		std::lock_guard<std::recursive_mutex> lock(store.Mutex());
		for (const auto& calendar : store.Calendars()) {
			auto* account = store.FindAccount(calendar->accountId);
			if (calendar->tasks && calendar->visible && account != nullptr && account->enabled)
				lists.push_back(*calendar);
		}
	}
	if (std::none_of(lists.begin(), lists.end(), [this](const Calendar& list) {
		return list.id == fSelectedList;
	}))
		fSelectedList.clear();
	addList("", B_TRANSLATE("All lists"), mk::CurrentSkin().pageSecondary, true);
	for (const auto& list : lists)
		addList(list.id, list.name.c_str(), Theme::FromHex(list.color), !list.readOnly);
}


void
MobilePlanner::LoadTasks()
{
	bool completed = fFilter->Value() == 1;
	fList->SetEmptyText(completed ? B_TRANSLATE("No completed tasks") : B_TRANSLATE("No open tasks"));
	Store& store = TheApp()->Store();
	if (fTablet)
		LoadListSidebar();
	auto tasks = store.TaskList(fTablet ? fSelectedList : "", completed);
	std::string lastList;
	for (const auto& task : tasks) {
		if (task.completed != completed)
			continue;
		if (lastList != task.calendarId) {
			AddSection(fList, task.listName);
			lastList = task.calendarId;
		}
		fList->AddItem(new TaskRow(task, TaskDetail(task, false)));
	}
}


void
MobilePlanner::LoadDay()
{
	Date date = fOwner->CurrentDate();
	Store& store = TheApp()->Store();
	Preferences prefs;
	{
		std::lock_guard<std::recursive_mutex> lock(store.Mutex());
		prefs = store.Prefs();
	}
	int eventCount = 0;
	int taskCount = 0;
	for (const auto& event : store.EventsBetween(StartOfDay(date), StartOfDay(date.AddDays(1)))) {
		if (date < event.startDate || date > event.endDate)
			continue;
		++eventCount;
		fList->AddItem(EventRow(event));
	}
	if (prefs.showTasksInCalendar) {
		for (const auto& task : store.TasksBetween(date, date, prefs.showCompleted)) {
			if (task.dueDate == date) {
				fList->AddItem(new TaskRow(task, TaskDetail(task, true)));
				++taskCount;
			}
		}
	}
	std::string summary;
	if (eventCount != 0)
		summary = Format::Plural(B_TRANSLATE("{0, plural, one{# event} other{# events}}"), eventCount);
	if (taskCount != 0) {
		if (!summary.empty())
			summary += " · ";
		summary += Format::Plural(B_TRANSLATE("{0, plural, one{# task due} other{# tasks due}}"),
			taskCount);
	}
	fList->AddItem(new AgendaHeading(date, summary.empty() ? B_TRANSLATE("Nothing scheduled") : summary), 0);
}


void
MobilePlanner::LoadDays(const Date& first, const Date& last, bool skipEmpty)
{
	Store& store = TheApp()->Store();
	Preferences prefs;
	{
		std::lock_guard<std::recursive_mutex> lock(store.Mutex());
		prefs = store.Prefs();
	}
	auto events = store.EventsBetween(StartOfDay(first), StartOfDay(last.AddDays(1)));
	std::vector<DisplayTask> tasks;
	if (prefs.showTasksInCalendar)
		tasks = store.TasksBetween(first, last, prefs.showCompleted);
	int shown = 0;
	for (Date day = first; !(last < day); day = day.AddDays(1)) {
		std::vector<mk::TableRow*> rows;
		for (const auto& event : events) {
			if (!(day < event.startDate) && !(day > event.endDate))
				rows.push_back(EventRow(event));
		}
		for (const auto& task : tasks) {
			if (task.dueDate == day)
				rows.push_back(new TaskRow(task, TaskDetail(task, true)));
		}
		if (rows.empty() && skipEmpty)
			continue;
		std::string title = DayTitle(day);
		if (rows.empty())
			title = Format::Fill(B_TRANSLATE("%1 — nothing scheduled"), {title});
		if (day == fOwner->CurrentDate()
			|| (fScrollTo < 0 && fOwner->CurrentDate() < day))
			fScrollTo = fList->CountItems();
		AddSection(fList, title);
		for (auto* row : rows)
			fList->AddItem(row);
		shown += rows.size();
	}
	if (shown == 0 && skipEmpty)
		fList->SetEmptyText(B_TRANSLATE("Nothing scheduled"));
}


void
MobilePlanner::LoadSearch()
{
	Store& store = TheApp()->Store();
	auto events = store.Search(fSearchText, 80);
	auto tasks = store.SearchTasks(fSearchText, 40);
	fList->SetEmptyText(B_TRANSLATE("No results"));
	if (!events.empty()) {
		AddSection(fList, B_TRANSLATE("Events"));
		for (const auto& event : events)
			fList->AddItem(EventRow(event, true));
	}
	if (!tasks.empty()) {
		AddSection(fList, B_TRANSLATE("Tasks"));
		for (const auto& task : tasks)
			fList->AddItem(new TaskRow(task, TaskDetail(task, true)));
	}
}


MobilePage*
MobilePlanner::TopPage() const
{
	BCardLayout* layout = fNav->CardLayout();
	int32 count = layout->CountItems();
	if (count < 2)
		return nullptr;
	return dynamic_cast<MobilePage*>(layout->ItemAt(count - 1)->View());
}


void
MobilePlanner::PushPage(MobilePage* page)
{
	if (page != nullptr)
		fNav->Push(page);
}


void
MobilePlanner::PopPage()
{
	Looper()->PostMessage(kPop, this);
}


void
MobilePlanner::PopToRoot()
{
	while (fNav->Back()) {
	}
}


void
MobilePlanner::OpenAccounts()
{
	PopToRoot();
	PushPage(NewAccountsPage(this, fTasks ? B_TRANSLATE("Tasks") : B_TRANSLATE("Calendar")));
}


void
MobilePlanner::OpenSettings()
{
	PopToRoot();
	PushPage(NewSettingsPage(this, fTasks ? B_TRANSLATE("Tasks") : B_TRANSLATE("Calendar")));
}


bool
MobilePlanner::RouteToPage(BMessage* message)
{
	if (message->what == kShowCalendars) {
		PushPage(NewCalendarsPage(this, fTasks ? B_TRANSLATE("Tasks") : B_TRANSLATE("Calendar")));
		return true;
	}
	void* target = nullptr;
	if (message->FindPointer("mobile:page", &target) != B_OK)
		return false;
	BCardLayout* layout = fNav->CardLayout();
	for (int32 i = 1; i < layout->CountItems(); i++) {
		if (layout->ItemAt(i)->View() == target) {
			static_cast<BView*>(target)->MessageReceived(message);
			break;
		}
	}
	return true;
}


void
MobilePlanner::MessageReceived(BMessage* message)
{
	const char* back = fTasks ? B_TRANSLATE("Tasks") : B_TRANSLATE("Calendar");
	switch (message->what) {
		case kPage:
		{
			auto* tabs = fTablet ? fTopTabs : fTabs;
			if (tabs->Value() == 1)
				fOwner->SetViewMode("tasks");
			else if (fMode == kListMode)
				ShowTasks(false);
			else
				fOwner->SetViewMode(kModeNames[fMode]);
			break;
		}
		case kMode:
			SetMode(fModes->Value(), true);
			break;
		case kFind:
			if (fMode != kListMode)
				SetMode(kListMode, false);
			fSearch->TextView()->MakeFocus(true);
			break;
		case kSearch:
		{
			std::string text = message->GetString("text", "");
			if (text != fSearchText) {
				fSearchText = text;
				Reload(true);
			}
			break;
		}
		case kList:
			fSelectedList = message->GetString("list", "");
			Reload(true);
			break;
		case kFilter:
			Reload(true);
			break;
		case kPop:
			if (fNav->Back() && TopPage() == nullptr)
				Reload();
			break;
		case kAdd:
			PushPage(NewQuickEntryPage(this, back, fTasks));
			break;
		case kShowCalendars:
			PushPage(NewCalendarsPage(this, back));
			break;
		case kMore:
		{
			auto* sheet = new mk::ActionSheet(fOwner, "airCal");
			sheet->AddActivity(B_TRANSLATE("Calendars"), mk::B_GLYPH_CLOCK, BMessage(kShowCalendars));
			sheet->AddActivity(B_TRANSLATE("Accounts"), mk::B_GLYPH_GLOBE, BMessage(kMsgShowAccounts));
			sheet->AddActivity(B_TRANSLATE("Settings"), mk::B_GLYPH_MORE, BMessage(kMsgShowSettings));
			sheet->AddActivity(B_TRANSLATE("Sync Now"), mk::B_GLYPH_RELOAD, BMessage(kMsgSyncNow));
			sheet->AddAction(B_TRANSLATE("Import Calendar File…"), BMessage(kMsgImport));
			sheet->AddAction(B_TRANSLATE("About airCal"), BMessage(B_ABOUT_REQUESTED));
			sheet->Open();
			break;
		}
		default:
			BGroupView::MessageReceived(message);
	}
}
