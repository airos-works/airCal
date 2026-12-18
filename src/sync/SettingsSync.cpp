#include "SettingsSync.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

using nlohmann::json;

namespace aircal {

namespace {

const int kFormat = 1;
const char* const kKinds[] = {"accounts", "calendars", "events", "tasks"};

typedef std::set<std::string> IdSet;

// What this computer last exported or imported ("known"), and the ids of
// what was removed on this or another computer ("removed").
struct State {
	std::map<std::string, IdSet> known;
	std::map<std::string, IdSet> removed;

	bool operator==(const State& other) const
	{
		return known == other.known && removed == other.removed;
	}
};


// --- Files -------------------------------------------------------------------

bool
ReadText(const std::string& path, std::string& out)
{
	FILE* file = fopen(path.c_str(), "rb");
	if (file == nullptr)
		return false;
	out.clear();
	char buffer[65536];
	size_t count;
	while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0)
		out.append(buffer, count);
	bool ok = ferror(file) == 0;
	fclose(file);
	return ok;
}


void
MakeParents(const std::string& path)
{
	for (size_t slash = path.find('/', 1); slash != std::string::npos;
			slash = path.find('/', slash + 1))
		mkdir(path.substr(0, slash).c_str(), 0700);
}


// Atomically, and always 0600: the server hashes the mode with the data.
bool
WriteText(const std::string& path, const std::string& data)
{
	MakeParents(path);
	std::string temporary = path + ".tmp";
	int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0)
		return false;
	fchmod(fd, 0600);
	size_t written = 0;
	while (written < data.size()) {
		ssize_t count = write(fd, data.data() + written, data.size() - written);
		if (count < 0 && errno == EINTR)
			continue;
		if (count <= 0) {
			close(fd);
			unlink(temporary.c_str());
			return false;
		}
		written += (size_t)count;
	}
	fsync(fd);
	close(fd);
	if (rename(temporary.c_str(), path.c_str()) != 0) {
		unlink(temporary.c_str());
		return false;
	}
	return true;
}


// The one text form of a document: sorted keys (json objects are std::map),
// tabs, a final newline.
std::string
Dump(const json& j)
{
	return j.dump(1, '\t', false, json::error_handler_t::replace) + "\n";
}


std::string
Str(const json& j, const char* key)
{
	auto it = j.find(key);
	return it != j.end() && it->is_string() ? it->get<std::string>()
		: std::string();
}


bool
Bool(const json& j, const char* key, bool fallback)
{
	auto it = j.find(key);
	return it != j.end() && it->is_boolean() ? it->get<bool>() : fallback;
}


int64_t
Int(const json& j, const char* key, int64_t fallback)
{
	auto it = j.find(key);
	return it != j.end() && it->is_number() ? it->get<int64_t>() : fallback;
}


IdSet
Ids(const json& j, const char* key)
{
	IdSet result;
	auto it = j.find(key);
	if (it != j.end() && it->is_array()) {
		for (auto& value : *it) {
			if (value.is_string() && !value.get<std::string>().empty())
				result.insert(value.get<std::string>());
		}
	}
	return result;
}


json
IdArray(const IdSet& ids)
{
	json array = json::array();
	for (auto& id : ids)
		array.push_back(id);
	return array;
}


// An array of objects ordered by their ids.
json
SortedArray(const std::map<std::string, json>& items)
{
	json array = json::array();
	for (auto& item : items)
		array.push_back(item.second);
	return array;
}


std::string
Lower(const std::string& text)
{
	std::string result = text;
	for (char& c : result) {
		if (c >= 'A' && c <= 'Z')
			c = c - 'A' + 'a';
	}
	return result;
}


State
LoadState(const std::string& path)
{
	State state;
	std::string text;
	if (!ReadText(path, text))
		return state;
	json j = json::parse(text, nullptr, false);
	if (!j.is_object())
		return state;
	for (const char* kind : kKinds) {
		auto known = j.find("known");
		if (known != j.end() && known->is_object())
			state.known[kind] = Ids(*known, kind);
		auto removed = j.find("removed");
		if (removed != j.end() && removed->is_object())
			state.removed[kind] = Ids(*removed, kind);
	}
	return state;
}


bool
SaveState(const std::string& path, const State& state)
{
	json known = json::object();
	json removed = json::object();
	for (const char* kind : kKinds) {
		auto k = state.known.find(kind);
		known[kind] = IdArray(k != state.known.end() ? k->second : IdSet());
		auto r = state.removed.find(kind);
		removed[kind] = IdArray(r != state.removed.end() ? r->second : IdSet());
	}
	return WriteText(path, Dump(json{{"format", kFormat}, {"known", known},
		{"removed", removed}}));
}


// --- The portable forms ------------------------------------------------------

json
PortableAccount(const Account& a)
{
	return json{{"id", a.id}, {"type", AccountTypeName(a.type)},
		{"name", a.name}, {"user", a.user}, {"server", a.server},
		{"principal", a.principal}, {"enabled", a.enabled}};
}


// The sign-in, without what expires within the hour (an access token that
// comes with a refresh token is renewed on each computer), with the time it
// was made so the newest sign-in of an account wins everywhere.
json
PortableCredentials(const Credentials& c)
{
	json j = c.Identity();
	if (!j.empty() && c.changed != 0)
		j["changed"] = c.changed;
	return j;
}


Credentials
CredentialsFromPortable(const json& j)
{
	Credentials c;
	c.refreshToken = Str(j, "refresh");
	c.clientId = Str(j, "clientId");
	c.clientSecret = Str(j, "clientSecret");
	c.password = Str(j, "password");
	c.apiToken = Str(j, "apiToken");
	c.accessToken = Str(j, "access");
	auto changed = j.find("changed");
	c.changed = changed != j.end() && changed->is_number()
		? changed->get<int64_t>() : 0;
	return c;
}


json
PortableCalendar(const Calendar& c)
{
	return json{{"id", c.id}, {"account", c.accountId},
		{"remoteId", c.remoteId}, {"name", c.name}, {"color", c.color},
		{"events", c.events}, {"tasks", c.tasks}, {"visible", c.visible},
		{"readOnly", c.readOnly}, {"primary", c.primary},
		{"parent", c.parentId}, {"order", c.order},
		{"defaultAlarms", c.defaultAlarms}};
}


// The settings of a calendar; its sync state (ctag, sync token) stays.
void
ApplyCalendar(Calendar& c, const json& j)
{
	std::string remoteId = Str(j, "remoteId");
	if (remoteId != c.remoteId) {
		c.ctag.clear();
		c.syncToken.clear();
	}
	c.remoteId = remoteId;
	c.name = Str(j, "name");
	c.color = (uint32_t)Int(j, "color", c.color);
	c.events = Bool(j, "events", c.events);
	c.tasks = Bool(j, "tasks", c.tasks);
	c.visible = Bool(j, "visible", c.visible);
	c.readOnly = Bool(j, "readOnly", c.readOnly);
	c.primary = Bool(j, "primary", c.primary);
	c.parentId = Str(j, "parent");
	c.order = (int)Int(j, "order", c.order);
	c.defaultAlarms.clear();
	auto alarms = j.find("defaultAlarms");
	if (alarms != j.end() && alarms->is_array()) {
		for (auto& value : *alarms) {
			if (value.is_number())
				c.defaultAlarms.push_back(value.get<int>());
		}
	}
}


// Events and tasks as the store keeps them, less the bookkeeping of this
// computer.
json
PortableItem(const std::string& text)
{
	json j = json::parse(text, nullptr, false);
	if (!j.is_object())
		return json();
	j.erase("pending");
	j.erase("revision");
	j.erase("etag");
	return j;
}


json
PortableEvent(const Event& e)
{
	return PortableItem(EventToJsonText(e));
}


json
PortableTask(const Task& t)
{
	return PortableItem(TaskToJsonText(t));
}


json
PortablePreferences(const Preferences& p)
{
	// Not the window frame, sidebar width, view or task filter: those are
	// about this computer's screen.
	return json{{"weekStart", p.weekStart}, {"dayStartHour", p.dayStartHour},
		{"defaultDuration", p.defaultDuration},
		{"defaultAlarm", p.defaultAlarm}, {"syncMinutes", p.syncMinutes},
		{"showCompleted", p.showCompleted},
		{"showTasksInCalendar", p.showTasksInCalendar},
		{"use24Hour", p.use24Hour}, {"defaultCalendar", p.defaultCalendar},
		{"defaultTaskList", p.defaultTaskList},
		{"notifications", p.notifications}};
}


bool
IsLocalCalendar(const Store& store, const std::string& calendarId)
{
	Calendar* calendar = store.FindCalendar(calendarId);
	if (calendar == nullptr)
		return false;
	Account* account = store.FindAccount(calendar->accountId);
	return account != nullptr && account->type == AccountType::Local;
}


// What goes out: the remote accounts, the calendars (less those made in
// airCal that are not on their server yet: the other computers would make
// them again), and the events and tasks of the local calendars.
bool
ExportsCalendar(const Store& store, const Calendar& calendar)
{
	Account* account = store.FindAccount(calendar.accountId);
	return account != nullptr
		&& (account->type == AccountType::Local || !calendar.pendingCreate);
}


bool
ExportsEvent(const Store& store, const Event& event)
{
	return event.pending != Pending::Delete
		&& IsLocalCalendar(store, event.calendarId);
}


bool
ExportsTask(const Store& store, const Task& task)
{
	return task.pending != Pending::Delete
		&& IsLocalCalendar(store, task.calendarId);
}


// The ids of what goes out, by kind.
std::map<std::string, IdSet>
CurrentIds(Store& store)
{
	std::map<std::string, IdSet> ids;
	for (auto& account : store.Accounts()) {
		if (account->type != AccountType::Local)
			ids["accounts"].insert(account->id);
	}
	for (auto& calendar : store.Calendars()) {
		if (ExportsCalendar(store, *calendar))
			ids["calendars"].insert(calendar->id);
	}
	for (auto& event : store.Events()) {
		if (ExportsEvent(store, *event))
			ids["events"].insert(event->id);
	}
	for (auto& task : store.Tasks()) {
		if (ExportsTask(store, *task))
			ids["tasks"].insert(task->id);
	}
	return ids;
}


// The key two computers' copies of a local event or task share: the
// iCalendar UID (an override: with the instance it replaces), else the id.
std::string
EventKey(const Event& e)
{
	if (e.uid.empty())
		return "id:" + e.id;
	std::string key = "uid:" + e.uid;
	if (e.IsOverride()) {
		key += "#" + (e.recurrenceId != 0 ? std::to_string(e.recurrenceId)
			: e.recurrenceDate.ToIso());
	}
	return key;
}


std::string
TaskKey(const Task& t)
{
	return t.uid.empty() ? "id:" + t.id : "uid:" + t.uid;
}


// --- Renaming ids ------------------------------------------------------------
// Two computers that set up the same thing on their own gave it different
// ids; the imported id wins, so that both export the same.

void
RekeyAccount(Store& store, Account& account, const std::string& id)
{
	for (auto& calendar : store.Calendars()) {
		if (calendar->accountId == account.id)
			calendar->accountId = id;
	}
	account.id = id;
}


void
RekeyCalendar(Store& store, Calendar& calendar, const std::string& id)
{
	const std::string old = calendar.id;
	for (auto& event : store.Events()) {
		if (event->calendarId == old)
			event->calendarId = id;
	}
	for (auto& task : store.Tasks()) {
		if (task->calendarId == old)
			task->calendarId = id;
	}
	for (auto& other : store.Calendars()) {
		if (other->parentId == old)
			other->parentId = id;
	}
	Preferences& prefs = store.Prefs();
	if (prefs.defaultCalendar == old)
		prefs.defaultCalendar = id;
	if (prefs.defaultTaskList == old)
		prefs.defaultTaskList = id;
	if (prefs.taskFilter == "list:" + old)
		prefs.taskFilter = "list:" + id;
	calendar.id = id;
}


void
RekeyEvent(Store& store, Event& event, const std::string& id)
{
	for (auto& other : store.Events()) {
		if (other->masterId == event.id)
			other->masterId = id;
	}
	event.id = id;
}


void
RekeyTask(Store& store, Task& task, const std::string& id)
{
	for (auto& other : store.Tasks()) {
		if (other->parentId == task.id)
			other->parentId = id;
	}
	task.id = id;
}


// --- Reading an export --------------------------------------------------------

struct Document {
	bool present = false;
	json root;
};


std::string
ReadDocument(const std::string& path, Document& document)
{
	std::string text;
	if (!ReadText(path, text))
		return "";
	json j = json::parse(text, nullptr, false);
	if (!j.is_object())
		return "The airCal settings from the other computer are damaged.";
	if (Int(j, "format", 0) > kFormat) {
		return "These airCal settings come from a newer airCal: update airCal "
			"on this computer to take them.";
	}
	document.present = true;
	document.root = j;
	return "";
}


json
Items(const Document& document, const char* key)
{
	if (!document.present)
		return json::array();
	auto it = document.root.find(key);
	return it != document.root.end() && it->is_array() ? *it : json::array();
}


IdSet
Removed(const Document& document)
{
	return document.present ? Ids(document.root, "removed") : IdSet();
}

}	// namespace


SettingsSync::SettingsSync(Store& store, Secrets& secrets,
	const std::string& dataDirectory, const std::string& googleClientPath)
	:
	fStore(store),
	fSecrets(secrets),
	fStatePath(dataDirectory + "/" + StateFileName()),
	fGoogleClientPath(googleClientPath)
{
}


std::string
SettingsSync::Export(const std::string& directory)
{
	// A copy under the lock; the key store is read without it (it can wait
	// on an access prompt).
	std::vector<Account> accounts;
	std::map<std::string, json> calendars, events, tasks;
	json preferences;
	std::map<std::string, IdSet> current;
	{
		std::lock_guard<std::recursive_mutex> lock(fStore.Mutex());
		for (auto& account : fStore.Accounts()) {
			if (account->type != AccountType::Local)
				accounts.push_back(*account);
		}
		for (auto& calendar : fStore.Calendars()) {
			if (ExportsCalendar(fStore, *calendar))
				calendars[calendar->id] = PortableCalendar(*calendar);
		}
		for (auto& event : fStore.Events()) {
			if (!ExportsEvent(fStore, *event))
				continue;
			json j = PortableEvent(*event);
			if (j.is_object())
				events[event->id] = j;
		}
		for (auto& task : fStore.Tasks()) {
			if (!ExportsTask(fStore, *task))
				continue;
			json j = PortableTask(*task);
			if (j.is_object())
				tasks[task->id] = j;
		}
		preferences = PortablePreferences(fStore.Prefs());
	}

	std::map<std::string, json> accountItems;
	for (const Account& account : accounts) {
		json j = PortableAccount(account);
		Credentials credentials;
		// A Todoist grant rotates its refresh token at every renewal: two
		// computers sharing one would sign each other out. Each computer
		// signs in to Todoist for itself (a personal API token does go).
		if (Credentials::Load(fSecrets, account.id, credentials)
			&& !credentials.RotatingGrant(account.type)) {
			json secret = PortableCredentials(credentials);
			if (!secret.empty())
				j["credentials"] = secret;
		}
		accountItems[account.id] = j;
	}

	for (auto& item : accountItems)
		current["accounts"].insert(item.first);
	for (auto& item : calendars)
		current["calendars"].insert(item.first);
	for (auto& item : events)
		current["events"].insert(item.first);
	for (auto& item : tasks)
		current["tasks"].insert(item.first);

	// What was exported or imported before and is gone now was removed here.
	State before = LoadState(fStatePath);
	State state;
	bool anyRemoved = false;
	for (const char* kind : kKinds) {
		IdSet removed = before.removed[kind];
		for (auto& id : before.known[kind]) {
			if (current[kind].count(id) == 0)
				removed.insert(id);
		}
		// never a removal of what is here
		for (auto& id : current[kind])
			removed.erase(id);
		state.removed[kind] = removed;
		state.known[kind] = current[kind];
		anyRemoved = anyRemoved || !removed.empty();
	}

	// Nothing worth syncing yet: no files, and the server takes this
	// computer as not set up (a fresh airCal has a local calendar and a
	// task list of its own, which must not go out and replace anything).
	bool anything = !accountItems.empty() || !events.empty() || !tasks.empty()
		|| anyRemoved;
	if (anything) {
		struct {
			const char* name;
			json document;
		} files[] = {
			{"accounts.json", {{"format", kFormat},
				{"accounts", SortedArray(accountItems)},
				{"removed", IdArray(state.removed["accounts"])}}},
			{"calendars.json", {{"format", kFormat},
				{"calendars", SortedArray(calendars)},
				{"removed", IdArray(state.removed["calendars"])}}},
			{"preferences.json", {{"format", kFormat},
				{"preferences", preferences}}},
			{"local/events.json", {{"format", kFormat},
				{"events", SortedArray(events)},
				{"removed", IdArray(state.removed["events"])}}},
			{"local/tasks.json", {{"format", kFormat},
				{"tasks", SortedArray(tasks)},
				{"removed", IdArray(state.removed["tasks"])}}},
		};
		for (auto& file : files) {
			std::string path = directory + "/" + file.name;
			if (!WriteText(path, Dump(file.document)))
				return std::string("airCal could not write ") + path + ": "
					+ strerror(errno);
		}

		std::string text;
		if (ReadText(fGoogleClientPath, text)) {
			json client = json::parse(text, nullptr, false);
			if (client.is_object()
				&& !WriteText(directory + "/google-client.json", Dump(client)))
				return std::string("airCal could not write the Google client: ")
					+ strerror(errno);
		}
	}

	if (!(state == before) && !SaveState(fStatePath, state))
		return "airCal could not keep what it exported in " + fStatePath + ".";
	return "";
}


std::string
SettingsSync::Import(const std::string& directory, bool* _changed)
{
	if (_changed != nullptr)
		*_changed = false;

	Document accountsDocument, calendarsDocument, preferencesDocument,
		eventsDocument, tasksDocument;
	struct {
		const char* name;
		Document* document;
	} files[] = {
		{"accounts.json", &accountsDocument},
		{"calendars.json", &calendarsDocument},
		{"preferences.json", &preferencesDocument},
		{"local/events.json", &eventsDocument},
		{"local/tasks.json", &tasksDocument},
	};
	for (auto& file : files) {
		std::string error = ReadDocument(directory + "/" + file.name,
			*file.document);
		if (!error.empty())
			return error;
	}
	// The other computer had nothing to sync: nothing to merge either.
	if (!accountsDocument.present)
		return "";

	State state = LoadState(fStatePath);
	State before = state;
	std::map<std::string, IdSet> imported;
	struct CredentialUpdate {
		json secret;
		AccountType type = AccountType::Local;
		bool failing = false;	// the account's last sync failed here
	};
	std::map<std::string, CredentialUpdate> credentialUpdates;
	std::vector<std::pair<std::string, std::string>> credentialRenames;
	std::vector<std::string> credentialRemovals;
	bool changed = false;

	{
		std::lock_guard<std::recursive_mutex> lock(fStore.Mutex());

		// Removed here since the last export: not taken back from what the
		// other computer had (the removal goes out with the next export).
		std::map<std::string, IdSet> current = CurrentIds(fStore);
		for (const char* kind : kKinds) {
			for (auto& id : state.known[kind]) {
				if (current[kind].count(id) == 0)
					state.removed[kind].insert(id);
			}
		}

		// Removed on another computer: removed here.
		IdSet removedAccounts = Removed(accountsDocument);
		for (auto& id : removedAccounts) {
			Account* account = fStore.FindAccount(id);
			if (account != nullptr && account->type != AccountType::Local) {
				fStore.RemoveAccount(id);
				credentialRemovals.push_back(id);
				changed = true;
			}
		}
		IdSet removedCalendars = Removed(calendarsDocument);
		for (auto& id : removedCalendars) {
			if (fStore.FindCalendar(id) != nullptr) {
				fStore.RemoveCalendar(id);
				changed = true;
			}
		}
		IdSet removedEvents = Removed(eventsDocument);
		for (auto& id : removedEvents) {
			Event* event = fStore.FindEvent(id);
			if (event != nullptr && IsLocalCalendar(fStore, event->calendarId)) {
				fStore.RemoveEvent(id);
				changed = true;
			}
		}
		IdSet removedTasks = Removed(tasksDocument);
		for (auto& id : removedTasks) {
			Task* task = fStore.FindTask(id);
			if (task != nullptr && IsLocalCalendar(fStore, task->calendarId)) {
				fStore.RemoveTask(id);
				changed = true;
			}
		}
		state.removed["accounts"].insert(removedAccounts.begin(),
			removedAccounts.end());
		state.removed["calendars"].insert(removedCalendars.begin(),
			removedCalendars.end());
		state.removed["events"].insert(removedEvents.begin(),
			removedEvents.end());
		state.removed["tasks"].insert(removedTasks.begin(), removedTasks.end());

		// --- Accounts: added, or updated (their sync state stays).
		json accountItems = Items(accountsDocument, "accounts");
		IdSet incomingAccounts;
		for (auto& item : accountItems) {
			if (item.is_object())
				incomingAccounts.insert(Str(item, "id"));
		}
		for (auto& item : accountItems) {
			if (!item.is_object())
				continue;
			std::string id = Str(item, "id");
			std::string typeName = Str(item, "type");
			AccountType type = AccountTypeFromName(typeName);
			// removed here (that goes out with the next export), or of a
			// kind this airCal does not know
			if (id.empty() || type == AccountType::Local
				|| typeName != AccountTypeName(type)
				|| state.removed["accounts"].count(id) != 0)
				continue;

			Account* account = fStore.FindAccount(id);
			if (account != nullptr && account->type != type)
				continue;
			if (account == nullptr) {
				// The same account, signed in to on both computers.
				for (auto& candidate : fStore.Accounts()) {
					if (candidate->type == type
						&& incomingAccounts.count(candidate->id) == 0
						&& Lower(candidate->user) == Lower(Str(item, "user"))
						&& candidate->server == Str(item, "server")) {
						credentialRenames.push_back({candidate->id, id});
						RekeyAccount(fStore, *candidate, id);
						account = candidate.get();
						changed = true;
						break;
					}
				}
			}
			if (account == nullptr) {
				Account fresh;
				fresh.id = id;
				fresh.type = type;
				account = &fStore.AddAccount(fresh);
				changed = true;
			}
			Account updated = *account;
			updated.name = Str(item, "name");
			updated.user = Str(item, "user");
			updated.server = Str(item, "server");
			updated.principal = Str(item, "principal");
			updated.enabled = Bool(item, "enabled", true);
			if (updated.server != account->server)
				updated.syncState.clear();
			if (PortableAccount(updated) != PortableAccount(*account)) {
				*account = updated;
				changed = true;
			}
			auto credentials = item.find("credentials");
			if (credentials != item.end() && credentials->is_object())
				credentialUpdates[id] = {*credentials, account->type,
					!account->lastError.empty()};
			imported["accounts"].insert(id);
		}

		// --- Calendars
		json calendarItems = Items(calendarsDocument, "calendars");
		IdSet incomingCalendars;
		for (auto& item : calendarItems) {
			if (item.is_object())
				incomingCalendars.insert(Str(item, "id"));
		}
		IdSet claimed;
		for (auto& item : calendarItems) {
			if (!item.is_object())
				continue;
			std::string id = Str(item, "id");
			std::string accountId = Str(item, "account");
			Account* account = fStore.FindAccount(accountId);
			if (id.empty() || account == nullptr
				|| state.removed["calendars"].count(id) != 0)
				continue;
			bool local = account->type == AccountType::Local;

			Calendar* calendar = fStore.FindCalendar(id);
			if (calendar != nullptr && calendar->accountId != accountId)
				continue;
			if (calendar == nullptr) {
				// The same calendar under another id: for a remote
				// account the one with the same server id, for "On My
				// Computer" the one with the same name and kind (each
				// computer starts with a "Calendar" and "Reminders").
				for (auto& candidate : fStore.Calendars()) {
					if (candidate->accountId != accountId
						|| incomingCalendars.count(candidate->id) != 0
						|| claimed.count(candidate->id) != 0)
						continue;
					bool same = local
						? candidate->name == Str(item, "name")
							&& candidate->events == Bool(item, "events", true)
							&& candidate->tasks == Bool(item, "tasks", false)
						: !candidate->remoteId.empty()
							&& candidate->remoteId == Str(item, "remoteId");
					if (same) {
						RekeyCalendar(fStore, *candidate, id);
						calendar = candidate.get();
						changed = true;
						break;
					}
				}
			}
			if (calendar == nullptr) {
				Calendar fresh;
				fresh.id = id;
				fresh.accountId = accountId;
				fresh.remoteId = Str(item, "remoteId");
				calendar = &fStore.AddCalendar(fresh);
				changed = true;
			}
			claimed.insert(id);
			Calendar updated = *calendar;
			ApplyCalendar(updated, item);
			if (PortableCalendar(updated) != PortableCalendar(*calendar)
				|| updated.ctag != calendar->ctag) {
				*calendar = updated;
				changed = true;
			}
			imported["calendars"].insert(id);
		}

		// --- Events of the local calendars: the newer change wins. Masters
		// before overrides, so that overrides find their masters' ids.
		std::map<std::string, Event*> eventsByKey;
		for (auto& event : fStore.Events()) {
			if (IsLocalCalendar(fStore, event->calendarId))
				eventsByKey[EventKey(*event)] = event.get();
		}
		json eventItems = Items(eventsDocument, "events");
		IdSet incomingEvents;
		for (auto& item : eventItems) {
			if (item.is_object())
				incomingEvents.insert(Str(item, "id"));
		}
		for (int pass = 0; pass < 2; pass++) {
			for (auto& item : eventItems) {
				if (!item.is_object() || Str(item, "master").empty() != (pass == 0))
					continue;
				Event incoming;
				if (!EventFromJsonText(item.dump(-1, ' ', false,
						json::error_handler_t::replace), incoming)
					|| incoming.id.empty()
					|| state.removed["events"].count(incoming.id) != 0
					|| !IsLocalCalendar(fStore, incoming.calendarId))
					continue;
				incoming.pending = Pending::None;
				incoming.etag.clear();

				Event* event = fStore.FindEvent(incoming.id);
				if (event != nullptr && !IsLocalCalendar(fStore, event->calendarId))
					continue;
				if (event == nullptr) {
					auto found = eventsByKey.find(EventKey(incoming));
					if (found != eventsByKey.end()
						&& fStore.FindEvent(found->second->id) == found->second
						&& incomingEvents.count(found->second->id) == 0) {
						event = found->second;
						RekeyEvent(fStore, *event, incoming.id);
						changed = true;
					}
				}
				if (event == nullptr) {
					incoming.revision = 0;
					fStore.AddEvent(incoming);
					changed = true;
				} else {
					std::string theirs = Dump(PortableEvent(incoming));
					std::string ours = Dump(PortableEvent(*event));
					if (theirs != ours && (incoming.updated > event->updated
						|| (incoming.updated == event->updated && theirs > ours))) {
						incoming.revision = event->revision;
						*event = incoming;
						changed = true;
					}
				}
				imported["events"].insert(incoming.id);
			}
		}

		// --- Tasks of the local lists
		std::map<std::string, Task*> tasksByKey;
		for (auto& task : fStore.Tasks()) {
			if (IsLocalCalendar(fStore, task->calendarId))
				tasksByKey[TaskKey(*task)] = task.get();
		}
		json taskItems = Items(tasksDocument, "tasks");
		IdSet incomingTasks;
		for (auto& item : taskItems) {
			if (item.is_object())
				incomingTasks.insert(Str(item, "id"));
		}
		for (auto& item : taskItems) {
			if (!item.is_object())
				continue;
			Task incoming;
			if (!TaskFromJsonText(item.dump(-1, ' ', false,
					json::error_handler_t::replace), incoming)
				|| incoming.id.empty()
				|| state.removed["tasks"].count(incoming.id) != 0
				|| !IsLocalCalendar(fStore, incoming.calendarId))
				continue;
			incoming.pending = Pending::None;
			incoming.etag.clear();

			Task* task = fStore.FindTask(incoming.id);
			if (task != nullptr && !IsLocalCalendar(fStore, task->calendarId))
				continue;
			if (task == nullptr) {
				auto found = tasksByKey.find(TaskKey(incoming));
				if (found != tasksByKey.end()
					&& fStore.FindTask(found->second->id) == found->second
					&& incomingTasks.count(found->second->id) == 0) {
					task = found->second;
					RekeyTask(fStore, *task, incoming.id);
					changed = true;
				}
			}
			if (task == nullptr) {
				incoming.revision = 0;
				fStore.AddTask(incoming);
				changed = true;
			} else {
				std::string theirs = Dump(PortableTask(incoming));
				std::string ours = Dump(PortableTask(*task));
				if (theirs != ours && (incoming.updated > task->updated
					|| (incoming.updated == task->updated && theirs > ours))) {
					incoming.revision = task->revision;
					*task = incoming;
					changed = true;
				}
			}
			imported["tasks"].insert(incoming.id);
		}

		// --- Preferences
		const json& prefs = preferencesDocument.present
				&& preferencesDocument.root.contains("preferences")
			? preferencesDocument.root["preferences"] : json();
		if (prefs.is_object()) {
			const json& p = prefs;
			Preferences updated = fStore.Prefs();
			updated.weekStart = (int)((Int(p, "weekStart", updated.weekStart) % 7
				+ 7) % 7);
			updated.dayStartHour = std::max(0, std::min(20,
				(int)Int(p, "dayStartHour", updated.dayStartHour)));
			updated.defaultDuration = std::max(5,
				(int)Int(p, "defaultDuration", updated.defaultDuration));
			updated.defaultAlarm = (int)Int(p, "defaultAlarm",
				updated.defaultAlarm);
			updated.syncMinutes = std::max(1,
				(int)Int(p, "syncMinutes", updated.syncMinutes));
			updated.showCompleted = Bool(p, "showCompleted",
				updated.showCompleted);
			updated.showTasksInCalendar = Bool(p, "showTasksInCalendar",
				updated.showTasksInCalendar);
			updated.use24Hour = Bool(p, "use24Hour", updated.use24Hour);
			updated.notifications = Bool(p, "notifications",
				updated.notifications);
			// a default calendar this computer has
			std::string calendar = Str(p, "defaultCalendar");
			if (calendar.empty() || fStore.FindCalendar(calendar) != nullptr)
				updated.defaultCalendar = calendar;
			std::string list = Str(p, "defaultTaskList");
			if (list.empty() || fStore.FindCalendar(list) != nullptr)
				updated.defaultTaskList = list;
			if (PortablePreferences(updated)
					!= PortablePreferences(fStore.Prefs())) {
				fStore.Prefs() = updated;
				changed = true;
			}
		}

		if (changed)
			fStore.MarkDirty();
	}

	// --- The key store, without the store's lock (it can wait on a prompt).
	for (auto& id : credentialRemovals)
		fSecrets.Remove("account:" + id);
	for (auto& rename : credentialRenames) {
		Credentials credentials;
		Credentials existing;
		if (Credentials::Load(fSecrets, rename.first, credentials)) {
			if (!Credentials::Load(fSecrets, rename.second, existing))
				credentials.Save(fSecrets, rename.second);
			fSecrets.Remove("account:" + rename.first);
		}
	}
	for (auto& update : credentialUpdates) {
		const CredentialUpdate& incoming = update.second;
		Credentials theirs = CredentialsFromPortable(incoming.secret);
		Credentials credentials;
		bool had = Credentials::Load(fSecrets, update.first, credentials);
		if (had && credentials.SameSignIn(theirs)) {
			// The same sign-in: only take its time stamp, so that both
			// computers export the same thing.
			if (theirs.changed > credentials.changed) {
				credentials.changed = theirs.changed;
				if (!credentials.Save(fSecrets, update.first, true))
					return "airCal could not store the sign-in of an account "
						"in the key store.";
			}
			continue;
		}
		// A Todoist grant from an older airCal: never in place of this
		// computer's own (it would sign one of the two computers out).
		if (had && theirs.RotatingGrant(incoming.type))
			continue;
		// Otherwise the newer sign-in wins. What came from the cloud may be
		// older than what is here: it waited while airCal ran, and airCal
		// renewed or was signed in to again meanwhile. On a tie (sign-ins
		// stored by an older airCal) the cloud's wins only when the one here
		// no longer works.
		bool take = !had || theirs.changed > credentials.changed
			|| (theirs.changed == credentials.changed && incoming.failing);
		if (!take)
			continue;
		Credentials merged = credentials;
		auto adopt = [](const std::string& value, std::string& field) {
			if (!value.empty())
				field = value;
		};
		adopt(theirs.refreshToken, merged.refreshToken);
		adopt(theirs.clientId, merged.clientId);
		adopt(theirs.clientSecret, merged.clientSecret);
		adopt(theirs.password, merged.password);
		adopt(theirs.apiToken, merged.apiToken);
		if (!theirs.accessToken.empty()) {
			merged.accessToken = theirs.accessToken;
			merged.expires = 0;
		} else if (merged.refreshToken != credentials.refreshToken
			|| merged.clientId != credentials.clientId) {
			// another sign-in: its access token comes with the next sync
			merged.accessToken.clear();
			merged.expires = 0;
		}
		merged.changed = theirs.changed;
		if (!merged.Save(fSecrets, update.first, true)) {
			return "airCal could not store the sign-in of an account in the "
				"key store.";
		}
	}

	// --- The Google OAuth client
	std::string text;
	if (ReadText(directory + "/google-client.json", text)) {
		json incoming = json::parse(text, nullptr, false);
		std::string localText;
		json local = ReadText(fGoogleClientPath, localText)
			? json::parse(localText, nullptr, false) : json();
		if (incoming.is_object() && incoming != local
			&& !WriteText(fGoogleClientPath, Dump(incoming))) {
			return "airCal could not write " + fGoogleClientPath + ": "
				+ strerror(errno);
		}
	}

	// What came is known now; what was here and not in it stays, to go out
	// with the next export.
	for (const char* kind : kKinds) {
		IdSet& known = state.known[kind];
		known.insert(imported[kind].begin(), imported[kind].end());
	}
	if (!(state == before) && !SaveState(fStatePath, state))
		return "airCal could not keep what it imported in " + fStatePath + ".";

	if (_changed != nullptr)
		*_changed = changed;
	return "";
}


bool
SettingsSync::WriteResult(const std::string& directory,
	const std::string& error)
{
	std::string text = error.empty() ? std::string("ok") : error;
	std::replace(text.begin(), text.end(), '\n', ' ');
	return WriteText(directory + "/.result", text + "\n");
}

}	// namespace aircal
