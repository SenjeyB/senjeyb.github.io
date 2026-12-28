#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <ctime>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <set>
#include "database.cpp"

using json = nlohmann::json;

static size_t writeCallback(char* contents, size_t size, size_t nmemb, void* userp) {
    try {
        static_cast<std::string*>(userp)->append(contents, size * nmemb);
        return size * nmemb;
    } catch (...) { return 0; }
}

static std::string fetchPage(int64_t day, int64_t page) {
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> curl(curl_easy_init(),curl_easy_cleanup);
    if (!curl) throw std::runtime_error("Cannot initialize CURL");
    std::string buffer, post = "d=" + std::to_string(day) + "&p=" + std::to_string(page);
    curl_easy_setopt(curl.get(),CURLOPT_URL,"https://thronebutt.com/api/v0/get/daily");
    curl_easy_setopt(curl.get(),CURLOPT_POST,1L);
    curl_easy_setopt(curl.get(),CURLOPT_POSTFIELDS,post.c_str());
    curl_easy_setopt(curl.get(),CURLOPT_WRITEFUNCTION,writeCallback);
    curl_easy_setopt(curl.get(),CURLOPT_WRITEDATA,&buffer);
    curl_easy_setopt(curl.get(),CURLOPT_CONNECTTIMEOUT,15L);
    curl_easy_setopt(curl.get(),CURLOPT_TIMEOUT,60L);
    const auto rc=curl_easy_perform(curl.get());
    long status=0;
    curl_easy_getinfo(curl.get(),CURLINFO_RESPONSE_CODE,&status);
    if (rc!=CURLE_OK || status!=200)
        throw std::runtime_error("Fetch failed on page "+std::to_string(page)+
            " (HTTP "+std::to_string(status)+", "+curl_easy_strerror(rc)+")");
    return buffer;
}

// Fetch once, validate *all* pages before starting any SQLite write.
// Keep placeholder entries in the denominator to preserve the original ranking formula.
static std::vector<PlayerResult> loadDaily(const std::function<std::string(int64_t)>& fetch) {
    struct Entry { int64_t rank, id, kills; std::string name; };
    std::vector<Entry> all;
    std::set<std::string> seenPages;
    int64_t previousRank=0;
    bool terminal=false, shortPage=false;
    for (int64_t p=1;p<=10000;++p) {
        auto body=json::parse(fetch(p));
        const auto& entries=body.at("entries");
        if (!entries.is_array()) throw std::runtime_error("Invalid entries array");
        if (body.contains("total_entries") &&
            (!body.at("total_entries").is_number_integer() ||
             body.at("total_entries").get<int64_t>()!=static_cast<int64_t>(entries.size())))
            throw std::runtime_error("Page entry count mismatch");
        if (entries.empty()) { terminal=true; break; }
        if (shortPage || entries.size()>50 || !seenPages.insert(entries.dump()).second)
            throw std::runtime_error("Unexpected pagination sequence");
        shortPage=entries.size()<50;
        for (const auto& e:entries) {
            if (!e.at("rank").is_number_integer() || !e.at("steamid").is_number_integer() ||
                !e.at("score").is_number_integer())
                throw std::runtime_error("Invalid numeric entry");
            Entry entry{e.at("rank").get<int64_t>(),e.at("steamid").get<int64_t>(),
                        e.at("score").get<int64_t>(),e.at("name").get<std::string>()};
            if (entry.rank<1 || entry.rank<previousRank || entry.id<0 || entry.kills<-1)
                throw std::runtime_error("Invalid rank, ID or score");
            previousRank=entry.rank;
            all.push_back(std::move(entry));
        }
    }
    if (!terminal || all.empty()) throw std::runtime_error("Daily data incomplete or empty");
    const int64_t count=static_cast<int64_t>(all.size());
    std::vector<PlayerResult> players;
    for (const auto& e:all) {
        if (e.rank>count) throw std::runtime_error("Missing daily entries");
        if (!e.name.empty() && e.kills!=-1)
            players.push_back({e.id,e.name,((count+1-e.rank)*1000+count-1)/count,e.kills});
    }
    if (players.empty()) throw std::runtime_error("No valid daily results");
    return players;
}

#ifndef NT_IMPORT_TEST
int main(int argc,char** argv) {
    try {
        const int64_t day=static_cast<int64_t>(std::time(nullptr))/86400-1;
        Database db(argc>1 ? argv[1] : "players.db");
        if (db.alreadyImported(day)) {
            std::cout << "Day " << day << " already imported; nothing changed\n";
            return 0;
        }
        if (curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK)
            throw std::runtime_error("Cannot initialize libcurl");
        struct Cleanup { ~Cleanup() { curl_global_cleanup(); } } cleanup;
        const auto players=loadDaily([day](int64_t page){return fetchPage(day,page);});
        if (db.importDaily(day,players))
            std::cout<<"Imported day "<<day<<": "<<players.size()<<" results\n";
        else std::cout<<"Day "<<day<<" already imported; nothing changed\n";
    } catch (const std::exception& e) {
        std::cerr<<"Import failed: "<<e.what()<<"\n";
        return 1;
    }
    return 0;
}
#endif
