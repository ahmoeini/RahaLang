#pragma once

#include "ast.hpp"

#include <string>

namespace raha {

const std::string& embeddedStdlibSource();
const std::string& embeddedStdlibHash();

// Parses the embedded library and injects its trusted functions into the user
// program.  Any name the user already defines at top level wins and the
// corresponding standard-library declaration is skipped.
void injectStdlib(Program& program);

// Returns true when the source contains a top-level `sysAccess = true`.
bool programRequestsSysAccess(const Program& program);

}  // namespace raha
