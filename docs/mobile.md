# airCal on air/OS Mobile

airCal declares the Mobile Kit (`MOBV` resource in `resources/airCal.rdef`).
Under the MobileShell, the main window swaps its desktop views for a touch
planner. Back on the desktop it gets its desktop frame, size limits and view
mode back. The date, mode, task list and accounts are shared by both views,
so nothing is lost when switching.

The planner picks its layout from the window's size:

- **Phone**: narrower than 17 × `TargetSize()` (765 px at the default font
  size) or shorter than 9 × `TargetSize()`.
- **Tablet**: everything larger, for example 1280×800 or 1024×1366.

It re-lays itself out on `FrameResized`, so rotating the device or opening
the keyboard switches between the two.

## Layout

**Phone**

- Top bar: **Today**, a Day | Week | Month | List segmented control, and
  search.
- Under it, a week strip of day tiles (a month grid in Month). Tap a day to
  pick it. Swipe the strip sideways for the next or previous week or month.
  The ◀ ▶ buttons do the same.
- The agenda for the chosen day, week, month or list, scrolled with a finger.
  Search filters the List view while you type.
- Bottom bar: **⋯** (Calendars, Accounts, Settings, Sync Now, Import Calendar
  File…, About), Calendar | Tasks, and **+** (quick entry).

**Tablet**

- One top bar holds **⋯**, Calendar | Tasks, Today, the modes, search and
  **+**.
- The month grid sits on the left. The right column shows the chosen day, its
  week or the whole month, scrolled to the chosen day.
- In Tasks, the list sidebar is on the left and the tasks are on the right.

**Tasks**

- Open | Completed filter.
- Tap a task's circle to complete or reopen it. Tap the task itself to edit
  it.

## Pages

Pages are pushed on a `NavigationView`. Each Back button is named after the
page it returns to.

| Page | Desktop counterpart | Contents |
|------|---------------------|----------|
| Calendars | sidebar **Calendars** tab | switch rows per calendar, grouped by account, tinted with the calendar colour |
| Accounts | Accounts window | each account with its sync state; Add Google / CalDAV / Todoist |
| Account | Accounts window row | status, sync switch, Sync Now, Sign In Again…, its calendars, Remove Account (asks first) |
| Settings | Settings window | the same preferences as table rows; choices open action sheets, booleans are switches |
| New (quick entry) | the toolbar entry field | natural-language entry with a live preview, examples, and "with Details…" rows for the full editors |

Calendars, accounts and settings share their logic with the desktop windows
(`AccountKit` and `ApplySetting` in `src/ui/Dialogs.h`). The two cannot
drift apart.

## Editors and sheets

The event and task editors, the account sign-in sheets (Google, CalDAV,
Todoist) and the date and time pickers stay separate windows. In mobile mode:

- they fill the planner's frame;
- their size limits and the not-resizable flag are lifted, so the shell can
  fit them;
- their controls are made finger-sized (`DialogKit::MobilizeControls` in
  `src/ui/MobileForms.cpp`).

On top of that:

- **Editors**: Cancel, the title and Save sit in a top `MetalBar`. Delete
  sits below the form.
- **Sign-in sheets**: they get a title bar.
- **Menu fields**: a tap opens the field's choices as an action sheet, with
  the current choice ticked, instead of a pop-up menu. Repeat, alert,
  calendar, time zone, list, priority and the CalDAV presets all work this
  way.
- **Date and time fields**: a tap opens the touch date or time picker
  instead of the keyboard.
- **Existing items**: they open without focusing the title, so the keyboard
  stays down until a text field is tapped.

Event alerts use the system notification server, the same as on the desktop.

## Code

| File | Role |
|------|------|
| `src/ui/MobilePlanner.cpp/.h` | the root view: bars, modes, agenda and task list, navigation stack |
| `src/ui/MobilePages.cpp/.h` | Calendars, Accounts, Account, Settings and New pages |
| `src/ui/MobileForms.cpp` | touch sizing, menu-field action sheets and window fitting for the dialog windows |
| `src/ui/MainWindow.cpp` | `PrepareWindow`, `SetMobile`, routing of Accounts/Settings to pages |
| `vendor/mobile-kit/MobileKit.h` | vendored Mobile Kit header (identical to the SDK's) |

## Testing

Run the app against the fake cloud, never against real accounts:

```sh
python3 tools/fake-cloud.py --host 0.0.0.0 --port 18488 --seed --state /tmp/fake.json
# in the VM
AIRCAL_CLOUD_BASE=http://10.0.2.2:18488 AIRCAL_SETTINGS_DIR=/Data/aircal \
    AIRCAL_FILE_SECRETS=1 ~/config/non-packaged/apps/airCal
```

Then:

1. Start `MobileShell` in the VM.
2. Add a Todoist account (token `test-todoist-token`) or a Google account
   from ⋯ → Accounts.
3. Check the views at 720×1280 (phone) and 1280×800 (tablet)
   (`screenmode`).
4. Quit the shell and check that the desktop window comes back in the same
   mode and on the same date.

## Known gaps

- An editor window left open while switching from mobile to desktop keeps
  its touch layout until it is closed.
- The Notes fields are plain multi-line text views (keyboard only).
- The event editor's label column stays wide on a phone.
