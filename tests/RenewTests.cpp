#include "Test.h"
#include "core/Store.h"
#include "sync/OAuth.h"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <functional>
#include <map>
#include <set>

using namespace aircal;
using nlohmann::json;

namespace {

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
		return true;
	}
	void Remove(const std::string& key) override { entries.erase(key); }

	std::map<std::string, std::string> entries;
};


// A token endpoint that rotates refresh tokens, like Todoist's.
class RotatingTokens : public Http {
public:
	HttpResponse Perform(const HttpRequest& request,
		const std::atomic<bool>* cancelled) override
	{
		requests++;
		if (onRequest)
			onRequest();
		HttpResponse response;
		if (cancelled != nullptr && *cancelled) {
			response.error = "cancelled";
			return response;
		}
		std::map<std::string, std::string> form = ParseQuery(request.body);
		if (valid.count(form["refresh_token"]) == 0) {
			response.status = 400;
			response.body = "{\"error\": \"invalid_grant\"}";
			return response;
		}
		valid.erase(form["refresh_token"]);
		std::string next = "r" + std::to_string(++serial);
		valid.insert(next);
		response.status = 200;
		response.body = json{{"access_token", "a" + std::to_string(serial)},
			{"refresh_token", next}, {"expires_in", 3600}}.dump();
		return response;
	}

	std::set<std::string> valid{"r0"};
	int serial = 0;
	int requests = 0;
	std::function<void()> onRequest;
};


struct Rig {
	Store store{"/nonexistent-aircal-test"};
	RotatingTokens http;
	MemorySecrets secrets;
	std::atomic<bool> cancelled{false};
	SyncContext context{store, http, secrets, cancelled};

	Credentials Stored()
	{
		Credentials credentials;
		Credentials::Load(secrets, "t1", credentials);
		return credentials;
	}
};


Credentials
Expired(const std::string& refresh)
{
	Credentials credentials;
	credentials.accessToken = "old";
	credentials.expires = Now() - 10;
	credentials.refreshToken = refresh;
	credentials.clientId = "client";
	return credentials;
}

}	// namespace


TEST(RenewStoresTheRotatedToken)
{
	Rig rig;
	Credentials credentials = Expired("r0");
	credentials.Save(rig.secrets, "t1");
	int64_t first = rig.Stored().changed;
	RenewSignIn(rig.context, "t1", "https://token", credentials, false);
	CHECK_EQ(rig.Stored().refreshToken, std::string("r1"));
	CHECK_EQ(rig.Stored().accessToken, std::string("a1"));
	CHECK(rig.Stored().changed > first);
	// not due: nothing sent
	RenewSignIn(rig.context, "t1", "https://token", credentials, false);
	CHECK_EQ(rig.http.requests, 1);
}


TEST(RenewSurvivesACancelSentWithIt)
{
	Rig rig;
	Credentials credentials = Expired("r0");
	credentials.Save(rig.secrets, "t1");
	// airCal quits while the renewal is on its way: the answer is kept
	rig.http.onRequest = [&] { rig.cancelled = true; };
	RenewSignIn(rig.context, "t1", "https://token", credentials, false);
	CHECK_EQ(rig.Stored().refreshToken, std::string("r1"));
}


TEST(RenewTakesANewerStoredSignIn)
{
	Rig rig;
	Credentials credentials = Expired("r0");
	credentials.Save(rig.secrets, "t1");
	// signed in again (or settings sync) after this sync loaded r-stale
	Credentials stale = Expired("r-stale");
	RenewSignIn(rig.context, "t1", "https://token", stale, false);
	CHECK_EQ(stale.refreshToken, std::string("r1"));
	CHECK_EQ(rig.Stored().refreshToken, std::string("r1"));
}


TEST(RenewDoesNotOverwriteASignInMadeMeanwhile)
{
	Rig rig;
	Credentials credentials = Expired("r0");
	credentials.Save(rig.secrets, "t1");
	rig.http.valid.insert("fresh");
	rig.http.onRequest = [&] {
		Credentials fresh = Expired("fresh");
		fresh.Save(rig.secrets, "t1");
		rig.http.onRequest = nullptr;
	};
	RenewSignIn(rig.context, "t1", "https://token", credentials, false);
	CHECK_EQ(rig.Stored().refreshToken, std::string("fresh"));
	CHECK_EQ(credentials.refreshToken, std::string("fresh"));
}


TEST(RenewRefusedAsksForSignIn)
{
	Rig rig;
	Credentials credentials = Expired("gone");
	credentials.Save(rig.secrets, "t1");
	bool authentication = false;
	try {
		RenewSignIn(rig.context, "t1", "https://token", credentials, false);
	} catch (const SyncError& error) {
		authentication = error.authentication;
	}
	CHECK(authentication);
}
