#pragma once

#include "Database.hpp"

#include <sqlite3.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>

namespace milk::storage
{
inline void checkSql(sqlite3* db, int code)
{
    if (code == SQLITE_OK)
    {
        return;
    }
    Status status = Status::IoError;
    if (code == SQLITE_CONSTRAINT)
    {
        status = Status::Conflict;
    }
    else if (code == SQLITE_BUSY || code == SQLITE_LOCKED)
    {
        status = Status::Busy;
    }
    else if (code == SQLITE_CORRUPT || code == SQLITE_NOTADB)
    {
        status = Status::Corrupt;
    }
    throw Failure{status, db ? sqlite3_errmsg(db) : sqlite3_errstr(code)};
}

inline void execute(sqlite3* db, const char* sql)
{
    checkSql(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

class Transaction
{
public:
    explicit Transaction(sqlite3* db, bool write = true)
        : mDb(db)
    {
        execute(db, write ? "BEGIN IMMEDIATE" : "BEGIN");
    }

    ~Transaction()
    {
        if (mDb)
        {
            sqlite3_exec(mDb, "ROLLBACK", nullptr, nullptr, nullptr);
        }
    }

    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    void commit()
    {
        execute(mDb, "COMMIT");
        mDb = nullptr;
    }

private:
    sqlite3* mDb;
};

struct Blob
{
    std::string_view bytes;
};

class Statement
{
public:
    template <typename... Args>
    Statement(sqlite3* db, const char* sql, const Args&... args)
        : mDb(db)
    {
        sqlite3_stmt* raw = nullptr;
        checkSql(db, sqlite3_prepare_v2(db, sql, -1, &raw, nullptr));
        mStatement.reset(raw);
        [[maybe_unused]] int index = 1;
        (bind(index++, args), ...);
    }

    bool step()
    {
        const int result = sqlite3_step(mStatement.get());
        if (result != SQLITE_ROW && result != SQLITE_DONE)
        {
            checkSql(mDb, result);
        }
        return result == SQLITE_ROW;
    }

    std::string bytes(int column) const
    {
        const auto* data = static_cast<const char*>(sqlite3_column_blob(mStatement.get(), column));
        const int count = sqlite3_column_bytes(mStatement.get(), column);
        return data ? std::string(data, static_cast<std::size_t>(count)) : std::string{};
    }

    std::uint64_t number(int column) const
    {
        const auto value = sqlite3_column_int64(mStatement.get(), column);
        if (value < 0)
        {
            throw Failure{Status::Corrupt, "存档数值越界"};
        }
        return static_cast<std::uint64_t>(value);
    }

    std::uint32_t version(int column) const
    {
        const auto value = number(column);
        if (value > std::numeric_limits<std::uint32_t>::max())
        {
            throw Failure{Status::Corrupt, "存档版本号越界"};
        }
        return static_cast<std::uint32_t>(value);
    }

private:
    void bind(int index, std::uint64_t value)
    {
        if (value > std::numeric_limits<sqlite3_int64>::max())
        {
            throw Failure{Status::Invalid, "存档版本号超出 SQLite 表示范围"};
        }
        checkSql(mDb,
                 sqlite3_bind_int64(mStatement.get(), index, static_cast<sqlite3_int64>(value)));
    }

    void bind(int index, const std::string& value)
    {
        checkSql(mDb,
                 sqlite3_bind_text64(mStatement.get(),
                                     index,
                                     value.c_str(),
                                     value.size(),
                                     SQLITE_TRANSIENT,
                                     SQLITE_UTF8));
    }

    void bind(int index, Blob value)
    {
        checkSql(mDb,
                 sqlite3_bind_blob64(mStatement.get(),
                                     index,
                                     value.bytes.data(),
                                     value.bytes.size(),
                                     SQLITE_TRANSIENT));
    }

    sqlite3* mDb;
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> mStatement{nullptr,
                                                                          sqlite3_finalize};
};
} // namespace milk::storage
