// The editor and settings windows. Each opens (or brings forward) its window;
// they talk to the store through TheApp() and post kMsgItemSaved to the main
// window after saving.
#pragma once

#include "core/Editing.h"

#include <SupportDefs.h>

#include <string>

class BWindow;

// Edits an existing event / occurrence (ref.eventId set) or creates one from
// `draft` (ref.eventId empty; draft has calendarId, times, maybe title).
// `anchor` is the screen point the editor appears next to (popover style);
// pass a negative x to center it on the main window.
void OpenEventEditor(const aircal::OccurrenceRef& ref, const aircal::Event& draft,
	float anchorX = -1, float anchorY = -1);

// Edits an existing task (taskId) or creates one from `draft`.
void OpenTaskEditor(const std::string& taskId, const aircal::Task& draft,
	float anchorX = -1, float anchorY = -1);

void OpenAccountsWindow();
// Starts adding an account right away: "google", "caldav", "todoist".
void OpenAddAccount(const std::string& type);
void OpenSettingsWindow();

// Changes one preference as the settings window does (saved, applied live).
// value: the number of the choice (minutes for Alarm, 0/1 for switches);
// calendar: the calendar id for Calendar and TaskList.
enum class Setting {
	WeekStart, DayStart, Duration, Alarm, Calendar, TaskList, SyncEvery,
	Use24Hour, ShowTasks, ShowCompleted, Notifications
};
void ApplySetting(Setting setting, int32 value, const std::string& calendar = "");

// Accounts, shared by the accounts window and the touch layout.
namespace AccountKit {
const char* TypeLabel(aircal::AccountType type);
std::string SyncText(const aircal::Account& account);
bool NeedsSignIn(const aircal::Account& account);
// Show or hide a calendar; returns whether it is visible now.
bool ToggleCalendar(const std::string& calendarId);
void SetEnabled(const std::string& accountId, bool enabled);
// Asks first; returns true when the account was removed.
bool Remove(const std::string& accountId);
// The sign-in sheet for a new account (reauthId empty) or an existing one.
void OpenSignIn(aircal::AccountType type, const std::string& reauthId, BWindow* parent);
}

// Asks which occurrences a change applies to. Returns false when cancelled.
// `deleting` changes the wording ("Delete" vs "Save").
bool AskEditScope(BWindow* parent, bool deleting, aircal::EditScope& scope);
