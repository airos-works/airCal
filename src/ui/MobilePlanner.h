// airCal's touch layout in air/OS Mobile: the calendar (day, week, month and
// list with search) and the task planner, with pages for calendars,
// accounts, settings and quick entry on a navigation stack.
#pragma once

#include <GroupView.h>

#include "core/Store.h"

class DateNavigator;
class MainWindow;
class MobilePage;
namespace BMobileKit {
	class MetalBar;
	class MetalButton;
	class NavigationView;
	class SearchField;
	class SegmentedControl;
	class TableView;
	class TitleView;
}

class MobilePlanner : public BGroupView {
public:
	explicit MobilePlanner(MainWindow* owner);

	// Follows the main window's view mode: "day", "week", "month" ("year")
	// show the calendar in that mode, "tasks" the task planner.
	void FollowViewMode(const std::string& mode);
	void Reload(bool resetScroll = false);
	aircal::Date Step(int direction) const;
	bool IsTablet() const { return fTablet; }

	// Navigation stack. PopPage() goes back once the current message is
	// handled (a page may ask from its own handler).
	void PushPage(MobilePage* page);
	void PopPage();
	void PopToRoot();
	void OpenAccounts();
	void OpenSettings();
	// Delivers a message carrying "mobile:page" (an action sheet's choice)
	// to that page if it is still open. Returns whether it was one.
	bool RouteToPage(BMessage* message);

	void FrameResized(float width, float height) override;
	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	enum Mode { kDayMode = 0, kWeekMode, kMonthMode, kListMode };

	void ShowTasks(bool tasks);
	void SetMode(int mode, bool tellOwner);
	void UpdateLayout();
	void LoadDay();
	void LoadDays(const aircal::Date& first, const aircal::Date& last, bool skipEmpty);
	void LoadSearch();
	void LoadTasks();
	void LoadListSidebar();
	void UpdateMarkers();
	MobilePage* TopPage() const;

	MainWindow* fOwner;
	BMobileKit::NavigationView* fNav;
	BGroupView* fRoot;
	BGroupView* fBody;
	BGroupView* fListColumn;
	DateNavigator* fDates;
	BMobileKit::MetalBar* fTopBar;
	BMobileKit::MetalBar* fBottomBar;
	BMobileKit::TitleView* fTaskTitle;
	BMobileKit::MetalButton* fTopMore;
	BMobileKit::SegmentedControl* fTopTabs;
	BMobileKit::MetalButton* fTopAdd;
	BMobileKit::SegmentedControl* fModes;
	BMobileKit::MetalButton* fToday;
	BMobileKit::MetalButton* fFind;
	BMobileKit::MetalBar* fSearchBar;
	BMobileKit::SearchField* fSearch;
	BMobileKit::SegmentedControl* fFilter;
	BMobileKit::SegmentedControl* fTabs;
	BMobileKit::MetalButton* fAdd;
	BMobileKit::MetalButton* fMore;
	BMobileKit::TableView* fList;
	BMobileKit::TableView* fLists;
	BView* fListSidebar;
	std::string fSelectedList;
	std::string fSearchText;
	int fMode = kDayMode;
	int32 fScrollTo = -1;	// the row of the chosen day after a reload
	bool fTasks = false;
	bool fTablet = false;
	bool fLaidOut = false;
	bool fTellingOwner = false;
};
