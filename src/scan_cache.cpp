#include "scan_cache.h"

#include <windows.h>

#include <sqlite3.h>

#include <ctime>
#include <string>

namespace fs = std::filesystem;

namespace {

std::string toUtf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, value.c_str(),
                                        static_cast<int>(value.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}

std::wstring fromUtf8(const std::string& value) {
    if (value.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, value.data(),
                                        static_cast<int>(value.size()),
                                        nullptr, 0);
    if (size <= 0) return {};
    std::wstring result(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        result.data(), size);
    return result;
}

bool exec(sqlite3* db, const std::string& sql, std::string& error) {
    char* message = nullptr;
    const int result = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &message);
    if (result != SQLITE_OK) {
        error = message != nullptr ? message : sqlite3_errmsg(db);
        sqlite3_free(message);
        return false;
    }
    return true;
}

} // namespace

bool loadDiskCache(const std::filesystem::path& dbPath,
                   std::vector<AppEntry>& apps,
                   std::time_t& scanTime) {
    std::error_code error;
    if (!fs::exists(dbPath, error)) return false;
    apps.clear();

    sqlite3* db = nullptr;
    if (sqlite3_open_v2(toUtf8(dbPath).c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        if (db != nullptr) sqlite3_close(db);
        return false;
    }

    bool ok = false;
    sqlite3_stmt* statement = nullptr;

    auto finish = [&]() {
        if (statement != nullptr) {
            sqlite3_finalize(statement);
            statement = nullptr;
        }
        sqlite3_close(db);
    };

    if (sqlite3_prepare_v2(db, "SELECT value FROM meta WHERE key = 'schema'", -1, &statement, nullptr) == SQLITE_OK) {
        if (sqlite3_step(statement) == SQLITE_ROW) {
            const auto* value = sqlite3_column_text(statement, 0);
            std::wstring schema;
            if (value != nullptr) schema = fromUtf8(reinterpret_cast<const char*>(value));
            if (schema == L"1") {
                sqlite3_finalize(statement);
                statement = nullptr;
                if (sqlite3_prepare_v2(db, "SELECT value FROM meta WHERE key = 'scan_time'", -1, &statement, nullptr) == SQLITE_OK) {
                    if (sqlite3_step(statement) == SQLITE_ROW) {
                        const auto value = sqlite3_column_int64(statement, 0);
                        scanTime = static_cast<std::time_t>(value);
                        const auto now = std::time(nullptr);
                        if (scanTime > 0 && scanTime <= now &&
                            now - scanTime <= static_cast<long long>(kDiskCacheTTLSeconds)) {
                            sqlite3_finalize(statement);
                            statement = nullptr;
                            if (sqlite3_prepare_v2(
                                    db,
                                    "SELECT id, name, path, kind, grp, size, mtime_utc FROM apps ORDER BY rowid",
                                    -1, &statement, nullptr) == SQLITE_OK) {
                                bool loaded = true;
                                int rc = SQLITE_OK;
                                while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
                                    const auto* id = sqlite3_column_text(statement, 0);
                                    const auto* name = sqlite3_column_text(statement, 1);
                                    const auto* path = sqlite3_column_text(statement, 2);
                                    const auto* kind = sqlite3_column_text(statement, 3);
                                    const auto* group = sqlite3_column_text(statement, 4);
                                    const sqlite3_int64 size = sqlite3_column_int64(statement, 5);
                                    const sqlite3_int64 mtime = sqlite3_column_int64(statement, 6);
                                    if (id == nullptr || name == nullptr || path == nullptr) {
                                        loaded = false;
                                        break;
                                    }
                                    AppEntry app;
                                    app.id = fromUtf8(reinterpret_cast<const char*>(id));
                                    app.name = fromUtf8(reinterpret_cast<const char*>(name));
                                    app.path = fromUtf8(reinterpret_cast<const char*>(path));
                                    app.target = app.path;
                                    app.kind = fromUtf8(reinterpret_cast<const char*>(kind));
                                    app.group = fromUtf8(reinterpret_cast<const char*>(group));
                                    app.size = static_cast<unsigned long long>(size);
                                    app.mtime_utc = static_cast<unsigned long long>(mtime);
                                    if (!app.name.empty() && !app.path.empty()) {
                                        apps.push_back(std::move(app));
                                    }
                                }
                                if (rc != SQLITE_DONE) loaded = false;
                                if (loaded) ok = true;
                            }
                        }
                    }
                }
            }
        }
        sqlite3_finalize(statement);
        statement = nullptr;
    }

    finish();
    return ok;
}

bool saveDiskCache(const std::filesystem::path& dbPath,
                   const std::vector<AppEntry>& apps) {
    std::error_code error;
    if (!dbPath.parent_path().empty()) {
        fs::create_directories(dbPath.parent_path(), error);
    }

    // Delta update in place: one transaction upserts only the rows in the
    // current scan and removes stale ones. Unchanged rows keep their pages,
    // and a failure rolls back to the previous good cache.
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(toUtf8(dbPath).c_str(), &db,
                       SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        if (db != nullptr) sqlite3_close(db);
        return false;
    }
    sqlite3_busy_timeout(db, 3000);

    bool ok = false;
    std::string errorText;

    auto run = [&](const std::string& sql) {
        return exec(db, sql, errorText);
    };

    if (run("BEGIN IMMEDIATE")) {
        if (run("CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL); "
                "CREATE TABLE IF NOT EXISTS apps (id TEXT PRIMARY KEY, name TEXT NOT NULL, "
                "path TEXT NOT NULL UNIQUE, kind TEXT NOT NULL, grp TEXT NOT NULL, "
                "size INTEGER NOT NULL DEFAULT 0, mtime_utc INTEGER NOT NULL DEFAULT 0); "
                "CREATE TEMP TABLE current_ids (id TEXT PRIMARY KEY);")) {
            const std::string meta =
                "INSERT OR REPLACE INTO meta(key, value) VALUES('schema', '1'); "
                "INSERT OR REPLACE INTO meta(key, value) VALUES('scan_time', " +
                std::to_string(static_cast<long long>(std::time(nullptr))) + ");";
            if (run(meta)) {
                sqlite3_stmt* statement = nullptr;
                const char* insert =
                    "INSERT OR REPLACE INTO apps(id, name, path, kind, grp, size, mtime_utc) "
                    "VALUES(?, ?, ?, ?, ?, ?, ?)";
                if (sqlite3_prepare_v2(db, insert, -1, &statement, nullptr) == SQLITE_OK) {
                    bool inserted = true;
                    for (const auto& app : apps) {
                        if (app.path.empty()) continue;
                        sqlite3_bind_text(statement, 1, toUtf8(app.id).c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(statement, 2, toUtf8(app.name).c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(statement, 3, toUtf8(app.path).c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(statement, 4, toUtf8(app.kind).c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(statement, 5, toUtf8(app.group).c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_int64(statement, 6, static_cast<sqlite3_int64>(app.size));
                        sqlite3_bind_int64(statement, 7, static_cast<sqlite3_int64>(app.mtime_utc));
                        if (sqlite3_step(statement) != SQLITE_DONE) {
                            inserted = false;
                            break;
                        }
                        sqlite3_reset(statement);
                        sqlite3_clear_bindings(statement);
                    }
                    sqlite3_finalize(statement);
                    if (inserted) {
                        // Mark current ids, then drop rows that no longer exist.
                        sqlite3_stmt* idStatement = nullptr;
                        if (sqlite3_prepare_v2(db, "INSERT INTO current_ids(id) VALUES(?)",
                                               -1, &idStatement, nullptr) == SQLITE_OK) {
                            bool marked = true;
                            for (const auto& app : apps) {
                                if (app.path.empty()) continue;
                                sqlite3_bind_text(idStatement, 1, toUtf8(app.id).c_str(), -1, SQLITE_TRANSIENT);
                                if (sqlite3_step(idStatement) != SQLITE_DONE) {
                                    marked = false;
                                    break;
                                }
                                sqlite3_reset(idStatement);
                                sqlite3_clear_bindings(idStatement);
                            }
                            sqlite3_finalize(idStatement);
                            if (marked && run("DELETE FROM apps WHERE id NOT IN (SELECT id FROM current_ids); "
                                              "DROP TABLE current_ids;")) {
                                if (run("COMMIT")) ok = true;
                                else run("ROLLBACK");
                            } else {
                                run("ROLLBACK");
                            }
                        } else {
                            run("ROLLBACK");
                        }
                    } else {
                        run("ROLLBACK");
                    }
                } else {
                    run("ROLLBACK");
                }
            } else {
                run("ROLLBACK");
            }
        } else {
            run("ROLLBACK");
        }
    }

    sqlite3_close(db);
    return ok;
}