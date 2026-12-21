#pragma once

#include "ast.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace raha {

enum class PreconditionKind { IndexBounds = 0, NonZero = 1, NonNull = 2, LoopLowerBound = 3 };

enum class PreconditionUpperKind { Unknown, Variable, Literal };

struct PreconditionRequirement {
    PreconditionKind kind = PreconditionKind::IndexBounds;
    std::string text;
    const Expr* expression = nullptr;
    int expressionLine = 0;
    int expressionCol = 0;
    std::string parameter;
    PreconditionUpperKind upperKind = PreconditionUpperKind::Unknown;
    std::string upperName;
    std::size_t upperLength = 0;
    bool entryCheckable = false;
};

struct FunctionPreconditions {
    std::string functionName;
    std::vector<std::string> parameters;
    std::vector<PreconditionRequirement> requirements;
};

class PreconditionAnalyzer {
public:
    std::vector<FunctionPreconditions> collect(const Program& program) const;
    std::string analyze(const Program& program) const;
};

}
