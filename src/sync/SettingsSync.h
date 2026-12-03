// Settings sync: air/OS's cloud_storage_server keeps airCal's accounts and
// preferences the same on all of a user's computers. It starts airCal with
// --settings-sync-export DIR or --settings-sync-import DIR; this writes the
// settings as files below DIR, or merges the files another computer wrote.
//
// What goes out is the same on every computer that has the same settings
// (the server compares hashes): sorted, without sync state (sync tokens,
// ctags, etags, last-sync times, the events of remote calendars) and without
// expiring access tokens. The refresh tokens and passwords do go out: the
// server encrypts the files, and they are what spares the user signing in
// again.
//
// Layout below DIR:
//   accounts.json        the remote accounts with their credentials
//   calendars.json       calendars and task lists (colours, visibility, ...)
//   preferences.json     the preferences that are not about this screen
//   google-client.json   the Google OAuth client, when there is one
//   local/events.json    the events of the "On My Computer" calendars
//   local/tasks.json     the tasks of the "On My Computer" lists
// Each list carries the ids of what was removed ("removed"), so that a
// removal reaches the other computers and nothing new is ever taken away.
// Nothing is written when airCal holds nothing worth syncing yet (no
// accounts, no local events or tasks): the server then knows the computer
// is not set up.
#pragma once

#include "Provider.h"

#include <string>

namespace aircal {

class SettingsSync {
public:
	// dataDirectory is airCal's folder; the sync state (what was last
	// exported or imported) is kept there in settings-sync.json.
	// googleClientPath is the OAuth client file airCal reads.
	SettingsSync(Store& store, Secrets& secrets,
		const std::string& dataDirectory, const std::string& googleClientPath);

	// Writes the settings below directory. Returns "" when done, otherwise a
	// one-line message for the user.
	std::string Export(const std::string& directory);
	// Merges the settings below directory into the store and the key store.
	// The caller saves the store (and tells the windows) when *changed.
	std::string Import(const std::string& directory, bool* changed = nullptr);

	// directory/.result: "ok", or the message. Written last.
	static bool WriteResult(const std::string& directory,
		const std::string& error);

	static const char* StateFileName() { return "settings-sync.json"; }

private:
	Store& fStore;
	Secrets& fSecrets;
	std::string fStatePath;
	std::string fGoogleClientPath;
};

}	// namespace aircal
