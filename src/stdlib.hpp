#pragma once

#include "ast.hpp"

#include <string>

namespace raha {

const std::string& embeddedStdlibSource();
const std::string& embeddedStdlibHash();
const std::string& embeddedNetModuleSource();
const std::string& embeddedNetModuleHash();
const std::string& embeddedTermModuleSource();
const std::string& embeddedTermModuleHash();
const std::string& embeddedSqliteModuleSource();
const std::string& embeddedSqliteModuleHash();
const std::string& embeddedMysqlModuleSource();
const std::string& embeddedMysqlModuleHash();
const std::string& embeddedPostgresModuleSource();
const std::string& embeddedPostgresModuleHash();
const std::string& embeddedMongoModuleSource();
const std::string& embeddedMongoModuleHash();

// Parses the embedded library and injects its trusted functions into the user
// program.  The `net`, `term`, `sqlite`, `mysql`, `postgres`, and `mongo`
// modules are injected only when the program imports the corresponding built-in
// module.  Any name the user already defines at top level wins and the
// corresponding library declaration is skipped.
void injectStdlib(Program& program);

// Returns true when the source contains a top-level `sysAccess = true`.
bool programRequestsSysAccess(const Program& program);

}  // namespace raha
