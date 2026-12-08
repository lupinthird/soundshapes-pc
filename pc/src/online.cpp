#include "online.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <iterator>
#include <system_error>

namespace online {
namespace {

// Small reader for the flat config object; nested values are skipped.
struct ConfigReader {
    std::string_view text;
    size_t pos = 0;

    void space() {
        while (pos < text.size() && std::isspace((unsigned char)text[pos])) ++pos;
    }
    bool take(char c) {
        space();
        if (pos < text.size() && text[pos] == c) { ++pos; return true; }
        return false;
    }
    bool string(std::string& out) {
        out.clear();
        if (!take('"')) return false;
        while (pos < text.size()) {
            char c = text[pos++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (pos >= text.size()) return false;
            c = text[pos++];
            switch (c) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                if (pos + 4 > text.size()) return false;
                const unsigned code = std::stoul(std::string(text.substr(pos, 4)), nullptr, 16);
                pos += 4;
                if (code < 0x80) out += (char)code;
                else if (code < 0x800) { out += (char)(0xc0 | code >> 6); out += (char)(0x80 | (code & 0x3f)); }
                else { out += (char)(0xe0 | code >> 12); out += (char)(0x80 | ((code >> 6) & 0x3f)); out += (char)(0x80 | (code & 0x3f)); }
                break;
            }
            default: out += c; break;
            }
        }
        return false;
    }
    // Scalars are returned as their source text so 64-bit account numbers stay exact.
    bool value(std::string& out, bool& scalar) {
        space();
        scalar = true;
        if (pos >= text.size()) return false;
        const char c = text[pos];
        if (c == '"') return string(out);
        if (c == '{' || c == '[') {
            scalar = false;
            int depth = 0;
            bool inString = false;
            for (; pos < text.size(); ++pos) {
                const char d = text[pos];
                if (inString) {
                    if (d == '\\') ++pos;
                    else if (d == '"') inString = false;
                } else if (d == '"') inString = true;
                else if (d == '{' || d == '[') ++depth;
                else if ((d == '}' || d == ']') && --depth == 0) { ++pos; return true; }
            }
            return false;
        }
        const size_t start = pos;
        while (pos < text.size() && !std::strchr(",}] \t\r\n", text[pos])) ++pos;
        out = std::string(text.substr(start, pos - start));
        if (out == "null") out.clear();
        return !out.empty() || text.substr(start, 4) == "null";
    }
};

const char* kRetailBoundaries[] = {
    "----BouNdaRy", "--fOsBKwDjKn", "--krj6RoYg8n", "--BqiXa1etbG",
    "--vghjJJFy5S", "--HUoWHHxpJN", "--IkzsNBtjJy", "--zzzzzzzzzz",
};

std::once_flag g_curlInit;

size_t appendBody(char* data, size_t size, size_t count, void* user) {
    static_cast<std::string*>(user)->append(data, size * count);
    return size * count;
}

void put16(std::string& out, unsigned value) {
    out += (char)(value >> 8 & 0xff);
    out += (char)(value & 0xff);
}
void put32(std::string& out, std::uint32_t value) {
    put16(out, value >> 16);
    put16(out, value & 0xffff);
}
void put64(std::string& out, std::uint64_t value) {
    put32(out, (std::uint32_t)(value >> 32));
    put32(out, (std::uint32_t)value);
}
void putItem(std::string& out, unsigned type, const std::string& bytes) {
    put16(out, type);
    put16(out, (unsigned)bytes.size());
    out += bytes;
}
std::string padded(std::string text, size_t size) {
    text.resize(size, '\0');
    return text;
}

}  // namespace

bool loadConfig(const std::filesystem::path& path, Config& config, std::string& error) {
    config.path = path;
    std::ifstream file(path, std::ios::binary);
    if (!file) return true;
    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();
    ConfigReader reader{text};
    if (!reader.take('{')) {
        error = "expected a JSON object";
        return false;
    }
    if (!reader.take('}')) {
        do {
            std::string key, value;
            bool scalar = false;
            if (!reader.string(key) || !reader.take(':') || !reader.value(value, scalar)) {
                error = "malformed JSON near byte " + std::to_string(reader.pos);
                return false;
            }
            if (!scalar) continue;
            if (key == "serverUrl") config.serverUrl = value;
            else if (key == "accountId") config.accountId = value;
            else if (key == "onlineId") config.onlineId = value;
            else if (key == "email") config.email = value;
            else if (key == "password") config.password = value;
            else if (key == "region" && !value.empty()) config.region = value;
            else if (key == "language" && !value.empty()) config.language = value;
            else if (key == "imageBaseUrl" && !value.empty()) config.imageBaseUrl = value;
        } while (reader.take(','));
        if (!reader.take('}')) {
            error = "malformed JSON near byte " + std::to_string(reader.pos);
            return false;
        }
    }
    while (!config.serverUrl.empty() && config.serverUrl.back() == '/') config.serverUrl.pop_back();
    // The retail base included /otg; accept either form.
    if (config.serverUrl.size() >= 4 && config.serverUrl.compare(config.serverUrl.size() - 4, 4, "/otg") == 0)
        config.serverUrl.resize(config.serverUrl.size() - 4);
    while (!config.imageBaseUrl.empty() && config.imageBaseUrl.back() == '/') config.imageBaseUrl.pop_back();
    if (!config.accountId.empty() &&
        !std::all_of(config.accountId.begin(), config.accountId.end(), [](unsigned char c) { return std::isdigit(c); })) {
        error = "accountId must be a decimal account number";
        return false;
    }
    config.loaded = true;
    return true;
}

bool saveConfig(const Config& config, std::string& error) {
    const std::pair<const char*, const std::string*> fields[] = {
        {"serverUrl", &config.serverUrl}, {"accountId", &config.accountId}, {"onlineId", &config.onlineId},
        {"email", &config.email}, {"password", &config.password}, {"region", &config.region},
        {"language", &config.language}, {"imageBaseUrl", &config.imageBaseUrl},
    };
    std::string text = "{\n";
    for (size_t i = 0; i < std::size(fields); ++i)
        text += "    " + jsonString(fields[i].first) + ": " + jsonString(*fields[i].second) +
                (i + 1 < std::size(fields) ? ",\n" : "\n");
    text += "}\n";
    const auto temp = config.path.string() + ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file || !(file << text) || !file.flush()) {
            error = "cannot write " + temp;
            return false;
        }
    }
    std::error_code ec;
    const auto existing = std::filesystem::status(config.path, ec);
    if (!ec && std::filesystem::exists(existing))
        std::filesystem::permissions(temp, existing.permissions(), ec);
    else
        std::filesystem::permissions(temp, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
    ec.clear();
    std::filesystem::rename(temp, config.path, ec);
    if (ec) {
        error = "cannot replace " + config.path.string() + ": " + ec.message();
        return false;
    }
    return true;
}

std::string urlEncode(std::string_view text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '*') out += (char)c;
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

int ps3LanguageId(const std::string& language) {
    static const std::pair<const char*, int> ids[] = {
        {"ja", 0}, {"en", 1}, {"en-us", 1}, {"fr", 2}, {"es", 3}, {"de", 4}, {"it", 5}, {"nl", 6},
        {"pt", 7}, {"pt-pt", 7}, {"ru", 8}, {"ko", 9}, {"zh-tw", 10}, {"zh-hant", 10}, {"zh-cn", 11},
        {"zh", 11}, {"zh-hans", 11}, {"fi", 12}, {"sv", 13}, {"da", 14}, {"no", 15}, {"nb", 15},
        {"pl", 16}, {"pt-br", 17}, {"en-gb", 18},
    };
    std::string key;
    for (char c : language) key += c == '_' ? '-' : (char)std::tolower((unsigned char)c);
    for (const auto& [code, id] : ids)
        if (key == code) return id;
    return 1;
}

std::string sha1Hex(std::string_view data) {
    std::uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::string message(data);
    const std::uint64_t bits = (std::uint64_t)data.size() * 8;
    message += (char)0x80;
    while (message.size() % 64 != 56) message += '\0';
    put64(message, bits);
    auto rotl = [](std::uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    for (size_t chunk = 0; chunk < message.size(); chunk += 64) {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const auto* p = reinterpret_cast<const unsigned char*>(message.data() + chunk + i * 4);
            w[i] = (std::uint32_t)p[0] << 24 | (std::uint32_t)p[1] << 16 | (std::uint32_t)p[2] << 8 | p[3];
        }
        for (int i = 16; i < 80; ++i) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            const std::uint32_t t = rotl(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotl(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    char out[41];
    for (int i = 0; i < 5; ++i) std::snprintf(out + i * 8, 9, "%08x", h[i]);
    return std::string(out, 40);
}

std::string jsonString(std::string_view text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += (char)c; }
        else if (c < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof(escaped), "\\u%04x", c);
            out += escaped;
        } else out += (char)c;
    }
    return out + "\"";
}

bool buildMultipart(const std::vector<FormPart>& parts, std::string& body, std::string& contentType) {
    for (const char* boundary : kRetailBoundaries) {
        const bool clash = std::any_of(parts.begin(), parts.end(), [&](const FormPart& part) {
            return part.value.find(boundary) != std::string::npos;
        });
        if (clash) continue;
        body.clear();
        for (const auto& part : parts) {
            body += "--" + std::string(boundary) + "\r\nContent-Disposition: form-data; name=\"" + part.name + "\"";
            if (!part.mime.empty()) body += "; filename=\"" + part.name + "\"\r\nContent-Type: " + part.mime;
            body += "\r\n\r\n" + part.value + "\r\n";
        }
        body += "--" + std::string(boundary) + "--\r\n";
        contentType = "multipart/form-data; boundary=" + std::string(boundary);
        return true;
    }
    return false;
}

std::string buildTicket(std::uint64_t accountId, const std::string& onlineId, const std::string& country) {
    static std::mt19937_64 random(std::random_device{}());
    std::string serial;
    for (int i = 0; i < 20; ++i) serial += (char)('0' + random() % 10);
    const std::uint64_t now = (std::uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::string issued, expiry, user, issuer;
    put64(issued, now);
    put64(expiry, now + 10 * 60 * 1000);
    put64(user, accountId);
    put32(issuer, 0x100);

    std::string body;
    putItem(body, 8, serial);
    putItem(body, 1, issuer);
    putItem(body, 7, issued);
    putItem(body, 7, expiry);
    putItem(body, 2, user);
    putItem(body, 4, padded(onlineId.substr(0, 16), 32));
    putItem(body, 8, padded(country.substr(0, 2), 4));
    putItem(body, 4, padded("un", 4));
    putItem(body, 8, padded("UP9000-NPUA80543_00", 24));
    // Status (UInt32 0) followed by two empty items, as PSN 2.1 tickets end their body.
    body += std::string("\x00\x01\x00\x04\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 16);

    std::string footer;
    putItem(footer, 8, std::string("\0\0\0\0", 4));
    putItem(footer, 8, std::string(56, '\0'));

    std::string sections;
    sections += (char)0x30; sections += (char)0x00; put16(sections, (unsigned)body.size()); sections += body;
    sections += (char)0x30; sections += (char)0x02; put16(sections, (unsigned)footer.size()); sections += footer;

    std::string ticket;
    ticket += (char)0x21;
    ticket += (char)0x01;
    ticket += std::string(4, '\0');
    put16(ticket, (unsigned)sections.size());
    return ticket + sections;
}

Client::Client() {
    std::call_once(g_curlInit, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    // The PS3 used a handful of concurrent libhttp connections.
    for (int i = 0; i < 4; ++i) m_workers.emplace_back([this] { worker(); });
}

Client::~Client() {
    {
        std::lock_guard lock(m_mutex);
        m_stopping = true;
    }
    m_wake.notify_all();
    for (auto& worker : m_workers) worker.join();
}

int Client::submit(Request request) {
    std::lock_guard lock(m_mutex);
    if (m_stopping) return 0;
    const int id = m_nextId++;
    m_pending[id] = Pending{std::move(request)};
    m_queue.push_back(id);
    m_wake.notify_one();
    return id;
}

bool Client::poll(Response& response) {
    std::lock_guard lock(m_mutex);
    if (m_done.empty()) return false;
    response = std::move(m_done.front());
    m_done.pop_front();
    return true;
}

void Client::purge(int bucket) {
    std::lock_guard lock(m_mutex);
    for (auto& [id, pending] : m_pending)
        if (pending.request.bucket == bucket) pending.purged = true;
}

void Client::purgeSession() {
    std::lock_guard lock(m_mutex);
    for (auto& [id, pending] : m_pending)
        if (pending.request.sendSession) pending.purged = true;
}

void Client::setSession(std::string session) {
    std::lock_guard lock(m_mutex);
    m_session = std::move(session);
}

std::string Client::session() const {
    std::lock_guard lock(m_mutex);
    return m_session;
}

size_t Client::pendingSessionRequests() const {
    std::lock_guard lock(m_mutex);
    return std::count_if(m_pending.begin(), m_pending.end(),
                         [](const auto& entry) { return entry.second.request.sendSession; });
}

void Client::worker() {
    CURL* curl = curl_easy_init();
    for (;;) {
        int id = 0;
        Request request;
        std::string session;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [&] { return m_stopping || !m_queue.empty(); });
            if (m_stopping) break;
            id = m_queue.front();
            m_queue.pop_front();
            auto& pending = m_pending[id];
            if (pending.purged) {
                Response response;
                response.id = id;
                response.purged = true;
                m_pending.erase(id);
                m_done.push_back(std::move(response));
                continue;
            }
            request = pending.request;
            session = m_session;
        }

        Response response;
        response.id = id;
        curl_easy_reset(curl);
        curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Accept-Encoding: identity");
        headers = curl_slist_append(headers, "Expect:");
        if (!request.contentType.empty())
            headers = curl_slist_append(headers, ("Content-Type: " + request.contentType).c_str());
        if (request.sendSession && !session.empty())
            headers = curl_slist_append(headers, ("X-OTG-Identity-SessionId: " + session).c_str());
        for (const auto& header : request.headers) headers = curl_slist_append(headers, header.c_str());
        curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "PS3Application libhttp/4.9.1-000 (CellOS)");
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, appendBody);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
        if (request.post) {
            curl_easy_setopt(curl, CURLOPT_POST, 1L);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.data());
            curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)request.body.size());
        }
        const CURLcode result = curl_easy_perform(curl);
        curl_slist_free_all(headers);
        if (result == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status);
        else response.transportError = (int)result;

        std::lock_guard lock(m_mutex);
        auto found = m_pending.find(id);
        response.purged = found != m_pending.end() && found->second.purged;
        m_pending.erase(id);
        m_done.push_back(std::move(response));
    }
    curl_easy_cleanup(curl);
}

}  // namespace online
