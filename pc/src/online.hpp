// Replacement-server client for the retail Watermelon online service.
//
// The PS3 ELF talks to a hard-coded https://soundshapes.psvita.online.scea.com.
// This module reads a user-editable JSON config naming a compatible server and
// the account to identify as, and runs HTTP requests on worker threads. It has
// no GameMonkey dependency; gm_run.cpp maps the retail natives onto it.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace online {

struct Config {
    std::filesystem::path path;
    bool loaded = false;
    // Server root, where /otg and /identity live (e.g. https://sound.ture.fish).
    std::string serverUrl;
    // PSN/RPCN-style account number sent in the login ticket.
    std::string accountId;
    // Online ID (player name) carried with the account number.
    std::string onlineId;
    // Optional account credentials for servers that log desktop clients in by
    // email and password instead of a ticket.
    std::string email;
    std::string password;
    std::string region = "SCEA";
    std::string language = "en";
    // Retail resolves relative community image keys against Amazon S3.
    std::string imageBaseUrl = "https://s3.amazonaws.com";

    bool enabled() const { return !serverUrl.empty(); }
    bool hasCredentials() const { return !email.empty() && !password.empty(); }
};

// Loads `path`. A missing file leaves the config disabled without an error.
bool loadConfig(const std::filesystem::path& path, Config& config, std::string& error);
// Writes every field back to `config.path` (used by the PC settings screen).
bool saveConfig(const Config& config, std::string& error);

// Retail cellHttpUtilEscapeUri: unreserved A-Z a-z 0-9 - _ . * stay literal.
std::string urlEncode(std::string_view text);
// The PS3 system-language number (CELL_SYSUTIL_LANG_*) for a language code such as "en".
int ps3LanguageId(const std::string& language);
std::string sha1Hex(std::string_view data);
std::string jsonString(std::string_view text);

struct FormPart {
    std::string name;
    std::string value;
    std::string mime;  // non-empty: sent as a file part
};
// Uses the first retail boundary that does not occur in any part.
bool buildMultipart(const std::vector<FormPart>& parts, std::string& body, std::string& contentType);

// An unsigned NP ticket (format 2.1, PS3 Sound Shapes service) carrying the
// account number and Online ID, as /identity/login/token/psn expects.
std::string buildTicket(std::uint64_t accountId, const std::string& onlineId, const std::string& country);

struct Request {
    std::string url;
    bool post = false;
    std::string body;
    std::string contentType;
    std::vector<std::string> headers;
    bool sendSession = false;
    int bucket = 0;
};

struct Response {
    int id = 0;
    long status = 0;          // HTTP status; 0 when no response arrived
    int transportError = 0;   // libcurl error code, 0 when a response arrived
    bool purged = false;
    std::string body;
};

class Client {
public:
    Client();
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // Returns the request id (> 0), or 0 if the client is not running.
    int submit(Request request);
    // Retrieves one finished request, in completion order.
    bool poll(Response& response);
    // Marks pending requests in `bucket` as purged; they still complete.
    void purge(int bucket);
    // Purges every session request, e.g. when the session changes.
    void purgeSession();
    void setSession(std::string session);
    std::string session() const;
    size_t pendingSessionRequests() const;

private:
    struct Pending {
        Request request;
        bool purged = false;
    };
    void worker();

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<int> m_queue;
    std::unordered_map<int, Pending> m_pending;
    std::deque<Response> m_done;
    std::vector<std::thread> m_workers;
    std::string m_session;
    int m_nextId = 1;
    bool m_stopping = false;
};

}  // namespace online
