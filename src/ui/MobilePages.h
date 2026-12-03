// Pages pushed on the touch planner's navigation stack in air/OS Mobile:
// calendars, accounts, settings and quick entry. Each is the touch version of
// a desktop window and shares its logic (Dialogs.h).
#pragma once

#include <GroupView.h>

#include <string>

class MobilePlanner;
namespace BMobileKit {
	class MetalBar;
	class MetalButton;
	class TableView;
}

class MobilePage : public BGroupView {
public:
	// backLabel names the page the Back button returns to.
	MobilePage(MobilePlanner* planner, const char* name, const char* title,
		const char* backLabel);

	// The store or the accounts changed.
	virtual void Refresh() {}
	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

protected:
	// A button at the right end of the bar (Add, Done).
	void SetBarButton(BMobileKit::MetalButton* button);
	// A table filling the page under the bar, targeting this page.
	BMobileKit::TableView* Table();

	MobilePlanner* fPlanner;
	BMobileKit::MetalBar* fBar;
	BMobileKit::MetalButton* fBack;
	BMobileKit::MetalButton* fBarButton = nullptr;
	BMobileKit::TableView* fTable = nullptr;
};

MobilePage* NewCalendarsPage(MobilePlanner* planner, const char* backLabel);
MobilePage* NewAccountsPage(MobilePlanner* planner, const char* backLabel);
MobilePage* NewAccountPage(MobilePlanner* planner, const std::string& accountId);
MobilePage* NewSettingsPage(MobilePlanner* planner, const char* backLabel);
// task: start with "todo " so the entry becomes a task.
MobilePage* NewQuickEntryPage(MobilePlanner* planner, const char* backLabel, bool task);
