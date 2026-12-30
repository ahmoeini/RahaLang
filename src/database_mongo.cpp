#include "database_backend.hpp"
#include "database_native.hpp"

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace raha {
namespace database {

namespace {

struct bson_error_t {
    int32_t domain;
    int32_t code;
    char message[512];
};

struct MongoFunctions {
    DynamicLibrary mongoc;
    DynamicLibrary bson;

    void (*mongoc_init)() = nullptr;
    void (*mongoc_cleanup)() = nullptr;
    void (*mongoc_client_destroy)(void*) = nullptr;
    void* (*mongoc_client_new)(const char*) = nullptr;
    void* (*mongoc_client_new_from_uri)(const char*) = nullptr;
    void* (*mongoc_client_get_database)(void*, const char*) = nullptr;
    void* (*mongoc_client_get_collection)(void*, const char*, const char*) = nullptr;
    bool (*mongoc_client_command_simple)(void*, const char*, const void*,
                                         const void*, void*,
                                         bson_error_t*) = nullptr;
    bool (*mongoc_collection_command_simple)(void*, const void*, const void*,
                                              void*, bson_error_t*) = nullptr;
    void* (*mongoc_collection_find_with_opts)(void*, const void*, const void*,
                                              const void*) = nullptr;
    void* (*mongoc_collection_aggregate)(void*, int, const void*, const void*,
                                          const void*) = nullptr;
    bool (*mongoc_collection_insert_one)(void*, const void*, const void*,
                                         void*, bson_error_t*) = nullptr;
    bool (*mongoc_collection_insert_many)(void*, const void*, size_t, int,
                                          void*, bson_error_t*) = nullptr;
    bool (*mongoc_collection_update_one)(void*, int, const void*, const void*,
                                         const void*, void*, bson_error_t*) = nullptr;
    bool (*mongoc_collection_update_many)(void*, int, const void*, const void*,
                                           const void*, void*,
                                           bson_error_t*) = nullptr;
    bool (*mongoc_collection_delete_one)(void*, int, const void*, const void*,
                                          const void*, void*,
                                          bson_error_t*) = nullptr;
    bool (*mongoc_collection_delete_many)(void*, int, const void*, const void*,
                                           const void*, void*,
                                           bson_error_t*) = nullptr;
    int64_t (*mongoc_collection_count_documents)(void*, const void*,
                                                  const void*, const void*,
                                                  bson_error_t*) = nullptr;
    bool (*mongoc_cursor_next)(void*, const void**) = nullptr;
    void* (*mongoc_cursor_destroy)(void*) = nullptr;
    bson_error_t* (*mongoc_cursor_error)(void*) = nullptr;
    void* (*bson_new_from_json)(const uint8_t*, ssize_t,
                                 bson_error_t*) = nullptr;
    void (*bson_destroy)(void*) = nullptr;
    char* (*bson_as_relaxed_extended_json)(const void*,
                                           size_t*) = nullptr;
    void (*bson_free)(void*) = nullptr;
    uint32_t (*mongoc_get_version_as_int)() = nullptr;
    const char* (*mongoc_get_version_string)() = nullptr;

    bool resolve() {
        mongoc.load("RAHA_MONGO_LIBRARY", {
#if defined(_WIN32)
            "libmongoc-1.0.dll", "mongoc-1.0.dll", "libmongoc.dll",
#else
            "libmongoc-1.0.so", "libmongoc.so",
#endif
        });
        bson.load("RAHA_BSON_LIBRARY", {
#if defined(_WIN32)
            "libbson-1.0.dll", "bson-1.0.dll", "libbson.dll",
#else
            "libbson-1.0.so", "libbson.so",
#endif
        });
        if (!mongoc.loaded()) return false;

        auto findMongoc = [this](const char* name) {
            void* p = mongoc.symbol(name);
            if (p != nullptr) return p;
            return bson.symbol(name);
        };
        auto findBson = [this](const char* name) {
            void* p = bson.symbol(name);
            if (p != nullptr) return p;
            return mongoc.symbol(name);
        };

        mongoc_init =
            reinterpret_cast<void (*)()>(findMongoc("mongoc_init"));
        mongoc_cleanup =
            reinterpret_cast<void (*)()>(findMongoc("mongoc_cleanup"));
        mongoc_client_destroy =
            reinterpret_cast<void (*)(void*)>(findMongoc("mongoc_client_destroy"));
        mongoc_client_new =
            reinterpret_cast<void* (*)(const char*)>(
                findMongoc("mongoc_client_new"));
        mongoc_client_new_from_uri =
            reinterpret_cast<void* (*)(const char*)>(
                findMongoc("mongoc_client_new_from_uri"));
        mongoc_client_get_database =
            reinterpret_cast<void* (*)(void*, const char*)>(
                findMongoc("mongoc_client_get_database"));
        mongoc_client_get_collection =
            reinterpret_cast<void* (*)(void*, const char*, const char*)>(
                findMongoc("mongoc_client_get_collection"));
        mongoc_client_command_simple =
            reinterpret_cast<bool (*)(void*, const char*, const void*, const void*,
                                      void*, bson_error_t*)>(
                findMongoc("mongoc_client_command_simple"));
        mongoc_collection_command_simple =
            reinterpret_cast<bool (*)(void*, const void*, const void*, void*,
                                      bson_error_t*)>(
                findMongoc("mongoc_collection_command_simple"));
        mongoc_collection_find_with_opts =
            reinterpret_cast<void* (*)(void*, const void*, const void*,
                                       const void*)>(
                findMongoc("mongoc_collection_find_with_opts"));
        mongoc_collection_aggregate =
            reinterpret_cast<void* (*)(void*, int, const void*, const void*,
                                       const void*)>(
                findMongoc("mongoc_collection_aggregate"));
        mongoc_collection_insert_one =
            reinterpret_cast<bool (*)(void*, const void*, const void*, void*,
                                      bson_error_t*)>(
                findMongoc("mongoc_collection_insert_one"));
        mongoc_collection_insert_many =
            reinterpret_cast<bool (*)(void*, const void*, size_t, int, void*,
                                      bson_error_t*)>(
                findMongoc("mongoc_collection_insert_many"));
        mongoc_collection_update_one =
            reinterpret_cast<bool (*)(void*, int, const void*, const void*,
                                      const void*, void*, bson_error_t*)>(
                findMongoc("mongoc_collection_update_one"));
        mongoc_collection_update_many =
            reinterpret_cast<bool (*)(void*, int, const void*, const void*,
                                      const void*, void*, bson_error_t*)>(
                findMongoc("mongoc_collection_update_many"));
        mongoc_collection_delete_one =
            reinterpret_cast<bool (*)(void*, int, const void*, const void*,
                                      const void*, void*, bson_error_t*)>(
                findMongoc("mongoc_collection_delete_one"));
        mongoc_collection_delete_many =
            reinterpret_cast<bool (*)(void*, int, const void*, const void*,
                                      const void*, void*, bson_error_t*)>(
                findMongoc("mongoc_collection_delete_many"));
        mongoc_collection_count_documents =
            reinterpret_cast<int64_t (*)(void*, const void*, const void*,
                                          const void*, bson_error_t*)>(
                findMongoc("mongoc_collection_count_documents"));
        mongoc_cursor_next =
            reinterpret_cast<bool (*)(void*, const void**)>(
                findMongoc("mongoc_cursor_next"));
        mongoc_cursor_destroy =
            reinterpret_cast<void* (*)(void*)>(findMongoc("mongoc_cursor_destroy"));
        mongoc_cursor_error =
            reinterpret_cast<bson_error_t* (*)(void*)>(
                findMongoc("mongoc_cursor_error"));

        bson_new_from_json =
            reinterpret_cast<void* (*)(const uint8_t*, ssize_t, bson_error_t*)>(
                findBson("bson_new_from_json"));
        bson_destroy =
            reinterpret_cast<void (*)(void*)>(findBson("bson_destroy"));
        bson_as_relaxed_extended_json =
            reinterpret_cast<char* (*)(const void*, size_t*)>(
                findBson("bson_as_relaxed_extended_json"));
        bson_free =
            reinterpret_cast<void (*)(void*)>(findBson("bson_free"));
        mongoc_get_version_as_int =
            reinterpret_cast<uint32_t (*)()>(
                findMongoc("mongoc_get_version_as_int"));
        mongoc_get_version_string =
            reinterpret_cast<const char* (*)()>(
                findMongoc("mongoc_get_version_string"));

        if (mongoc_init == nullptr || mongoc_client_new_from_uri == nullptr ||
            mongoc_client_get_database == nullptr ||
            mongoc_client_get_collection == nullptr ||
            bson_new_from_json == nullptr || bson_destroy == nullptr ||
            bson_as_relaxed_extended_json == nullptr || bson_free == nullptr) {
            return false;
        }
        return true;
    }
};

}  // namespace

class MongoBackend : public DatabaseBackend {
public:
    MongoBackend() {
        if (!functions_.resolve()) return;
        available_ = true;
    }

    ~MongoBackend() {
        if (available_ && initialized_) {
            if (functions_.mongoc_cleanup != nullptr) {
                functions_.mongoc_cleanup();
            }
        }
    }

    std::string name() const override { return "mongo"; }
    bool available() const override { return available_; }
    std::string version() override {
        if (!available_) return {};
        if (functions_.mongoc_get_version_string != nullptr) {
            return functions_.mongoc_get_version_string();
        }
        if (functions_.mongoc_get_version_as_int != nullptr) {
            const uint32_t version = functions_.mongoc_get_version_as_int();
            return std::to_string((version >> 24) & 0xFF) + "." +
                   std::to_string((version >> 16) & 0xFF) + "." +
                   std::to_string((version >> 8) & 0xFF);
        }
        return "libmongoc (driver)";
    }
    std::string unavailableReason() const override {
        if (available_) return {};
        if (!functions_.mongoc.loaded()) {
            return "libmongoc is not installed or not found "
                   "(set RAHA_MONGO_LIBRARY to a full path to the shared library)";
        }
        if (!functions_.bson.loaded() && !functions_.mongoc.loaded()) {
            return "libbson is not installed or not found "
                   "(set RAHA_BSON_LIBRARY to a full path to the shared library)";
        }
        return "libmongoc was loaded but required symbols are missing: " +
               functions_.mongoc.error();
    }

    ConnectOutcome connect(const Value& config, long long handle) override {
        ConnectOutcome outcome;
        MongoFunctions& f = functions_;
        if (!available_) {
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("mongo", unavailableReason());
            return outcome;
        }
        if (!initialized_) {
            if (f.mongoc_init != nullptr) {
                f.mongoc_init();
            }
            initialized_ = true;
        }
        const std::string uri = mapString(config, "uri", "mongodb://127.0.0.1:27017/");
        const std::string database = mapString(config, "database");
        void* client = f.mongoc_client_new_from_uri(uri.c_str());
        if (client == nullptr) {
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson(
                "mongo",
                "failed to construct mongoc_client for URI: " + uri);
            return outcome;
        }
        connections_[handle] = client;
        databaseNames_[handle] = database;
        outcome.ok = true;
        outcome.responseJson =
            "{\"ok\":true,\"handle\":" + std::to_string(handle) +
            ",\"driver\":\"mongo\",\"error\":\"\",\"code\":0,\"sqlstate\":\"\",\"uri\":" +
            jsonQuote(uri) + ",\"database\":" + jsonQuote(database) +
            ",\"server\":\"mongodb (driver)\"}";
        return outcome;
    }

    std::string exec(long long handle, const std::string& sql,
                     const std::string& paramsJson) override {
        (void)handle;
        (void)sql;
        (void)paramsJson;
        return makeErrorJson(
            "mongo driver does not support exec; use mongo command API");
    }

    std::string command(long long handle, const std::string& commandJson) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeCommandErrorJson("invalid or closed mongo connection");
        }
        MongoFunctions& f = functions_;
        void* client = it->second;
        const std::string database = databaseNames_[handle];

        Value cmdMap;
        std::string parseError;
        if (!parseJsonObject(commandJson, cmdMap, parseError)) {
            return makeCommandErrorJson("invalid command JSON: " + parseError);
        }
        const std::string op = mapString(cmdMap, "op");
        const std::string collection = mapString(cmdMap, "collection");
        const Value* optionsMap = mapValue(cmdMap, "options");

        auto bsonFromJson = [&](const std::string& input,
                                std::string& error) -> void* {
            if (input.empty()) {
                const std::string text = "{}";
                bson_error_t err;
                std::memset(&err, 0, sizeof(err));
                void* b = f.bson_new_from_json(
                    reinterpret_cast<const uint8_t*>(text.data()),
                    static_cast<ssize_t>(text.size()), &err);
                if (b == nullptr) {
                    error = std::string("failed to build BSON: ") + err.message;
                    return nullptr;
                }
                return b;
            }
            bson_error_t err;
            std::memset(&err, 0, sizeof(err));
            void* b = f.bson_new_from_json(
                reinterpret_cast<const uint8_t*>(input.data()),
                static_cast<ssize_t>(input.size()), &err);
            if (b == nullptr) {
                error = std::string("failed to build BSON: ") + err.message;
                return nullptr;
            }
            return b;
        };
        auto bsonToJson = [&](const void* bson) -> std::string {
            if (bson == nullptr) return "null";
            size_t len = 0;
            char* out = f.bson_as_relaxed_extended_json(bson, &len);
            if (out == nullptr) return "null";
            std::string text(out, len > 0 ? len : std::strlen(out));
            f.bson_free(out);
            return text;
        };

        if (op == "find") {
            if (collection.empty()) {
                return makeCommandErrorJson("mongo find requires a collection name");
            }
            if (f.mongoc_collection_find_with_opts == nullptr) {
                return makeCommandErrorJson(
                    "libmongoc find API is unavailable in the loaded driver");
            }
            void* coll = f.mongoc_client_get_collection(
                client, database.c_str(), collection.c_str());
            if (coll == nullptr) {
                return makeCommandErrorJson("failed to open collection '" +
                                            collection + "'");
            }
            std::string filterJson = optionsMap != nullptr
                                          ? mapString(*optionsMap, "filter", "{}")
                                          : "{}";
            std::string bsonError;
            void* filterBson = bsonFromJson(filterJson, bsonError);
            if (filterBson == nullptr) return makeCommandErrorJson(bsonError);
            void* cursor =
                f.mongoc_collection_find_with_opts(coll, filterBson, nullptr,
                                                    nullptr);
            f.bson_destroy(filterBson);
            if (cursor == nullptr) {
                return makeCommandErrorJson("find cursor was not created");
            }
            std::vector<std::string> docs;
            const void* docBson = nullptr;
            while (f.mongoc_cursor_next(cursor, &docBson) &&
                   docBson != nullptr) {
                docs.push_back(bsonToJson(docBson));
            }
            std::string response = "{\"documents\":[";
            for (std::size_t i = 0; i < docs.size(); ++i) {
                if (i) response += ",";
                response += docs[i];
            }
            response += "],\"count\":" + std::to_string(docs.size()) + "}";
            bson_error_t* cursorError = f.mongoc_cursor_error(cursor);
            f.mongoc_cursor_destroy(cursor);
            if (cursorError != nullptr) {
                return makeCommandErrorJson(cursorError->message,
                                             cursorError->code);
            }
            return makeCommandOkJson(response);
        }

        if (op == "insert_one" || op == "insert_many") {
            if (collection.empty()) {
                return makeCommandErrorJson(
                    "mongo insert requires a collection name");
            }
            void* coll = f.mongoc_client_get_collection(
                client, database.c_str(), collection.c_str());
            if (coll == nullptr) {
                return makeCommandErrorJson("failed to open collection '" +
                                            collection + "'");
            }
            std::string documentsJson = optionsMap != nullptr
                                            ? mapString(*optionsMap,
                                                        "documents", "[]")
                                            : "[]";
            std::string bsonError;
            void* docsBson = bsonFromJson(documentsJson, bsonError);
            if (docsBson == nullptr) return makeCommandErrorJson(bsonError);
            void* reply = nullptr;
            bson_error_t err;
            std::memset(&err, 0, sizeof(err));
            bool ok = false;
            if (op == "insert_one" &&
                f.mongoc_collection_insert_one != nullptr) {
                ok = f.mongoc_collection_insert_one(coll, docsBson, nullptr,
                                                    &reply, &err);
            } else if (op == "insert_many" &&
                       f.mongoc_collection_insert_many != nullptr) {
                ok = f.mongoc_collection_insert_many(coll, docsBson, 0, 0,
                                                     &reply, &err);
            } else {
                f.bson_destroy(docsBson);
                return makeCommandErrorJson(
                    "libmongoc insert API is unavailable in the loaded driver");
            }
            f.bson_destroy(docsBson);
            if (!ok) {
                return makeCommandErrorJson(err.message, err.code);
            }
            return makeCommandOkJson(bsonToJson(reply));
        }

        if (op == "update_one" || op == "update_many") {
            if (collection.empty()) {
                return makeCommandErrorJson(
                    "mongo update requires a collection name");
            }
            void* coll = f.mongoc_client_get_collection(
                client, database.c_str(), collection.c_str());
            if (coll == nullptr) {
                return makeCommandErrorJson("failed to open collection '" +
                                            collection + "'");
            }
            std::string filterJson = optionsMap != nullptr
                                          ? mapString(*optionsMap, "filter", "{}")
                                          : "{}";
            std::string updateJson = optionsMap != nullptr
                                         ? mapString(*optionsMap, "update", "{}")
                                         : "{}";
            std::string bsonError;
            void* filterBson = bsonFromJson(filterJson, bsonError);
            if (filterBson == nullptr) return makeCommandErrorJson(bsonError);
            void* updateBson = bsonFromJson(updateJson, bsonError);
            if (updateBson == nullptr) {
                f.bson_destroy(filterBson);
                return makeCommandErrorJson(bsonError);
            }
            void* reply = nullptr;
            bson_error_t err;
            std::memset(&err, 0, sizeof(err));
            bool ok = false;
            if (op == "update_one" &&
                f.mongoc_collection_update_one != nullptr) {
                ok = f.mongoc_collection_update_one(coll, 0, filterBson,
                                                     updateBson, nullptr, &reply,
                                                     &err);
            } else if (op == "update_many" &&
                       f.mongoc_collection_update_many != nullptr) {
                ok = f.mongoc_collection_update_many(coll, 0, filterBson,
                                                      updateBson, nullptr, &reply,
                                                      &err);
            } else {
                f.bson_destroy(filterBson);
                f.bson_destroy(updateBson);
                return makeCommandErrorJson(
                    "libmongoc update API is unavailable in the loaded driver");
            }
            f.bson_destroy(filterBson);
            f.bson_destroy(updateBson);
            if (!ok) {
                return makeCommandErrorJson(err.message, err.code);
            }
            return makeCommandOkJson(bsonToJson(reply));
        }

        if (op == "delete_one" || op == "delete_many") {
            if (collection.empty()) {
                return makeCommandErrorJson(
                    "mongo delete requires a collection name");
            }
            void* coll = f.mongoc_client_get_collection(
                client, database.c_str(), collection.c_str());
            if (coll == nullptr) {
                return makeCommandErrorJson("failed to open collection '" +
                                            collection + "'");
            }
            std::string filterJson = optionsMap != nullptr
                                          ? mapString(*optionsMap, "filter", "{}")
                                          : "{}";
            std::string bsonError;
            void* filterBson = bsonFromJson(filterJson, bsonError);
            if (filterBson == nullptr) return makeCommandErrorJson(bsonError);
            void* reply = nullptr;
            bson_error_t err;
            std::memset(&err, 0, sizeof(err));
            bool ok = false;
            if (op == "delete_one" &&
                f.mongoc_collection_delete_one != nullptr) {
                ok = f.mongoc_collection_delete_one(coll, 0, filterBson, nullptr,
                                                    nullptr, &reply, &err);
            } else if (op == "delete_many" &&
                       f.mongoc_collection_delete_many != nullptr) {
                ok = f.mongoc_collection_delete_many(coll, 0, filterBson, nullptr,
                                                     nullptr, &reply, &err);
            } else {
                f.bson_destroy(filterBson);
                return makeCommandErrorJson(
                    "libmongoc delete API is unavailable in the loaded driver");
            }
            f.bson_destroy(filterBson);
            if (!ok) {
                return makeCommandErrorJson(err.message, err.code);
            }
            return makeCommandOkJson(bsonToJson(reply));
        }

        if (op == "count") {
            if (collection.empty()) {
                return makeCommandErrorJson(
                    "mongo count requires a collection name");
            }
            void* coll = f.mongoc_client_get_collection(
                client, database.c_str(), collection.c_str());
            if (coll == nullptr) {
                return makeCommandErrorJson("failed to open collection '" +
                                            collection + "'");
            }
            std::string filterJson = optionsMap != nullptr
                                          ? mapString(*optionsMap, "filter", "{}")
                                          : "{}";
            std::string bsonError;
            void* filterBson = bsonFromJson(filterJson, bsonError);
            if (filterBson == nullptr) return makeCommandErrorJson(bsonError);
            if (f.mongoc_collection_count_documents != nullptr) {
                bson_error_t err;
                std::memset(&err, 0, sizeof(err));
                int64_t count = f.mongoc_collection_count_documents(
                    coll, filterBson, nullptr, nullptr, &err);
                f.bson_destroy(filterBson);
                if (count < 0) {
                    return makeCommandErrorJson(err.message, err.code);
                }
                return makeCommandOkJson("\"count\":" +
                                         std::to_string(count));
            }
            f.bson_destroy(filterBson);
            return makeCommandErrorJson(
                "libmongoc count API is unavailable in the loaded driver");
        }

        if (op == "aggregate") {
            if (collection.empty()) {
                return makeCommandErrorJson(
                    "mongo aggregate requires a collection name");
            }
            void* coll = f.mongoc_client_get_collection(
                client, database.c_str(), collection.c_str());
            if (coll == nullptr) {
                return makeCommandErrorJson("failed to open collection '" +
                                            collection + "'");
            }
            std::string pipelineJson = optionsMap != nullptr
                                           ? mapString(*optionsMap, "pipeline",
                                                       "[]")
                                           : "[]";
            std::string bsonError;
            void* pipelineBson = bsonFromJson(pipelineJson, bsonError);
            if (pipelineBson == nullptr) return makeCommandErrorJson(bsonError);
            if (f.mongoc_collection_aggregate == nullptr) {
                f.bson_destroy(pipelineBson);
                return makeCommandErrorJson(
                    "libmongoc aggregate API is unavailable in the loaded driver");
            }
            void* cursor = f.mongoc_collection_aggregate(coll, 0, pipelineBson,
                                                         nullptr, nullptr);
            f.bson_destroy(pipelineBson);
            if (cursor == nullptr) {
                return makeCommandErrorJson("aggregate cursor was not created");
            }
            std::vector<std::string> docs;
            const void* docBson = nullptr;
            while (f.mongoc_cursor_next(cursor, &docBson) &&
                   docBson != nullptr) {
                docs.push_back(bsonToJson(docBson));
            }
            std::string response = "{\"documents\":[";
            for (std::size_t i = 0; i < docs.size(); ++i) {
                if (i) response += ",";
                response += docs[i];
            }
            response += "],\"count\":" + std::to_string(docs.size()) + "}";
            bson_error_t* cursorError = f.mongoc_cursor_error(cursor);
            f.mongoc_cursor_destroy(cursor);
            if (cursorError != nullptr) {
                return makeCommandErrorJson(cursorError->message,
                                             cursorError->code);
            }
            return makeCommandOkJson(response);
        }

        if (op == "command") {
            std::string commandText = optionsMap != nullptr
                                          ? mapString(*optionsMap, "command", "{}")
                                          : "{}";
            std::string bsonError;
            void* commandBson = bsonFromJson(commandText, bsonError);
            if (commandBson == nullptr) return makeCommandErrorJson(bsonError);
            void* reply = nullptr;
            bson_error_t err;
            std::memset(&err, 0, sizeof(err));
            bool ok = false;
            if (f.mongoc_client_command_simple != nullptr) {
                ok = f.mongoc_client_command_simple(client, database.c_str(),
                                                    commandBson, nullptr, &reply,
                                                    &err);
            } else if (f.mongoc_collection_command_simple != nullptr) {
                void* db = f.mongoc_client_get_database(client, database.c_str());
                if (db == nullptr) {
                    f.bson_destroy(commandBson);
                    return makeCommandErrorJson(
                        "failed to open database '" + database + "'");
                }
                ok = f.mongoc_collection_command_simple(db, commandBson,
                                                         nullptr, &reply, &err);
            } else {
                f.bson_destroy(commandBson);
                return makeCommandErrorJson(
                    "libmongoc command API is unavailable in the loaded driver");
            }
            f.bson_destroy(commandBson);
            if (!ok) {
                return makeCommandErrorJson(err.message, err.code);
            }
            return makeCommandOkJson(bsonToJson(reply));
        }

        return makeCommandErrorJson(
            "mongo op '" + op +
            "' is not supported (use op: command for a raw mongoc command)");
    }

    std::string close(long long handle) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeErrorJson("invalid or closed mongo connection");
        }
        MongoFunctions& f = functions_;
        if (f.mongoc_client_destroy != nullptr) {
            f.mongoc_client_destroy(it->second);
        }
        connections_.erase(it);
        databaseNames_.erase(handle);
        return "{\"ok\":true,\"error\":\"\",\"code\":0,\"sqlstate\":\"\"}";
    }

private:
    MongoFunctions functions_;
    bool available_ = false;
    bool initialized_ = false;
    std::map<long long, void*> connections_;
    std::map<long long, std::string> databaseNames_;
};

std::unique_ptr<DatabaseBackend> createMongoBackend() {
    return std::make_unique<MongoBackend>();
}

}  // namespace database
}  // namespace raha
