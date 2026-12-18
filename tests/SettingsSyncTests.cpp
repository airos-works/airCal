#include "Test.h"
#include "core/Store.h"
#include "sync/SettingsSync.h"

#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace aircal;

namespace {

std::string
TempDir()
{
	char path[] = "/tmp/aircal-settings-sync-XXXXXX";
	return mkdtemp(path);
}


class MemorySecrets : public Secrets {
public:
	bool Get(const std::string& key, std::string& value) override
	{
		auto found = entries.find(key);
		if (found == entries.end())
			return false;
		value = found->second;
		return true;
	}
	bool Set(const std::string& key, const std::string& value) override
	{
		entries[key] = value;
		writes++;
		return true;
	}
	void Remove(const std::string& key) override { entries.erase(key); }

	std::map<std::string, std::string> entries;
	int writes = 0;
};


std::string
ReadAll(const std::string& path)
{
	FILE* file = fopen(path.c_str(), "rb");
	if (file == nullptr)
		return "";
	std::string text;
	char buffer[4096];
	size_t count;
	while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0)
		text.append(buffer, count);
	fclose(file);
	return text;
}


void
Collect(const std::string& base, const std::string& relative,
	std::map<std::string, std::string>& files)
{
	std::string path = relative.empty() ? base : base + "/" + relative;
	DIR* dir = opendir(path.c_str());
	if (dir == nullptr)
		return;
	while (struct dirent* entry = readdir(dir)) {
		std::string name = entry->d_name;
		if (name == "." || name == "..")
			continue;
		std::string child = relative.empty() ? name : relative + "/" + name;
		struct stat st;
		if (stat((base + "/" + child).c_str(), &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
			Collect(base, child, files);
		else
			files[child] = ReadAll(base + "/" + child);
	}
	closedir(dir);
}


// All files below a directory, path -> content.
std::map<std::string, std::string>
Files(const std::string& directory)
{
	std::map<std::string, std::string> files;
	Collect(directory, "", files);
	return files;
}


// One computer: a store, a key store, a settings folder.
struct Computer {
	std::string root;
	Store store;
	MemorySecrets secrets;

	Computer() : root(TempDir()), store(root + "/airCal")
	{
		mkdir((root + "/airCal").c_str(), 0700);
		store.Load();
	}

	SettingsSync Sync()
	{
		return SettingsSync(store, secrets, root + "/airCal",
			root + "/airCal/google-client.json");
	}

	std::string Export()
	{
		std::string directory = TempDir();
		std::string error = Sync().Export(directory);
		CHECK_EQ(error, std::string());
		return directory;
	}

	bool Import(const std::string& directory)
	{
		bool changed = false;
		std::string error = Sync().Import(directory, &changed);
		CHECK_EQ(error, std::string());
		return changed;
	}

	Calendar* LocalCalendar(bool tasks)
	{
		for (auto& calendar : store.Calendars()) {
			if (calendar->accountId == "local" && calendar->tasks == tasks)
				return calendar.get();
		}
		return nullptr;
	}

	Account& AddGoogle(const std::string& id, const std::string& user)
	{
		Account account;
		account.id = id;
		account.type = AccountType::Google;
		account.name = user;
		account.user = user;
		account.lastSync = 1700000000 + rand() % 1000;
		account.syncState = "{\"token\":\"" + std::to_string(rand()) + "\"}";
		Credentials credentials;
		credentials.accessToken = "access-" + std::to_string(rand());
		credentials.expires = 1800000000 + rand() % 1000;
		credentials.refreshToken = "refresh-" + user;
		credentials.clientId = "client";
		credentials.clientSecret = "secret";
		credentials.Save(secrets, id);
		return store.AddAccount(account);
	}

	Calendar& AddRemoteCalendar(const std::string& id,
		const std::string& accountId, const std::string& remoteId)
	{
		Calendar calendar;
		calendar.id = id;
		calendar.accountId = accountId;
		calendar.remoteId = remoteId;
		calendar.name = remoteId;
		calendar.syncToken = "token-" + std::to_string(rand());
		calendar.ctag = "ctag-" + std::to_string(rand());
		return store.AddCalendar(calendar);
	}

	Event& AddLocalEvent(const std::string& id, const std::string& title,
		Instant updated)
	{
		Event event;
		event.id = id;
		event.calendarId = LocalCalendar(false)->id;
		event.title = title;
		event.start = 1800000000;
		event.end = event.start + 3600;
		event.updated = updated;
		event.revision = rand() % 10;
		event.pending = Pending::None;
		return store.AddEvent(event);
	}
};

}	// namespace


TEST(SettingsSyncFreshExportsNothing)
{
	Computer fresh;
	std::string directory = fresh.Export();
	CHECK(Files(directory).empty());
	// and an empty import changes nothing
	CHECK(!fresh.Import(directory));
}


TEST(SettingsSyncExportLeavesSyncStateOut)
{
	Computer a;
	a.AddGoogle("g1", "me@example.com");
	a.AddRemoteCalendar("c1", "g1", "primary");
	std::string directory = a.Export();
	auto files = Files(directory);
	CHECK(files.count("accounts.json") == 1);
	CHECK(files.count("calendars.json") == 1);
	CHECK(files.count("preferences.json") == 1);
	CHECK(files.count("local/events.json") == 1);
	CHECK(files.count("local/tasks.json") == 1);
	std::string accounts = files["accounts.json"];
	CHECK(accounts.find("refresh-me@example.com") != std::string::npos);
	CHECK(accounts.find("access-") == std::string::npos);
	CHECK(accounts.find("lastSync") == std::string::npos);
	CHECK(accounts.find("syncState") == std::string::npos);
	std::string calendars = files["calendars.json"];
	CHECK(calendars.find("token-") == std::string::npos);
	CHECK(calendars.find("ctag") == std::string::npos);
	CHECK(files["preferences.json"].find("windowFrame") == std::string::npos);
	struct stat st;
	CHECK(stat((directory + "/accounts.json").c_str(), &st) == 0
		&& (st.st_mode & 0777) == 0600);
}


TEST(SettingsSyncSameSettingsSameFiles)
{
	// The same settings, entered in another order and with other sync
	// state, make the same files.
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	a.AddGoogle("g2", "work@example.com");
	a.AddRemoteCalendar("c1", "g1", "primary");
	a.AddRemoteCalendar("c2", "g2", "team");

	b.AddGoogle("g2", "work@example.com");
	b.AddGoogle("g1", "me@example.com");
	b.AddRemoteCalendar("c2", "g2", "team");
	b.AddRemoteCalendar("c1", "g1", "primary");
	// the same local calendars and events (as after a sync)
	for (int kind = 0; kind < 2; kind++) {
		Calendar* ours = a.LocalCalendar(kind == 1);
		Calendar* theirs = b.LocalCalendar(kind == 1);
		theirs->id = ours->id;
	}
	a.AddLocalEvent("e1", "Dentist", 100);
	a.AddLocalEvent("e2", "Haircut", 200);
	b.AddLocalEvent("e2", "Haircut", 200);
	b.AddLocalEvent("e1", "Dentist", 100);
	a.store.Prefs().windowFrame = "1 2 3 4";
	b.store.Prefs().windowFrame = "5 6 7 8";

	CHECK(Files(a.Export()) == Files(b.Export()));
}


TEST(SettingsSyncNewComputerGetsEverything)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	a.AddRemoteCalendar("c1", "g1", "primary").visible = false;
	a.store.Prefs().weekStart = 1;
	a.store.Prefs().defaultCalendar = "c1";
	a.AddLocalEvent("e1", "Dentist", 100);
	std::string fromA = a.Export();

	CHECK(b.Import(fromA));
	Account* account = b.store.FindAccount("g1");
	CHECK(account != nullptr);
	CHECK(account != nullptr && account->user == "me@example.com");
	Credentials credentials;
	CHECK(Credentials::Load(b.secrets, "g1", credentials));
	CHECK_EQ(credentials.refreshToken, std::string("refresh-me@example.com"));
	CHECK(credentials.accessToken.empty());
	Calendar* calendar = b.store.FindCalendar("c1");
	CHECK(calendar != nullptr && !calendar->visible);
	CHECK(calendar != nullptr && calendar->syncToken.empty());
	CHECK_EQ(b.store.Prefs().weekStart, 1);
	CHECK_EQ(b.store.Prefs().defaultCalendar, std::string("c1"));
	Event* event = b.store.FindEvent("e1");
	CHECK(event != nullptr && event->title == "Dentist");

	// b's own "Calendar" and "Reminders" became a's: no second copies
	int local = 0;
	for (auto& item : b.store.Calendars())
		local += item->accountId == "local";
	CHECK_EQ(local, 2);
	CHECK(event != nullptr && event->calendarId == a.LocalCalendar(false)->id);

	// and b now exports exactly what a did
	CHECK(Files(b.Export()) == Files(fromA));
}


TEST(SettingsSyncMergeKeepsSyncStateAndNewAccounts)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	a.AddRemoteCalendar("c1", "g1", "primary").color = 0x112233;
	b.Import(a.Export());
	b.store.FindCalendar("c1")->ctag = "b-ctag";
	b.store.FindCalendar("c1")->syncToken = "b-token";
	// a CalDAV account added on b only
	Account caldav;
	caldav.id = "d1";
	caldav.type = AccountType::CalDAV;
	caldav.user = "tester";
	caldav.server = "https://dav.example.com";
	b.store.AddAccount(caldav);

	a.store.FindCalendar("c1")->color = 0x445566;
	b.Import(a.Export());
	Calendar* calendar = b.store.FindCalendar("c1");
	CHECK(calendar != nullptr && calendar->color == 0x445566);
	CHECK(calendar != nullptr && calendar->syncToken == "b-token");
	CHECK(calendar != nullptr && calendar->ctag == "b-ctag");
	// never synced: kept, and it goes out next
	CHECK(b.store.FindAccount("d1") != nullptr);
	std::string fromB = b.Export();
	a.Import(fromB);
	CHECK(a.store.FindAccount("d1") != nullptr);
}


TEST(SettingsSyncRemovalReachesOthers)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	a.AddGoogle("g2", "work@example.com");
	a.AddRemoteCalendar("c2", "g2", "team");
	b.Import(a.Export());
	CHECK(b.store.FindAccount("g2") != nullptr);
	b.Export();

	// removed on a
	a.secrets.Remove("account:g2");
	a.store.RemoveAccount("g2");
	b.Import(a.Export());
	CHECK(b.store.FindAccount("g2") == nullptr);
	CHECK(b.store.FindCalendar("c2") == nullptr);
	std::string ignored;
	CHECK(!b.secrets.Get("account:g2", ignored));
	CHECK(b.store.FindAccount("g1") != nullptr);
}


TEST(SettingsSyncLocalRemovalIsNotUndone)
{
	// Removed here, still in what another computer sent earlier: it stays
	// removed (and the removal goes out with the next export).
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	a.AddGoogle("g2", "work@example.com");
	std::string fromA = a.Export();
	b.Import(fromA);
	b.secrets.Remove("account:g2");
	b.store.RemoveAccount("g2");
	b.Import(fromA);
	CHECK(b.store.FindAccount("g2") == nullptr);
	a.Import(b.Export());
	CHECK(a.store.FindAccount("g2") == nullptr);
}


TEST(SettingsSyncSameAccountSignedInTwice)
{
	Computer a, b;
	a.AddGoogle("g-a", "me@example.com");
	a.AddRemoteCalendar("ca", "g-a", "primary");
	b.AddGoogle("g-b", "Me@Example.com");
	b.AddRemoteCalendar("cb", "g-b", "primary");
	b.store.FindCalendar("cb")->syncToken = "keep";
	b.Export();

	b.Import(a.Export());
	CHECK(b.store.FindAccount("g-b") == nullptr);
	CHECK(b.store.FindAccount("g-a") != nullptr);
	int calendars = 0;
	for (auto& item : b.store.Calendars())
		calendars += item->accountId == "g-a";
	CHECK_EQ(calendars, 1);
	Calendar* calendar = b.store.FindCalendar("ca");
	CHECK(calendar != nullptr && calendar->syncToken == "keep");
	std::string ignored;
	CHECK(b.secrets.Get("account:g-a", ignored));
	CHECK(!b.secrets.Get("account:g-b", ignored));
}


TEST(SettingsSyncLocalEventsNewerWins)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	a.AddLocalEvent("e1", "Old title", 100);
	b.Import(a.Export());

	// edited on b later, on a earlier: b's stays
	b.store.FindEvent("e1")->title = "Newer title";
	b.store.FindEvent("e1")->updated = 300;
	a.store.FindEvent("e1")->title = "Older title";
	a.store.FindEvent("e1")->updated = 200;
	b.Import(a.Export());
	CHECK_EQ(b.store.FindEvent("e1")->title, std::string("Newer title"));
	a.Import(b.Export());
	CHECK_EQ(a.store.FindEvent("e1")->title, std::string("Newer title"));

	// a deleted event goes on the others too
	a.store.DeleteEvent("e1");
	b.Import(a.Export());
	CHECK(b.store.FindEvent("e1") == nullptr);
}


TEST(SettingsSyncLocalEventsMatchByUid)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	Event& ours = a.AddLocalEvent("ea", "Party", 100);
	ours.uid = "party@example.com";
	b.Import(a.Export());
	b.Export();
	// the same invitation imported on another computer of its own
	Computer c;
	Event& theirs = c.AddLocalEvent("ec", "Party (from mail)", 50);
	theirs.uid = "party@example.com";
	c.Import(a.Export());
	CHECK(c.store.FindEvent("ec") == nullptr);
	Event* event = c.store.FindEvent("ea");
	CHECK(event != nullptr && event->title == "Party");
}


TEST(SettingsSyncLocalTasks)
{
	Computer a, b;
	Task parent;
	parent.id = "t1";
	parent.calendarId = a.LocalCalendar(true)->id;
	parent.title = "Move house";
	parent.updated = 10;
	a.store.AddTask(parent);
	Task child = parent;
	child.id = "t2";
	child.parentId = "t1";
	child.title = "Book a van";
	a.store.AddTask(child);
	std::string fromA = a.Export();
	CHECK(!Files(fromA).empty());
	b.Import(fromA);
	Task* task = b.store.FindTask("t2");
	CHECK(task != nullptr && task->parentId == "t1");
	CHECK(task != nullptr && task->calendarId == a.LocalCalendar(true)->id);
	CHECK(Files(b.Export()) == Files(fromA));
}


TEST(SettingsSyncCredentialsMerge)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	b.Import(a.Export());
	// b refreshed its access token: an import of the same sign-in keeps it
	Credentials credentials;
	Credentials::Load(b.secrets, "g1", credentials);
	credentials.accessToken = "b-access";
	credentials.expires = 1900000000;
	credentials.Save(b.secrets, "g1");
	int writes = b.secrets.writes;
	b.Import(a.Export());
	CHECK_EQ(b.secrets.writes, writes);
	Credentials::Load(b.secrets, "g1", credentials);
	CHECK_EQ(credentials.accessToken, std::string("b-access"));

	// signed in again on a: b takes the new refresh token
	Credentials::Load(a.secrets, "g1", credentials);
	credentials.refreshToken = "refresh-2";
	credentials.Save(a.secrets, "g1");
	b.Import(a.Export());
	Credentials::Load(b.secrets, "g1", credentials);
	CHECK_EQ(credentials.refreshToken, std::string("refresh-2"));
	CHECK(credentials.accessToken.empty());

	// a Todoist token that does not expire goes as it is
	Account todoist;
	todoist.id = "t1";
	todoist.type = AccountType::Todoist;
	a.store.AddAccount(todoist);
	Credentials token;
	token.accessToken = "todoist-token";
	token.Save(a.secrets, "t1");
	b.Import(a.Export());
	CHECK(Credentials::Load(b.secrets, "t1", token));
	CHECK_EQ(token.accessToken, std::string("todoist-token"));
}


TEST(SettingsSyncOlderSignInFromTheCloudIsNotTaken)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	std::string old = a.Export();
	b.Import(old);
	// b is signed in to again while the old settings wait in the cloud
	Credentials credentials;
	Credentials::Load(b.secrets, "g1", credentials);
	credentials.refreshToken = "refresh-new";
	credentials.Save(b.secrets, "g1");
	b.Import(old);
	Credentials::Load(b.secrets, "g1", credentials);
	CHECK_EQ(credentials.refreshToken, std::string("refresh-new"));
	// and the newer sign-in reaches a
	a.Import(b.Export());
	Credentials::Load(a.secrets, "g1", credentials);
	CHECK_EQ(credentials.refreshToken, std::string("refresh-new"));
	CHECK(Files(a.Export()) == Files(b.Export()));
}


TEST(SettingsSyncTodoistGrantStaysOnItsComputer)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	Account todoist;
	todoist.id = "t1";
	todoist.type = AccountType::Todoist;
	todoist.user = "me@example.com";
	a.store.AddAccount(todoist);
	Credentials grant;
	grant.accessToken = "a-access";
	grant.expires = 1900000000;
	grant.refreshToken = "a-refresh";
	grant.clientId = "a-client";
	grant.Save(a.secrets, "t1");
	std::string fromA = a.Export();
	CHECK(Files(fromA)["accounts.json"].find("a-refresh") == std::string::npos);
	b.Import(fromA);
	CHECK(b.store.FindAccount("t1") != nullptr);
	std::string ignored;
	CHECK(!b.secrets.Get("account:t1", ignored));

	// b signs in itself; a grant from an older airCal does not replace it
	grant.refreshToken = "b-refresh";
	grant.clientId = "b-client";
	grant.Save(b.secrets, "t1");
	std::string legacy = Files(fromA)["accounts.json"];
	std::string directory = TempDir();
	mkdir((directory + "/local").c_str(), 0700);
	for (auto& file : Files(fromA)) {
		std::string text = file.second;
		if (file.first == "accounts.json") {
			size_t at = text.rfind("\"enabled\"");	// t1 sorts last
			text.insert(at, "\"credentials\": {\"refresh\": \"a-refresh\", "
				"\"clientId\": \"a-client\", \"changed\": 9000000000000}, ");
		}
		FILE* out = fopen((directory + "/" + file.first).c_str(), "w");
		fputs(text.c_str(), out);
		fclose(out);
	}
	b.Import(directory);
	Credentials::Load(b.secrets, "t1", grant);
	CHECK_EQ(grant.refreshToken, std::string("b-refresh"));
}


TEST(SettingsSyncBrokenSignInTakesTheCloudsOnATie)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	b.Import(a.Export());
	// sign-ins stored by an older airCal: no time stamps
	for (MemorySecrets* secrets : {&a.secrets, &b.secrets}) {
		Credentials credentials;
		Credentials::Load(*secrets, "g1", credentials);
		credentials.refreshToken = secrets == &a.secrets ? "a" : "b";
		credentials.changed = 0;
		credentials.Save(*secrets, "g1", true);
	}
	b.Import(a.Export());
	Credentials credentials;
	Credentials::Load(b.secrets, "g1", credentials);
	CHECK_EQ(credentials.refreshToken, std::string("b"));
	b.store.FindAccount("g1")->lastError = "The sign-in has expired.";
	b.Import(a.Export());
	Credentials::Load(b.secrets, "g1", credentials);
	CHECK_EQ(credentials.refreshToken, std::string("a"));
}


TEST(SettingsSyncGoogleClient)
{
	Computer a, b;
	a.AddGoogle("g1", "me@example.com");
	FILE* file = fopen((a.root + "/airCal/google-client.json").c_str(), "w");
	fputs("{\"installed\": {\"client_secret\": \"s\", \"client_id\": \"id\"}}",
		file);
	fclose(file);
	b.Import(a.Export());
	std::string text = ReadAll(b.root + "/airCal/google-client.json");
	CHECK(text.find("\"client_id\": \"id\"") != std::string::npos);
}


TEST(SettingsSyncResultFile)
{
	std::string directory = TempDir();
	CHECK(SettingsSync::WriteResult(directory, ""));
	CHECK_EQ(ReadAll(directory + "/.result"), std::string("ok\n"));
	CHECK(SettingsSync::WriteResult(directory, "It broke\nbadly"));
	CHECK_EQ(ReadAll(directory + "/.result"), std::string("It broke badly\n"));
}
