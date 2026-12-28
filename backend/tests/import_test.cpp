#define NT_IMPORT_TEST
#include "../main.cpp"
#include <cassert>
#include <cstdio>

int main(int argc,char** argv) {
    assert(argc==2);
    const std::string path=argv[1];
    // The test runner creates a migrated temporary copy.
    Database db(path);
    const int64_t day=30000;
    auto fixture=[](int64_t p) {
        if(p==1) return std::string(R"({"entries":[{"rank":1,"steamid":123,"name":"A","score":100},{"rank":2,"steamid":124,"name":"B","score":50},{"rank":3,"steamid":125,"name":"","score":-1}],"total_entries":3})");
        return std::string(R"({"entries":[],"total_entries":0})");
    };
    auto players=loadDaily(fixture);
    assert(players.size()==2 && players[0].rating==1000 && players[1].rating==667);
    assert(db.alreadyImported(day-1));
    assert(!db.alreadyImported(day));
    assert(db.importDaily(day,players));
    assert(!db.importDaily(day,players));
    assert(db.alreadyImported(day));
    bool failed=false;
    try {
        auto bad=loadDaily([&](int64_t p){if(p==2)throw std::runtime_error("HTTP 500");return fixture(p);});
        db.importDaily(day+1,bad);
    } catch (const std::exception&) { failed=true; }
    assert(failed && !db.alreadyImported(day+1));
    failed=false;
    try { loadDaily([](int64_t){return R"({"entries":null})";}); }
    catch (const std::exception&) { failed=true; }
    assert(failed);
    // SQL trigger in fixture aborts second row, so first row and date must roll back.
    failed=false;
    try { db.importDaily(day+2,{{123,"A",1,1},{999,"fail",1,1}}); }
    catch (const std::exception&) { failed=true; }
    assert(failed && !db.alreadyImported(day+2));
    std::puts("Importer tests passed");
}
