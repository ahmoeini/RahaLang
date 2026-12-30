#include "risk.hpp"

#include "precondition.hpp"
#include "risk_nn.hpp"
#include "risk_package.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <map>
#include <optional>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace raha {

namespace {

const int kBaseArray = 6;
const int kBaseDivision = 6;
const int kBaseDereference = 8;
const int kBaseCall = 4;
const int kBaseGoto = 3;
const int kBaseAlloc = 4;
const int kBaseFree = 3;
const int kBaseAutofree = 5;
const int kBaseFileOpen = 4;
const int kBaseFileWrite = 6;
const int kBaseProcessExec = 7;
const int kBaseTime = 2;
const int kBaseEnvironment = 3;

int exprPrecedence(const Expr& expr) {
    if (auto* binary = dynamic_cast<const BinaryExpr*>(&expr)) {
        switch (binary->op) {
            case BinaryOp::Or: return 1;
            case BinaryOp::And: return 2;
            case BinaryOp::Eq:
            case BinaryOp::Ne:
            case BinaryOp::Lt:
            case BinaryOp::Gt:
            case BinaryOp::Le:
            case BinaryOp::Ge: return 4;
            case BinaryOp::Add:
            case BinaryOp::Sub: return 5;
            case BinaryOp::Mul:
            case BinaryOp::Div:
            case BinaryOp::Mod: return 6;
        }
    }
    if (auto* unary = dynamic_cast<const UnaryExpr*>(&expr)) {
        return unary->op == UnaryOp::Not ? 3 : 7;
    }
    if (dynamic_cast<const AddressOfExpr*>(&expr) != nullptr) return 7;
    if (dynamic_cast<const DerefExpr*>(&expr) != nullptr) return 7;
    if (dynamic_cast<const IndexExpr*>(&expr) != nullptr) return 8;
    return 9;
}

std::string exprText(const Expr& expr) {
    if (auto* e = dynamic_cast<const IntLitExpr*>(&expr)) {
        return std::to_string(e->value);
    }
    if (auto* e = dynamic_cast<const FloatLitExpr*>(&expr)) {
        std::ostringstream os;
        os << std::setprecision(17) << e->value;
        return os.str();
    }
    if (auto* e = dynamic_cast<const BoolLitExpr*>(&expr)) {
        return e->value ? "true" : "false";
    }
    if (auto* e = dynamic_cast<const StringLitExpr*>(&expr)) {
        std::string s = "\"";
        static const char* hex = "0123456789abcdef";
        for (unsigned char c : e->value) {
            switch (c) {
                case '\\': s += "\\\\"; break;
                case '"': s += "\\\""; break;
                case '\n': s += "\\n"; break;
                case '\r': s += "\\r"; break;
                case '\t': s += "\\t"; break;
                case '\0': s += "\\0"; break;
                default:
                    if (c < 0x20 || c >= 0x7f) {
                        s += "\\x";
                        s.push_back(hex[(c >> 4) & 0x0f]);
                        s.push_back(hex[c & 0x0f]);
                    } else {
                        s.push_back(static_cast<char>(c));
                    }
                    break;
            }
        }
        s += "\"";
        return s;
    }
    if (auto* e = dynamic_cast<const VarExpr*>(&expr)) {
        return e->name;
    }
    if (auto* e = dynamic_cast<const ArrayLitExpr*>(&expr)) {
        std::string s = "[";
        for (std::size_t i = 0; i < e->elements.size(); ++i) {
            if (i) s += ", ";
            s += exprText(*e->elements[i]);
        }
        s += "]";
        return s;
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        if (e->op == UnaryOp::Not) {
            std::string inner = exprText(*e->operand);
            if (exprPrecedence(*e->operand) < 3) inner = "(" + inner + ")";
            return "not " + inner;
        }
        std::string inner = exprText(*e->operand);
        if (exprPrecedence(*e->operand) < 7) inner = "(" + inner + ")";
        return "-" + inner;
    }
    if (auto* e = dynamic_cast<const AddressOfExpr*>(&expr)) {
        std::string inner = exprText(*e->operand);
        if (exprPrecedence(*e->operand) < 7) inner = "(" + inner + ")";
        return "&" + inner;
    }
    if (auto* e = dynamic_cast<const DerefExpr*>(&expr)) {
        std::string inner = exprText(*e->operand);
        if (exprPrecedence(*e->operand) < 7) inner = "(" + inner + ")";
        return "*" + inner;
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        const int prec = exprPrecedence(expr);
        std::string left = exprText(*e->left);
        std::string right = exprText(*e->right);
        if (exprPrecedence(*e->left) < prec) left = "(" + left + ")";
        if (exprPrecedence(*e->right) <= prec) right = "(" + right + ")";
        return left + " " + binaryOpName(e->op) + " " + right;
    }
    if (auto* e = dynamic_cast<const IndexExpr*>(&expr)) {
        std::string target = exprText(*e->target);
        if (exprPrecedence(*e->target) < 8) target = "(" + target + ")";
        return target + "[" + exprText(*e->index) + "]";
    }
    if (auto* e = dynamic_cast<const MemberExpr*>(&expr)) {
        return exprText(*e->object) + "." + e->name;
    }
    if (auto* e = dynamic_cast<const CallExpr*>(&expr)) {
        std::string s = e->calleeExpr ? exprText(*e->calleeExpr) : e->callee;
        s += "(";
        for (std::size_t i = 0; i < e->args.size(); ++i) {
            if (i) s += ", ";
            s += exprText(*e->args[i]);
        }
        s += ")";
        return s;
    }
    return "?";
}

struct ConstNum {
    bool isInt = true;
    long long intValue = 0;
    double doubleValue = 0.0;
};

bool evalConstNum(const Expr& expr, ConstNum& out);

bool evalBinaryNumeric(BinaryOp op, const ConstNum& left, const ConstNum& right,
                       ConstNum& out) {
    if (left.isInt && right.isInt) {
        out.isInt = true;
        const long long a = left.intValue;
        const long long b = right.intValue;
        switch (op) {
            case BinaryOp::Add: out.intValue = a + b; return true;
            case BinaryOp::Sub: out.intValue = a - b; return true;
            case BinaryOp::Mul: out.intValue = a * b; return true;
            case BinaryOp::Div:
                if (b == 0) return false;
                if (a == LLONG_MIN && b == -1) return false;
                out.intValue = a / b;
                return true;
            case BinaryOp::Mod:
                if (b == 0) return false;
                if (a == LLONG_MIN && b == -1) return false;
                out.intValue = a % b;
                return true;
            default: return false;
        }
    }
    const double a = left.isInt ? static_cast<double>(left.intValue) : left.doubleValue;
    const double b = right.isInt ? static_cast<double>(right.intValue) : right.doubleValue;
    out.isInt = false;
    switch (op) {
        case BinaryOp::Add: out.doubleValue = a + b; return true;
        case BinaryOp::Sub: out.doubleValue = a - b; return true;
        case BinaryOp::Mul: out.doubleValue = a * b; return true;
        case BinaryOp::Div:
            if (b == 0.0) return false;
            out.doubleValue = a / b;
            return true;
        case BinaryOp::Mod:
            if (b == 0.0) return false;
            out.doubleValue = std::fmod(a, b);
            return true;
        default: return false;
    }
}

bool evalConstNum(const Expr& expr, ConstNum& out) {
    if (auto* e = dynamic_cast<const IntLitExpr*>(&expr)) {
        out.isInt = true;
        out.intValue = e->value;
        return true;
    }
    if (auto* e = dynamic_cast<const FloatLitExpr*>(&expr)) {
        out.isInt = false;
        out.doubleValue = e->value;
        return true;
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        if (e->op != UnaryOp::Neg) return false;
        ConstNum inner;
        if (!evalConstNum(*e->operand, inner)) return false;
        out = inner;
        if (out.isInt) {
            if (out.intValue == LLONG_MIN) return false;
            out.intValue = -out.intValue;
        } else {
            out.doubleValue = -out.doubleValue;
        }
        return true;
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        ConstNum left;
        ConstNum right;
        if (!evalConstNum(*e->left, left)) return false;
        if (!evalConstNum(*e->right, right)) return false;
        return evalBinaryNumeric(e->op, left, right, out);
    }
    return false;
}

bool isZeroConstant(const ConstNum& value) {
    if (value.isInt) return value.intValue == 0;
    return value.doubleValue == 0.0;
}

enum class HazardState { KnownSafe, KnownUnsafe, Unknown };

int clampScore(int score) {
    if (score < 1) return 1;
    if (score > 10) return 10;
    return score;
}

bool exprUsesParams(const Expr& expr, const std::set<std::string>& params) {
    if (auto* e = dynamic_cast<const VarExpr*>(&expr)) {
        return params.count(e->name) != 0;
    }
    if (auto* e = dynamic_cast<const ArrayLitExpr*>(&expr)) {
        for (const auto& element : e->elements) {
            if (exprUsesParams(*element, params)) return true;
        }
        return false;
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        return exprUsesParams(*e->operand, params);
    }
    if (auto* e = dynamic_cast<const AddressOfExpr*>(&expr)) {
        return exprUsesParams(*e->operand, params);
    }
    if (auto* e = dynamic_cast<const DerefExpr*>(&expr)) {
        return exprUsesParams(*e->operand, params);
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        return exprUsesParams(*e->left, params) || exprUsesParams(*e->right, params);
    }
    if (auto* e = dynamic_cast<const IndexExpr*>(&expr)) {
        return exprUsesParams(*e->target, params) || exprUsesParams(*e->index, params);
    }
    if (auto* e = dynamic_cast<const MemberExpr*>(&expr)) {
        return exprUsesParams(*e->object, params);
    }
    if (auto* e = dynamic_cast<const CallExpr*>(&expr)) {
        if (e->calleeExpr && exprUsesParams(*e->calleeExpr, params)) return true;
        for (const auto& arg : e->args) {
            if (exprUsesParams(*arg, params)) return true;
        }
        return false;
    }
    return false;
}

int riskFeatureIndexForKind(RiskPointKind kind) {
    switch (kind) {
        case RiskPointKind::ArrayIndex: return kRiskFeatureArray;
        case RiskPointKind::Division: return kRiskFeatureDivision;
        case RiskPointKind::Dereference: return kRiskFeatureDereference;
        case RiskPointKind::Call: return kRiskFeatureCall;
        case RiskPointKind::Goto: return kRiskFeatureGoto;
        case RiskPointKind::Alloc: return kRiskFeatureAlloc;
        case RiskPointKind::Free: return kRiskFeatureFree;
        case RiskPointKind::Autofree: return kRiskFeatureAutofree;
        case RiskPointKind::FileOpen:
        case RiskPointKind::FileWrite:
        case RiskPointKind::ProcessExec:
        case RiskPointKind::Time:
        case RiskPointKind::Environment: return -1;
    }
    return -1;
}

HazardState memorySizeHazard(const Expr* size) {
    if (size == nullptr) return HazardState::Unknown;
    ConstNum value;
    if (!evalConstNum(*size, value)) return HazardState::Unknown;
    if (value.isInt && value.intValue > 0) return HazardState::KnownSafe;
    return HazardState::KnownUnsafe;
}

struct RawRiskPoint {
    RiskPointKind kind = RiskPointKind::ArrayIndex;
    int line = 0;
    int col = 0;
    std::string text;
    RiskFeatures features;
    std::string packageRoot;
    std::string packageName;
    std::string packageVersion;
    std::string packageFunction;
};

struct RiskSection {
    std::string header;
    std::vector<RawRiskPoint> points;
};

class ArrayEnv {
public:
    ArrayEnv() { scopes_.push_back({}); }

    void pushScope() { scopes_.push_back({}); }

    void popScope() {
        if (scopes_.size() > 1) scopes_.pop_back();
    }

    void declare(const std::string& name, std::optional<std::size_t> length) {
        scopes_.back()[name] = length;
    }

    void assign(const std::string& name, std::optional<std::size_t> length) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) {
                found->second = length;
                return;
            }
        }
        scopes_.back()[name] = length;
    }

    std::optional<std::size_t> lookup(const std::string& name) const {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto found = it->find(name);
            if (found != it->end()) return found->second;
        }
        return std::nullopt;
    }

    void clearKnown() {
        for (auto& scope : scopes_) {
            for (auto& entry : scope) entry.second = std::nullopt;
        }
    }

private:
    std::vector<std::map<std::string, std::optional<std::size_t>>> scopes_;
};

struct ScanContext {
    int loopDepth = 0;
    bool inIfCondition = false;
};

class RiskScanner {
public:
    RiskScanner(const Program& program, const std::vector<FunctionPreconditions>& preconditions,
                const std::map<std::string, PackageOrigin>& packageOrigins)
        : program_(program), packageOrigins_(packageOrigins) {
        for (const auto& info : preconditions) {
            preconditions_[info.functionName] = info;
        }
    }

    std::vector<RiskPointRecord> collect() {
        userFunctions_.clear();
        for (const auto& stmt : program_.statements) {
            auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get());
            if (fn != nullptr && !fn->trustedStdlib) userFunctions_.insert(fn->name);
        }
        RiskSection top;
        top.header = "top level";
        ArrayEnv topEnv;
        ScanContext topCtx;
        activeParams_.clear();
        currentFunction_ = nullptr;
        for (const auto& stmt : program_.statements) {
            if (dynamic_cast<const FuncDeclStmt*>(stmt.get()) != nullptr) continue;
            scanStmt(*stmt, topCtx, topEnv, top.points);
        }
        sections_.push_back(std::move(top));

        for (const auto& stmt : program_.statements) {
            auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get());
            if (fn == nullptr) continue;
            if (fn->trustedStdlib) continue;
            RiskSection section;
            section.header = functionHeader(*fn);
            ArrayEnv fnEnv;
            activeParams_.clear();
            for (const auto& param : fn->params) {
                fnEnv.declare(param.name, std::nullopt);
                activeParams_.insert(param.name);
            }
            auto found = preconditions_.find(fn->name);
            currentFunction_ = found == preconditions_.end() ? nullptr : &found->second;
            ScanContext fnCtx;
            scanStmt(*fn->body, fnCtx, fnEnv, section.points);
            sections_.push_back(std::move(section));
            currentFunction_ = nullptr;
            activeParams_.clear();
        }

        std::vector<RiskPointRecord> records;
        for (auto& section : sections_) {
            std::stable_sort(section.points.begin(), section.points.end(),
                             [](const RawRiskPoint& a, const RawRiskPoint& b) {
                                 if (a.line != b.line) return a.line < b.line;
                                 if (a.col != b.col) return a.col < b.col;
                                 return a.text < b.text;
                             });
            for (auto& point : section.points) {
                RiskPointRecord record;
                record.section = section.header;
                record.kind = point.kind;
                record.line = point.line;
                record.col = point.col;
                record.text = point.text;
                record.features = point.features;
                record.heuristicScore = riskHeuristicScoreForKind(point.kind, point.features);
                record.nnScore = 0;
                record.finalScore = 0;
                record.packageRoot = point.packageRoot;
                record.packageName = point.packageName;
                record.packageVersion = point.packageVersion;
                record.packageFunction = point.packageFunction;
                records.push_back(std::move(record));
            }
        }
        return records;
    }

private:
    const Program& program_;
    std::map<std::string, PackageOrigin> packageOrigins_;
    std::map<std::string, FunctionPreconditions> preconditions_;
    std::vector<RiskSection> sections_;
    std::set<std::string> activeParams_;
    std::set<std::string> userFunctions_;
    const FunctionPreconditions* currentFunction_ = nullptr;

    static std::string functionHeader(const FuncDeclStmt& fn) {
        std::string header = "function " + fn.name + "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (i) header += ", ";
            header += fn.params[i].name;
        }
        header += ")";
        return header;
    }

    bool requirementForExpr(const Expr* expr) const {
        if (currentFunction_ == nullptr || expr == nullptr) return false;
        for (const auto& requirement : currentFunction_->requirements) {
            if (requirement.expression == expr) return true;
        }
        return false;
    }

    bool derefHasPrecondition(const DerefExpr& expr) const {
        if (currentFunction_ == nullptr) return false;
        auto* var = dynamic_cast<const VarExpr*>(expr.operand.get());
        if (var == nullptr) return false;
        for (const auto& requirement : currentFunction_->requirements) {
            if (requirement.kind == PreconditionKind::NonNull &&
                requirement.parameter == var->name) {
                return true;
            }
        }
        return false;
    }

    void callPreconditionInfo(const std::string& callee, bool& hasPrecondition,
                              bool& allEntryCheckable) const {
        hasPrecondition = false;
        allEntryCheckable = false;
        auto found = preconditions_.find(callee);
        if (found == preconditions_.end() || found->second.requirements.empty()) return;
        hasPrecondition = true;
        allEntryCheckable = true;
        for (const auto& requirement : found->second.requirements) {
            if (!requirement.entryCheckable) {
                allEntryCheckable = false;
                break;
            }
        }
    }

    void addPoint(std::vector<RawRiskPoint>& points, RiskPointKind kind, int line, int col,
                  const std::string& text, HazardState hazard, const ScanContext& ctx,
                  bool fromInput, bool hasPrecondition, bool hasDirectGuard,
                  const PackageOrigin* origin = nullptr,
                  const std::string& originFunction = {}) {
        RawRiskPoint point;
        point.kind = kind;
        point.line = line;
        point.col = col;
        point.text = text;
        if (origin != nullptr) {
            point.packageRoot = origin->root;
            point.packageName = origin->name;
            point.packageVersion = origin->version;
            point.packageFunction = originFunction;
        }
        RiskFeatures& features = point.features;
        const int typeIndex = riskFeatureIndexForKind(kind);
        if (typeIndex >= 0) features.values[static_cast<std::size_t>(typeIndex)] = 1;
        features.values[kRiskFeatureFromInput] = fromInput ? 1 : 0;
        const int depth = ctx.loopDepth < 0 ? 0 : (ctx.loopDepth > 3 ? 3 : ctx.loopDepth);
        features.values[kRiskFeatureInLoop] = ctx.loopDepth > 0 ? 1 : 0;
        features.values[kRiskFeatureLoopDepth] = depth;
        features.values[kRiskFeatureInIf] = ctx.inIfCondition ? 1 : 0;
        features.values[kRiskFeatureKnownSafe] = hazard == HazardState::KnownSafe ? 1 : 0;
        features.values[kRiskFeatureKnownUnsafe] = hazard == HazardState::KnownUnsafe ? 1 : 0;
        features.values[kRiskFeatureDirectGuard] = hasDirectGuard ? 1 : 0;
        features.values[kRiskFeaturePrecondition] = hasPrecondition ? 1 : 0;
        features.line = line;
        features.col = col;
        features.text = text;
        points.push_back(std::move(point));
    }

    static std::optional<std::size_t> valueArrayLength(const Expr* value,
                                                       const ArrayEnv& env) {
        if (value == nullptr) return std::nullopt;
        if (auto* literal = dynamic_cast<const ArrayLitExpr*>(value)) {
            return literal->elements.size();
        }
        if (auto* var = dynamic_cast<const VarExpr*>(value)) {
            return env.lookup(var->name);
        }
        return std::nullopt;
    }

    void scanStmt(const Stmt& stmt, const ScanContext& ctx, ArrayEnv& env,
                  std::vector<RawRiskPoint>& points) {
        if (auto* block = dynamic_cast<const Block*>(&stmt)) {
            ScanContext blockCtx = ctx;
            blockCtx.inIfCondition = false;
            env.pushScope();
            for (const auto& child : block->statements) {
                scanStmt(*child, blockCtx, env, points);
            }
            env.popScope();
            return;
        }
        if (auto* assign = dynamic_cast<const AssignStmt*>(&stmt)) {
            ScanContext stmtCtx = ctx;
            stmtCtx.inIfCondition = false;
            if (assign->target) scanExpr(*assign->target, stmtCtx, env, points);
            if (assign->value) scanExpr(*assign->value, stmtCtx, env, points);
            auto* target = dynamic_cast<const VarExpr*>(assign->target.get());
            if (target != nullptr) {
                std::optional<std::size_t> length =
                    valueArrayLength(assign->value.get(), env);
                if (assign->kind == AssignKind::Declare ||
                    assign->kind == AssignKind::SharedDeclare) {
                    env.declare(target->name, length);
                } else if (assign->kind == AssignKind::SharedUninitialized) {
                    env.assign(target->name, std::nullopt);
                } else {
                    env.assign(target->name, length);
                }
            }
            return;
        }
        if (auto* decl = dynamic_cast<const TypedDeclStmt*>(&stmt)) {
            ScanContext stmtCtx = ctx;
            stmtCtx.inIfCondition = false;
            if (decl->init) scanExpr(*decl->init, stmtCtx, env, points);
            std::optional<std::size_t> length;
            if (decl->type == DeclaredTypeKind::Array) {
                length = valueArrayLength(decl->init.get(), env);
            }
            env.declare(decl->name, length);
            return;
        }
        if (auto* s = dynamic_cast<const AutofreeDeclStmt*>(&stmt)) {
            ScanContext stmtCtx = ctx;
            stmtCtx.inIfCondition = false;
            if (s->init) {
                auto* call = dynamic_cast<const CallExpr*>(s->init.get());
                if (call != nullptr && call->callee == "alloc") {
                    for (const auto& arg : call->args) {
                        scanExpr(*arg, stmtCtx, env, points);
                    }
                    const Expr* size = call->args.empty() ? nullptr : call->args[0].get();
                    const bool fromInput =
                        size != nullptr && exprUsesParams(*size, activeParams_);
                    addPoint(points, RiskPointKind::Autofree, s->line, s->col,
                             "autofree " + s->name + " = " + exprText(*s->init),
                             memorySizeHazard(size), stmtCtx, fromInput, false, false);
                } else {
                    scanExpr(*s->init, stmtCtx, env, points);
                }
            }
            env.declare(s->name, std::nullopt);
            return;
        }
        if (auto* s = dynamic_cast<const IfStmt*>(&stmt)) {
            ScanContext condCtx = ctx;
            condCtx.inIfCondition = true;
            scanExpr(*s->cond, condCtx, env, points);
            ScanContext branchCtx = ctx;
            branchCtx.inIfCondition = false;
            ArrayEnv thenEnv = env;
            scanStmt(*s->thenBlock, branchCtx, thenEnv, points);
            if (s->elseBranch) {
                ArrayEnv elseEnv = env;
                scanStmt(*s->elseBranch, branchCtx, elseEnv, points);
            }
            env.clearKnown();
            return;
        }
        if (auto* s = dynamic_cast<const WhileStmt*>(&stmt)) {
            ScanContext loopCtx = ctx;
            loopCtx.loopDepth = ctx.loopDepth + 1;
            loopCtx.inIfCondition = false;
            ArrayEnv condEnv = env;
            scanExpr(*s->cond, loopCtx, condEnv, points);
            ArrayEnv bodyEnv = env;
            scanStmt(*s->body, loopCtx, bodyEnv, points);
            env.clearKnown();
            return;
        }
        if (auto* s = dynamic_cast<const ForCStmt*>(&stmt)) {
            ScanContext initCtx = ctx;
            initCtx.inIfCondition = false;
            if (s->init) scanExpr(*s->init, initCtx, env, points);
            ScanContext loopCtx = ctx;
            loopCtx.loopDepth = ctx.loopDepth + 1;
            loopCtx.inIfCondition = false;
            ArrayEnv loopEnv = env;
            loopEnv.declare(s->var, std::nullopt);
            if (s->cond) scanExpr(*s->cond, loopCtx, loopEnv, points);
            if (s->update) scanExpr(*s->update, loopCtx, loopEnv, points);
            scanStmt(*s->body, loopCtx, loopEnv, points);
            env.clearKnown();
            return;
        }
        if (auto* s = dynamic_cast<const ForInStmt*>(&stmt)) {
            ScanContext outerCtx = ctx;
            outerCtx.inIfCondition = false;
            scanExpr(*s->collection, outerCtx, env, points);
            if (s->rangeEnd) scanExpr(*s->rangeEnd, outerCtx, env, points);
            ScanContext loopCtx = ctx;
            loopCtx.loopDepth = ctx.loopDepth + 1;
            loopCtx.inIfCondition = false;
            ArrayEnv loopEnv = env;
            loopEnv.declare(s->var, std::nullopt);
            scanStmt(*s->body, loopCtx, loopEnv, points);
            env.clearKnown();
            return;
        }
        if (auto* s = dynamic_cast<const ForOfStmt*>(&stmt)) {
            ScanContext outerCtx = ctx;
            outerCtx.inIfCondition = false;
            scanExpr(*s->collection, outerCtx, env, points);
            ScanContext loopCtx = ctx;
            loopCtx.loopDepth = ctx.loopDepth + 1;
            loopCtx.inIfCondition = false;
            ArrayEnv loopEnv = env;
            loopEnv.declare(s->var, std::nullopt);
            scanStmt(*s->body, loopCtx, loopEnv, points);
            env.clearKnown();
            return;
        }
        if (auto* s = dynamic_cast<const ReturnStmt*>(&stmt)) {
            if (s->value) scanExpr(*s->value, ctx, env, points);
            return;
        }
        if (auto* s = dynamic_cast<const ExprStmt*>(&stmt)) {
            if (s->expr) scanExpr(*s->expr, ctx, env, points);
            return;
        }
        if (auto* s = dynamic_cast<const GotoStmt*>(&stmt)) {
            addPoint(points, RiskPointKind::Goto, stmt.line, stmt.col, "goto " + s->name,
                     HazardState::Unknown, ctx, false, false, false);
            return;
        }
    }

    void scanExpr(const Expr& expr, const ScanContext& ctx, const ArrayEnv& env,
                  std::vector<RawRiskPoint>& points) {
        if (auto* e = dynamic_cast<const ArrayLitExpr*>(&expr)) {
            for (const auto& element : e->elements) {
                scanExpr(*element, ctx, env, points);
            }
            return;
        }
        if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
            scanExpr(*e->operand, ctx, env, points);
            return;
        }
        if (auto* e = dynamic_cast<const AddressOfExpr*>(&expr)) {
            scanExpr(*e->operand, ctx, env, points);
            return;
        }
        if (auto* e = dynamic_cast<const DerefExpr*>(&expr)) {
            scanExpr(*e->operand, ctx, env, points);
            HazardState state = dynamic_cast<const AddressOfExpr*>(e->operand.get()) != nullptr
                                    ? HazardState::KnownSafe
                                    : HazardState::Unknown;
            addPoint(points, RiskPointKind::Dereference, expr.line, expr.col, exprText(expr),
                     state, ctx, exprUsesParams(*e->operand, activeParams_),
                     derefHasPrecondition(*e), true);
            return;
        }
        if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
            scanExpr(*e->left, ctx, env, points);
            scanExpr(*e->right, ctx, env, points);
            if (e->op == BinaryOp::Div || e->op == BinaryOp::Mod) {
                HazardState state = HazardState::Unknown;
                ConstNum divisor;
                if (evalConstNum(*e->right, divisor)) {
                    state = isZeroConstant(divisor) ? HazardState::KnownUnsafe
                                                    : HazardState::KnownSafe;
                }
                addPoint(points, RiskPointKind::Division, expr.line, expr.col, exprText(expr),
                         state, ctx, exprUsesParams(*e->right, activeParams_),
                         requirementForExpr(e->right.get()), true);
            }
            return;
        }
        if (auto* e = dynamic_cast<const IndexExpr*>(&expr)) {
            scanExpr(*e->target, ctx, env, points);
            scanExpr(*e->index, ctx, env, points);
            HazardState state = HazardState::Unknown;
            ConstNum index;
            const bool indexConstant = evalConstNum(*e->index, index) && index.isInt;
            std::optional<std::size_t> length;
            if (auto* literal = dynamic_cast<const ArrayLitExpr*>(e->target.get())) {
                length = literal->elements.size();
            } else if (auto* target = dynamic_cast<const VarExpr*>(e->target.get())) {
                length = env.lookup(target->name);
            }
            if (indexConstant) {
                if (length.has_value()) {
                    if (index.intValue < 0 ||
                        static_cast<unsigned long long>(index.intValue) >= *length) {
                        state = HazardState::KnownUnsafe;
                    } else {
                        state = HazardState::KnownSafe;
                    }
                } else if (index.intValue < 0) {
                    state = HazardState::KnownUnsafe;
                }
            }
            addPoint(points, RiskPointKind::ArrayIndex, expr.line, expr.col, exprText(expr),
                     state, ctx, exprUsesParams(*e->index, activeParams_),
                     requirementForExpr(e->index.get()), true);
            return;
        }
        if (auto* e = dynamic_cast<const MemberExpr*>(&expr)) {
            scanExpr(*e->object, ctx, env, points);
            return;
        }
        if (auto* e = dynamic_cast<const CallExpr*>(&expr)) {
            if (e->calleeExpr) scanExpr(*e->calleeExpr, ctx, env, points);
            for (const auto& arg : e->args) scanExpr(*arg, ctx, env, points);
            std::string callee = e->callee;
            if (callee.empty() && e->calleeExpr) {
                if (auto* calleeVar = dynamic_cast<const VarExpr*>(e->calleeExpr.get())) {
                    callee = calleeVar->name;
                }
            }
            if (callee == "alloc") {
                const Expr* size = e->args.empty() ? nullptr : e->args[0].get();
                const bool fromInput =
                    size != nullptr && exprUsesParams(*size, activeParams_);
                addPoint(points, RiskPointKind::Alloc, e->line, e->col, exprText(expr),
                         memorySizeHazard(size), ctx, fromInput, false, false);
                return;
            }
            if (callee == "free") {
                addPoint(points, RiskPointKind::Free, e->line, e->col, exprText(expr),
                         HazardState::Unknown, ctx, false, false, false);
                return;
            }
            if (callee == "print") {
                return;
            }
            if (callee == "len" && userFunctions_.count("len") == 0) {
                return;
            }
            bool fromInput = false;
            for (const auto& arg : e->args) {
                if (exprUsesParams(*arg, activeParams_)) {
                    fromInput = true;
                    break;
                }
            }
            RiskPointKind mappedKind = RiskPointKind::Call;
            bool mapped = false;
            if (userFunctions_.count(callee) == 0) {
                if (riskKindForBuiltinCallee(callee, mappedKind)) {
                    mapped = true;
                } else if (riskKindForStdlibCallee(callee, mappedKind)) {
                    mapped = true;
                }
            }
            if (mapped) {
                HazardState hazard = HazardState::Unknown;
                if (mappedKind == RiskPointKind::ProcessExec) {
                    if (!e->args.empty()) {
                        if (auto* lit = dynamic_cast<const StringLitExpr*>(e->args[0].get())) {
                            std::string reason;
                            hazard = isDangerousCommand(lit->value, reason)
                                         ? HazardState::KnownUnsafe
                                         : HazardState::KnownSafe;
                        }
                    }
                } else if (mappedKind == RiskPointKind::FileOpen ||
                           mappedKind == RiskPointKind::FileWrite ||
                           mappedKind == RiskPointKind::Environment ||
                           mappedKind == RiskPointKind::Time) {
                    hazard = HazardState::KnownSafe;
                }
                addPoint(points, mappedKind, expr.line, expr.col, exprText(expr), hazard, ctx,
                         fromInput, false, false);
                return;
            }
            bool hasPrecondition = false;
            bool allEntryCheckable = false;
            callPreconditionInfo(callee, hasPrecondition, allEntryCheckable);
            const PackageOrigin* origin = nullptr;
            auto originIt = packageOrigins_.find(callee);
            if (originIt != packageOrigins_.end()) origin = &originIt->second;
            addPoint(points, RiskPointKind::Call, expr.line, expr.col, exprText(expr),
                     HazardState::Unknown, ctx, fromInput, hasPrecondition,
                     hasPrecondition && allEntryCheckable, origin, callee);
            return;
        }
    }
};

std::string formatZone(const char* prefix, int score, bool withZone) {
    std::ostringstream out;
    out << prefix << score;
    if (withZone) {
        out << " (" << riskZoneName(score) << ")";
    }
    return out.str();
}

}

int riskHeuristicScoreForKind(RiskPointKind pointKind, const RiskFeatures& features) {
    const auto& values = features.values;
    const int context = values[kRiskFeatureLoopDepth] + values[kRiskFeatureInIf];
    const bool knownSafe = values[kRiskFeatureKnownSafe] == 1;
    const bool knownUnsafe = values[kRiskFeatureKnownUnsafe] == 1;
    const int inputAdjustment = values[kRiskFeatureFromInput] == 1 ? 2 : 0;
    if (!riskPointUsesNn(pointKind)) {
        int base = kBaseFileOpen;
        switch (pointKind) {
            case RiskPointKind::FileWrite: base = kBaseFileWrite; break;
            case RiskPointKind::ProcessExec: base = kBaseProcessExec; break;
            case RiskPointKind::Time: base = kBaseTime; break;
            case RiskPointKind::Environment: base = kBaseEnvironment; break;
            default: break;
        }
        int hazard = 0;
        if (pointKind == RiskPointKind::ProcessExec) {
            if (knownUnsafe) hazard = 3;
            else if (knownSafe) hazard = -1;
        } else if (pointKind == RiskPointKind::FileOpen ||
                   pointKind == RiskPointKind::FileWrite ||
                   pointKind == RiskPointKind::Environment) {
            if (knownSafe) hazard = -1;
            if (knownUnsafe) hazard = 2;
        }
        return clampScore(base + hazard + inputAdjustment + context);
    }
    const int kind = static_cast<int>(pointKind);
    if (kind == static_cast<int>(RiskPointKind::ArrayIndex) ||
        kind == static_cast<int>(RiskPointKind::Division) ||
        kind == static_cast<int>(RiskPointKind::Dereference)) {
        int base = kBaseArray;
        if (kind == static_cast<int>(RiskPointKind::Dereference)) base = kBaseDereference;
        int hazard = 1;
        if (knownSafe) hazard = -5;
        if (knownUnsafe) hazard = 3;
        return clampScore(base + hazard + context);
    }
    if (kind == static_cast<int>(RiskPointKind::Call)) {
        int adjustment = 0;
        if (values[kRiskFeaturePrecondition] == 1) {
            adjustment = values[kRiskFeatureDirectGuard] == 1 ? -1 : 1;
        }
        return clampScore(kBaseCall + adjustment + context);
    }
    if (kind == static_cast<int>(RiskPointKind::Alloc) ||
        kind == static_cast<int>(RiskPointKind::Free) ||
        kind == static_cast<int>(RiskPointKind::Autofree)) {
        int base = kBaseAlloc;
        if (kind == static_cast<int>(RiskPointKind::Free)) base = kBaseFree;
        if (kind == static_cast<int>(RiskPointKind::Autofree)) base = kBaseAutofree;
        int hazard = 1;
        if (knownSafe) hazard = -1;
        if (knownUnsafe) hazard = 3;
        return clampScore(base + hazard + inputAdjustment + context);
    }
    return clampScore(kBaseGoto + context);
}

int riskHeuristicScoreFromFeatures(const RiskFeatures& features) {
    const auto& values = features.values;
    RiskPointKind kind = RiskPointKind::Goto;
    bool found = false;
    const RiskPointKind typeKinds[] = {
        RiskPointKind::ArrayIndex, RiskPointKind::Division, RiskPointKind::Dereference,
        RiskPointKind::Call, RiskPointKind::Goto, RiskPointKind::Alloc,
        RiskPointKind::Free, RiskPointKind::Autofree};
    const int typeFeatureIndexes[] = {
        kRiskFeatureArray, kRiskFeatureDivision, kRiskFeatureDereference,
        kRiskFeatureCall, kRiskFeatureGoto, kRiskFeatureAlloc,
        kRiskFeatureFree, kRiskFeatureAutofree};
    for (std::size_t i = 0; i < sizeof(typeKinds) / sizeof(typeKinds[0]); ++i) {
        if (values[static_cast<std::size_t>(typeFeatureIndexes[i])] == 1) {
            kind = typeKinds[i];
            found = true;
            break;
        }
    }
    if (!found) return clampScore(kBaseGoto + values[kRiskFeatureLoopDepth] +
                                  values[kRiskFeatureInIf]);
    return riskHeuristicScoreForKind(kind, features);
}

int riskFinalScore(int heuristicScore, int nnScore) {
    int value = heuristicScore > nnScore ? heuristicScore : nnScore;
    if (value < 1) return 1;
    if (value > 10) return 10;
    return value;
}

int riskPackageFinalScore(int heuristicScore, int nnScore, int packageScore,
                          bool packageTrusted) {
    if (packageScore < 1 || packageScore > 10) {
        return riskFinalScore(heuristicScore, nnScore);
    }
    if (packageTrusted) {
        if (packageScore < 1) return 1;
        if (packageScore > 10) return 10;
        return packageScore;
    }
    int value = riskFinalScore(heuristicScore, nnScore);
    if (packageScore > value) value = packageScore;
    if (value < 1) return 1;
    if (value > 10) return 10;
    return value;
}

const char* riskZoneName(int score) {
    if (score >= kRiskHighThreshold) return "high";
    if (score >= kRiskBoundaryThreshold) return "boundary";
    return "low";
}

const char* riskPointKindName(RiskPointKind kind) {
    switch (kind) {
        case RiskPointKind::ArrayIndex: return "array";
        case RiskPointKind::Division: return "division";
        case RiskPointKind::Dereference: return "dereference";
        case RiskPointKind::Call: return "call";
        case RiskPointKind::Goto: return "goto";
        case RiskPointKind::Alloc: return "alloc";
        case RiskPointKind::Free: return "free";
        case RiskPointKind::Autofree: return "autofree";
        case RiskPointKind::FileOpen: return "file_open";
        case RiskPointKind::FileWrite: return "file_write";
        case RiskPointKind::ProcessExec: return "process_exec";
        case RiskPointKind::Time: return "time";
        case RiskPointKind::Environment: return "env";
    }
    return "unknown";
}

bool riskPointUsesNn(RiskPointKind kind) {
    return static_cast<int>(kind) >= static_cast<int>(RiskPointKind::ArrayIndex) &&
           static_cast<int>(kind) <= static_cast<int>(RiskPointKind::Autofree);
}

bool riskKindForBuiltinCallee(const std::string& callee, RiskPointKind& kind) {
    if (callee == "sys_open" || callee == "sys_read" || callee == "sys_close" ||
        callee == "sys_file_exists" || callee == "sys_file_size") {
        kind = RiskPointKind::FileOpen;
        return true;
    }
    if (callee == "sys_write" || callee == "sys_mkdir" || callee == "sys_remove") {
        kind = RiskPointKind::FileWrite;
        return true;
    }
    if (callee == "sys_exec" || callee == "sys_spawn" || callee == "sys_wait") {
        kind = RiskPointKind::ProcessExec;
        return true;
    }
    if (callee == "sys_time" || callee == "sys_sleep") {
        kind = RiskPointKind::Time;
        return true;
    }
    if (callee == "sys_get_env" || callee == "sys_set_env" || callee == "sys_args") {
        kind = RiskPointKind::Environment;
        return true;
    }
    return false;
}

bool riskKindForStdlibCallee(const std::string& callee, RiskPointKind& kind) {
    if (callee == "read_file" || callee == "file_exists" || callee == "file_size") {
        kind = RiskPointKind::FileOpen;
        return true;
    }
    if (callee == "write_file" || callee == "make_dir" || callee == "remove_path") {
        kind = RiskPointKind::FileWrite;
        return true;
    }
    if (callee == "run_command" || callee == "execute_command" ||
        callee == "start_process" || callee == "spawn_process" ||
        callee == "wait_process") {
        kind = RiskPointKind::ProcessExec;
        return true;
    }
    if (callee == "current_time" || callee == "sleep") {
        kind = RiskPointKind::Time;
        return true;
    }
    if (callee == "get_env" || callee == "set_env") {
        kind = RiskPointKind::Environment;
        return true;
    }
    return false;
}

bool isDangerousCommand(const std::string& command, std::string& reason) {
    std::string lower;
    lower.reserve(command.size());
    for (unsigned char c : command) {
        if (c >= 'A' && c <= 'Z') lower.push_back(static_cast<char>(c - 'A' + 'a'));
        else lower.push_back(static_cast<char>(c));
    }
    auto has = [&](const char* needle) { return lower.find(needle) != std::string::npos; };
    static const char* kPatterns[] = {
        "rm -rf", "rm -fr", "rmdir /s", "rd /s", "del /f", "del /q",
        "format ", "mkfs", "shutdown", "reboot", "poweroff", "halt",
        "dd if=", "diskpart", "bcdedit", "cipher /w", "reg delete",
        "takeown", "icacls", "taskkill /f", "kill -9", "chmod 777",
        "chown ", "sudo ", "net user", "sc delete", "wmic ",
        "> /dev/sd", ">/dev/sd", "| sh", "|sh", "curl ", "wget ",
        "powershell", "cmd.exe /c", "eval ", "del *", "rm *"};
    for (const char* pattern : kPatterns) {
        if (has(pattern)) {
            reason = std::string("dangerous command pattern '") + pattern + "'";
            return true;
        }
    }
    if (has("rm ") && (has(" -r") || has(" -f"))) {
        reason = "destructive recursive/forced removal command";
        return true;
    }
    if (has("; rm") || has("&& rm") || has("& rm") || has("| rm")) {
        reason = "chained destructive command";
        return true;
    }
    return false;
}

void emitRiskNnFallback(std::ostream& out, int line, const std::string& reason) {
    out << "[nn-fallback] line " << line << ": " << reason << "; heuristic used\n";
}

std::string renderRiskReport(const std::vector<RiskPointRecord>& points,
                             RiskDebugMode debug) {
    if (points.empty()) return "(no risk points)\n";
    std::ostringstream out;
    std::size_t index = 0;
    while (index < points.size()) {
        const std::string section = points[index].section;
        std::size_t end = index + 1;
        while (end < points.size() && points[end].section == section) ++end;
        out << section << ":\n";
        std::vector<std::size_t> order;
        for (std::size_t i = index; i < end; ++i) order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [&points](std::size_t a, std::size_t b) {
            if (points[a].line != points[b].line) return points[a].line < points[b].line;
            if (points[a].col != points[b].col) return points[a].col < points[b].col;
            return points[a].text < points[b].text;
        });
        for (std::size_t i : order) {
            const RiskPointRecord& point = points[i];
            out << "  line " << point.line << ": " << point.text << " ";
            const bool nnApplicable = riskPointUsesNn(point.kind) && point.nnScore >= 0;
            if (debug == RiskDebugMode::None) {
                out << formatZone("risk=", point.finalScore, true);
            } else if (debug == RiskDebugMode::Nn) {
                if (nnApplicable) out << formatZone("nn=", point.nnScore, true);
                else out << "nn=n/a";
            } else if (debug == RiskDebugMode::Heuristic) {
                out << formatZone("heuristic=", point.heuristicScore, true);
            } else {
                out << formatZone("risk=", point.finalScore, true) << " "
                    << formatZone("heuristic=", point.heuristicScore, true) << " ";
                if (nnApplicable) out << formatZone("nn=", point.nnScore, true);
                else out << "nn=n/a";
            }
            if (!point.packageName.empty()) {
                out << " [pkg " << point.packageName << "@" << point.packageVersion;
                if (point.packageScore >= 1) {
                    out << (point.packageTrusted ? " trusted" : " untrusted")
                        << " pkg-nn=" << point.packageScore;
                } else {
                    out << " no-model";
                }
                out << "]";
            }
            out << "\n";
        }
        index = end;
    }
    return out.str();
}

int combineRiskScores(const RiskFeatures& features, int heuristicScore,
                      const RiskNnWeights& weights, std::ostream* warnings,
                      int* nnScoreOut, bool* fallbackOut) {
    RiskNnResult nn = evaluateRiskNn(features, weights);
    if (!nn.ok) {
        if (warnings != nullptr) {
            emitRiskNnFallback(*warnings, features.line, nn.reason);
        }
        if (nnScoreOut != nullptr) *nnScoreOut = heuristicScore;
        if (fallbackOut != nullptr) *fallbackOut = true;
        return heuristicScore;
    }
    if (nnScoreOut != nullptr) *nnScoreOut = nn.score;
    if (fallbackOut != nullptr) *fallbackOut = false;
    return riskFinalScore(heuristicScore, nn.score);
}

std::vector<RiskPointRecord> RiskAnalyzer::collectPoints(
    const Program& program, const std::vector<FunctionPreconditions>& preconditions) const {
    const std::map<std::string, PackageOrigin> origins = discoverPackageOrigins(program);
    RiskScanner scanner(program, preconditions, origins);
    return scanner.collect();
}

RiskAnalysisResult RiskAnalyzer::analyzeDetailed(const Program& program,
                                                 const RiskAnalysisOptions& options) const {
    PreconditionAnalyzer preconditionAnalyzer;
    const std::vector<FunctionPreconditions> preconditions =
        preconditionAnalyzer.collect(program);
    return analyzeDetailed(program, preconditions, options);
}

RiskAnalysisResult RiskAnalyzer::analyzeDetailed(
    const Program& program, const std::vector<FunctionPreconditions>& preconditions,
    const RiskAnalysisOptions& options) const {
    RiskAnalysisResult result;
    result.points = collectPoints(program, preconditions);
    RiskPackageContext localPackages;
    const RiskPackageContext* packages = options.packages;
    if (packages == nullptr) {
        std::string projectDir = ".";
        if (!program.mainSourcePath.empty()) {
            std::filesystem::path source(program.mainSourcePath);
            std::filesystem::path parent = source.parent_path();
            if (!parent.empty()) projectDir = parent.string();
        }
        localPackages = loadRiskPackageContext(program, projectDir, options.warnings);
        packages = &localPackages;
    }
    const RiskNnWeights& weights =
        options.weights != nullptr ? *options.weights : embeddedRiskNnWeights();
    std::string reason;
    const bool globalValid = validateRiskNnWeights(weights, reason);
    if (!globalValid) {
        if (options.warnings != nullptr) emitRiskNnFallback(*options.warnings, 0, reason);
        result.fallbackCount = 1;
    }
    for (auto& point : result.points) {
        if (!riskPointUsesNn(point.kind)) {
            point.nnScore = -1;
            point.finalScore = point.heuristicScore;
            continue;
        }
        int nnScore = point.heuristicScore;
        if (globalValid) {
            bool fallback = false;
            combineRiskScores(point.features, point.heuristicScore, weights,
                              options.warnings, &nnScore, &fallback);
            if (fallback) {
                ++result.fallbackCount;
            } else {
                ++result.nnEvaluated;
            }
        }
        point.nnScore = nnScore;

        int packageScore = -1;
        bool packageTrusted = false;
        if (point.kind == RiskPointKind::Call && !point.packageRoot.empty()) {
            const RiskPackageInfo* info = packages->find(point.packageRoot);
            if (info != nullptr && info->modelValid) {
                const RiskNnResult packageResult = evaluateRiskNnForFunction(
                    point.features, info->weights, point.packageFunction);
                if (packageResult.ok) {
                    packageScore = packageResult.score;
                    packageTrusted = info->trusted;
                } else if (options.warnings != nullptr &&
                           info->weights.functionBiases.find(point.packageFunction) !=
                               info->weights.functionBiases.end()) {
                    *options.warnings << "[risk-package] " << info->manifest.name << ": "
                                      << packageResult.reason << "; model ignored for line "
                                      << point.line << "\n";
                }
            }
        }
        point.packageScore = packageScore;
        point.packageTrusted = packageScore >= 1 && packageTrusted;
        point.finalScore = riskPackageFinalScore(point.heuristicScore, point.nnScore,
                                                 point.packageScore, point.packageTrusted);
    }
    result.report = renderRiskReport(result.points, options.debug);
    return result;
}

RiskAnalysisResult RiskAnalyzer::analyzeWithCached(
    const Program& program, const std::vector<FunctionPreconditions>& preconditions,
    const std::vector<RiskPointRecord>& cachedPoints,
    const RiskAnalysisOptions& options) const {
    RiskAnalysisResult result;
    const std::vector<RiskPointRecord> fresh = collectPoints(program, preconditions);
    if (fresh.size() != cachedPoints.size()) {
        result.cacheConsistent = false;
        return result;
    }
    for (std::size_t i = 0; i < fresh.size(); ++i) {
        const RiskPointRecord& cached = cachedPoints[i];
        const RiskPointRecord& current = fresh[i];
        if (cached.section != current.section || cached.kind != current.kind ||
            cached.line != current.line || cached.col != current.col ||
            cached.text != current.text ||
            cached.features.values != current.features.values ||
            cached.features.line != current.features.line ||
            cached.features.col != current.features.col ||
            cached.features.text != current.features.text ||
            cached.heuristicScore != current.heuristicScore ||
            cached.packageName != current.packageName ||
            cached.packageVersion != current.packageVersion ||
            cached.packageRoot != current.packageRoot ||
            cached.packageFunction != current.packageFunction) {
            result.cacheConsistent = false;
            return result;
        }
        if (riskPointUsesNn(current.kind)) {
            if (cached.nnScore < 1 || cached.nnScore > 10 ||
                cached.finalScore !=
                    riskPackageFinalScore(cached.heuristicScore, cached.nnScore,
                                          cached.packageScore, cached.packageTrusted)) {
                result.cacheConsistent = false;
                return result;
            }
        } else if (cached.nnScore != -1 ||
                   cached.finalScore != cached.heuristicScore ||
                   cached.packageScore != -1 || cached.packageTrusted) {
            result.cacheConsistent = false;
            return result;
        }
    }
    const RiskNnWeights& weights =
        options.weights != nullptr ? *options.weights : embeddedRiskNnWeights();
    std::string reason;
    if (!validateRiskNnWeights(weights, reason)) {
        if (options.warnings != nullptr) emitRiskNnFallback(*options.warnings, 0, reason);
        result.fallbackCount = 1;
        for (const auto& cached : cachedPoints) {
            RiskPointRecord record = cached;
            record.nnScore = riskPointUsesNn(record.kind) ? record.heuristicScore : -1;
            record.finalScore = riskPointUsesNn(record.kind)
                                    ? riskPackageFinalScore(record.heuristicScore,
                                                            record.nnScore,
                                                            record.packageScore,
                                                            record.packageTrusted)
                                    : record.heuristicScore;
            result.points.push_back(std::move(record));
        }
        result.report = renderRiskReport(result.points, options.debug);
        return result;
    }
    for (const auto& cached : cachedPoints) {
        RiskPointRecord record = cached;
        if (!riskPointUsesNn(record.kind)) {
            record.nnScore = -1;
            record.finalScore = record.heuristicScore;
            result.points.push_back(std::move(record));
            continue;
        }
        if (cached.finalScore >= kRiskBoundaryThreshold) {
            int nnScore = 0;
            bool fallback = false;
            const int finalScore =
                combineRiskScores(record.features, record.heuristicScore, weights,
                                  options.warnings, &nnScore, &fallback);
            if (fallback) {
                ++result.fallbackCount;
                record.nnScore = record.heuristicScore;
                record.finalScore = record.heuristicScore;
            } else {
                ++result.nnEvaluated;
                const int expectedFinal =
                    riskPackageFinalScore(cached.heuristicScore, nnScore,
                                          cached.packageScore, cached.packageTrusted);
                if (nnScore != cached.nnScore || expectedFinal != cached.finalScore ||
                    (cached.packageName.empty() && finalScore != expectedFinal)) {
                    result.cacheConsistent = false;
                    return result;
                }
                record.nnScore = nnScore;
                record.finalScore = expectedFinal;
            }
        } else {
            ++result.nnSkippedCached;
        }
        result.points.push_back(std::move(record));
    }
    result.report = renderRiskReport(result.points, options.debug);
    return result;
}

std::string RiskAnalyzer::analyze(const Program& program) const {
    return analyzeDetailed(program).report;
}

std::string RiskAnalyzer::analyze(
    const Program& program, const std::vector<FunctionPreconditions>& preconditions) const {
    return analyzeDetailed(program, preconditions).report;
}

}
