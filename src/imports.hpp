#pragma once

#include "ast.hpp"

#include <string>

namespace raha {

// Parses source and recursively expands `import "path.rh"` statements relative
// to sourcePath (or the current working directory when sourcePath is empty).
// Built-in module imports such as `import gui` are kept as ImportStmt nodes for
// the analyzer to validate.  Circular imports and unreadable files raise a
// Syntax-phase RahaError.
Program parseProgramWithImports(const std::string& source,
                                const std::string& sourcePath = {},
                                bool* usedFileImports = nullptr);

}  // namespace raha
