#include <sqlite3.h>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

struct PlayerResult {
    int64_t id;
    std::string name;
    int64_t rating;
    int64_t kills;
};

class Database {
public:
    explicit Database(const std::string& path) {
        if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE, nullptr) != SQLITE_OK) {
            std::string error = db ? sqlite3_errmsg(db) : "cannot open database";
            if (db) sqlite3_close(db);
            throw std::runtime_error(error);
        }
        sqlite3_busy_timeout(db, 10000);
    }
    ~Database() { sqlite3_close(db); }
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool alreadyImported(int64_t day) {
        // The legacy cutoff is set by the reviewed one-time migration.
        Statement legacy(db, "SELECT value FROM import_metadata WHERE key='legacy_through'");
        if (!legacy.row()) throw std::runtime_error("Run the legacy migration before importing");
        if (day <= sqlite3_column_int64(legacy.stmt, 0)) return true;
        Statement imported(db, "SELECT 1 FROM imported_days WHERE day=?");
        imported.integer(1, day);
        return imported.row();
    }

    bool importDaily(int64_t day, const std::vector<PlayerResult>& players) {
        if (players.empty()) throw std::runtime_error("Refusing empty daily batch");
        exec("BEGIN IMMEDIATE");
        try {
            // Check again under the write lock; a concurrent importer may have finished.
            if (alreadyImported(day)) {
                exec("ROLLBACK");
                return false;
            }
            Statement upsert(db,
                "INSERT INTO players(id,name,score,killcount,entries) VALUES(?,?,?,?,1) "
                "ON CONFLICT(id) DO UPDATE SET name=excluded.name, "
                "score=players.score+excluded.score, killcount=players.killcount+excluded.killcount, "
                "entries=players.entries+1");
            for (const auto& p : players) {
                upsert.integer(1,p.id);
                upsert.text(2,p.name);
                upsert.integer(3,p.rating);
                upsert.integer(4,p.kills);
                upsert.done();
                upsert.reset();
            }
            Statement mark(db,"INSERT INTO imported_days(day) VALUES(?)");
            mark.integer(1,day);
            mark.done();
            exec("COMMIT");
            return true;
        } catch (...) {
            sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);
            throw;
        }
    }

private:
    sqlite3* db = nullptr;

    void exec(const char* sql) {
        if (sqlite3_exec(db,sql,nullptr,nullptr,nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db));
    }

    class Statement {
    public:
        sqlite3_stmt* stmt = nullptr;
        Statement(sqlite3* db, const char* sql) : db(db) {
            check(sqlite3_prepare_v2(db,sql,-1,&stmt,nullptr));
        }
        ~Statement() { sqlite3_finalize(stmt); }
        Statement(const Statement&) = delete;
        void integer(int index, int64_t value) { check(sqlite3_bind_int64(stmt,index,value)); }
        void text(int index, const std::string& value) {
            check(sqlite3_bind_text(stmt,index,value.c_str(),-1,SQLITE_TRANSIENT));
        }
        bool row() {
            int rc=sqlite3_step(stmt);
            if (rc==SQLITE_ROW) return true;
            if (rc==SQLITE_DONE) return false;
            check(rc);
            return false;
        }
        void done() {
            if (sqlite3_step(stmt)!=SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
        }
        void reset() { check(sqlite3_reset(stmt)); check(sqlite3_clear_bindings(stmt)); }
    private:
        sqlite3* db;
        void check(int rc) {
            if (rc!=SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
        }
    };
};
