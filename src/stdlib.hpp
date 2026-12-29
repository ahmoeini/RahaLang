#pragma once

#include "ast.hpp"

#include <string>

namespace raha {

const std::string& embeddedStdlibSource();
const std::string& embeddedStdlibHash();
const std::string& embeddedNetModuleSource();
const std::string& embeddedNetModuleHash();

// Parses the embedded library and injects its trusted functions into the user
// program.  The net module is injected only when the program imports `net`.
// Any name the user already defines at top level wins and the corresponding
// library declaration is skipped.
void injectStdlib(Program& program);

// Returns true when the source contains a top-level `sysAccess = true`.
bool programRequestsSysAccess(const Program& program);

}  // namespace raha
