#include "precondition.hpp"

#include <algorithm>
#include <iomanip>
#include <set>
#include <sstream>

namespace raha {

namespace {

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
        for (size_t i = 0; i < e->elements.size(); ++i) {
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
        for (size_t i = 0; i < e->args.size(); ++i) {
            if (i) s += ", ";
            s += exprText(*e->args[i]);
        }
        s += ")";
        return s;
    }
    return "?";
}

bool containsParam(const Expr& expr, const std::set<std::string>& active) {
    if (auto* e = dynamic_cast<const VarExpr*>(&expr)) {
        return active.count(e->name) != 0;
    }
    if (auto* e = dynamic_cast<const ArrayLitExpr*>(&expr)) {
        for (const auto& element : e->elements) {
            if (containsParam(*element, active)) return true;
        }
        return false;
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        return containsParam(*e->operand, active);
    }
    if (auto* e = dynamic_cast<const AddressOfExpr*>(&expr)) {
        return containsParam(*e->operand, active);
    }
    if (auto* e = dynamic_cast<const DerefExpr*>(&expr)) {
        return containsParam(*e->operand, active);
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        return containsParam(*e->left, active) || containsParam(*e->right, active);
    }
    if (auto* e = dynamic_cast<const IndexExpr*>(&expr)) {
        return containsParam(*e->target, active) || containsParam(*e->index, active);
    }
    if (auto* e = dynamic_cast<const MemberExpr*>(&expr)) {
        return containsParam(*e->object, active);
    }
    if (auto* e = dynamic_cast<const CallExpr*>(&expr)) {
        if (containsParam(*e->calleeExpr, active)) return true;
        for (const auto& arg : e->args) {
            if (containsParam(*arg, active)) return true;
        }
        return false;
    }
    return false;
}

const VarExpr* activeParamVar(const Expr& expr, const std::set<std::string>& active) {
    auto* var = dynamic_cast<const VarExpr*>(&expr);
    if (var != nullptr && active.count(var->name) != 0) return var;
    return nullptr;
}

bool isPureEntryExpr(const Expr& expr, const std::set<std::string>& active) {
    if (dynamic_cast<const IntLitExpr*>(&expr) != nullptr) return true;
    if (dynamic_cast<const FloatLitExpr*>(&expr) != nullptr) return true;
    if (dynamic_cast<const BoolLitExpr*>(&expr) != nullptr) return true;
    if (dynamic_cast<const StringLitExpr*>(&expr) != nullptr) return true;
    if (auto* e = dynamic_cast<const VarExpr*>(&expr)) {
        return active.count(e->name) != 0;
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        return isPureEntryExpr(*e->operand, active);
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        return isPureEntryExpr(*e->left, active) && isPureEntryExpr(*e->right, active);
    }
    return false;
}

class FunctionCollector {
public:
    explicit FunctionCollector(const FuncDeclStmt& function) : function_(function) {
        for (const auto& param : function.params) {
            params_.insert(param.name);
            if (param.hasType && param.type == DeclaredTypeKind::Array) {
                knownArrays_.insert(param.name);
            }
        }
        bool changed = true;
        while (changed) {
            const size_t before = knownArrays_.size();
            collectKnownArrays(*function.body);
            changed = knownArrays_.size() != before;
        }
    }

    FunctionPreconditions run() {
        scanStmt(*function_.body, params_);

        std::sort(items_.begin(), items_.end(),
                  [](const PreconditionRequirement& a, const PreconditionRequirement& b) {
                      if (a.kind != b.kind) {
                          return static_cast<int>(a.kind) < static_cast<int>(b.kind);
                      }
                      if (a.text != b.text) return a.text < b.text;
                      return a.entryCheckable > b.entryCheckable;
                  });
        items_.erase(std::unique(items_.begin(), items_.end(),
                                 [](const PreconditionRequirement& a,
                                    const PreconditionRequirement& b) {
                                     return a.kind == b.kind && a.text == b.text;
                                 }),
                     items_.end());

        FunctionPreconditions report;
        report.functionName = function_.name;
        for (const auto& param : function_.params) report.parameters.push_back(param.name);
        for (const auto& item : items_) report.requirements.push_back(item);
        return report;
    }

private:
    const FuncDeclStmt& function_;
    std::set<std::string> params_;
    std::set<std::string> knownArrays_;
    std::vector<PreconditionRequirement> items_;

    void add(const PreconditionRequirement& item) {
        items_.push_back(item);
    }

    void collectKnownArrays(const Stmt& stmt) {
        if (auto* block = dynamic_cast<const Block*>(&stmt)) {
            for (const auto& child : block->statements) collectKnownArrays(*child);
            return;
        }
        if (auto* decl = dynamic_cast<const TypedDeclStmt*>(&stmt)) {
            if (decl->type == DeclaredTypeKind::Array) knownArrays_.insert(decl->name);
            return;
        }
        if (auto* assign = dynamic_cast<const AssignStmt*>(&stmt)) {
            auto* target = dynamic_cast<const VarExpr*>(assign->target.get());
            if (target != nullptr && assign->value) {
                auto* valueVar = dynamic_cast<const VarExpr*>(assign->value.get());
                if (dynamic_cast<const ArrayLitExpr*>(assign->value.get()) != nullptr ||
                    (valueVar != nullptr && knownArrays_.count(valueVar->name) != 0)) {
                    knownArrays_.insert(target->name);
                }
            }
            return;
        }
        if (auto* s = dynamic_cast<const IfStmt*>(&stmt)) {
            collectKnownArrays(*s->thenBlock);
            if (s->elseBranch) collectKnownArrays(*s->elseBranch);
            return;
        }
        if (auto* s = dynamic_cast<const WhileStmt*>(&stmt)) {
            collectKnownArrays(*s->body);
            return;
        }
        if (auto* s = dynamic_cast<const ForCStmt*>(&stmt)) {
            collectKnownArrays(*s->body);
            return;
        }
        if (auto* s = dynamic_cast<const ForInStmt*>(&stmt)) {
            collectKnownArrays(*s->body);
            return;
        }
        if (auto* s = dynamic_cast<const ForOfStmt*>(&stmt)) {
            collectKnownArrays(*s->body);
            return;
        }
    }

    void scanStmt(const Stmt& stmt, std::set<std::string>& active) {
        if (auto* block = dynamic_cast<const Block*>(&stmt)) {
            std::set<std::string> inner = active;
            for (const auto& child : block->statements) scanStmt(*child, inner);
            return;
        }
        if (auto* s = dynamic_cast<const AssignStmt*>(&stmt)) {
            if (s->target) scanExpr(*s->target, active);
            if (s->value) scanExpr(*s->value, active);
            if (s->kind == AssignKind::Declare) {
                if (auto* target = dynamic_cast<const VarExpr*>(s->target.get())) {
                    active.erase(target->name);
                }
            }
            return;
        }
        if (auto* s = dynamic_cast<const TypedDeclStmt*>(&stmt)) {
            scanExpr(*s->init, active);
            active.erase(s->name);
            return;
        }
        if (auto* s = dynamic_cast<const AutofreeDeclStmt*>(&stmt)) {
            if (s->init) scanExpr(*s->init, active);
            active.erase(s->name);
            return;
        }
        if (auto* s = dynamic_cast<const IfStmt*>(&stmt)) {
            scanExpr(*s->cond, active);
            scanStmt(*s->thenBlock, active);
            if (s->elseBranch) scanStmt(*s->elseBranch, active);
            return;
        }
        if (auto* s = dynamic_cast<const WhileStmt*>(&stmt)) {
            scanExpr(*s->cond, active);
            scanLoopCondition(*s->cond, active);
            scanStmt(*s->body, active);
            return;
        }
        if (auto* s = dynamic_cast<const ForCStmt*>(&stmt)) {
            scanExpr(*s->init, active);
            std::set<std::string> loopActive = active;
            loopActive.erase(s->var);
            scanExpr(*s->cond, loopActive);
            scanLoopCondition(*s->cond, loopActive);
            scanExpr(*s->update, loopActive);
            scanStmt(*s->body, loopActive);
            return;
        }
        if (auto* s = dynamic_cast<const ForInStmt*>(&stmt)) {
            scanExpr(*s->collection, active);
            if (s->rangeEnd) scanExpr(*s->rangeEnd, active);
            std::set<std::string> loopActive = active;
            loopActive.erase(s->var);
            scanStmt(*s->body, loopActive);
            return;
        }
        if (auto* s = dynamic_cast<const ForOfStmt*>(&stmt)) {
            scanExpr(*s->collection, active);
            std::set<std::string> loopActive = active;
            loopActive.erase(s->var);
            scanStmt(*s->body, loopActive);
            return;
        }
        if (auto* s = dynamic_cast<const ReturnStmt*>(&stmt)) {
            if (s->value) scanExpr(*s->value, active);
            return;
        }
        if (auto* s = dynamic_cast<const ExprStmt*>(&stmt)) {
            scanExpr(*s->expr, active);
            return;
        }
    }

    void scanExpr(const Expr& expr, const std::set<std::string>& active) {
        if (auto* e = dynamic_cast<const ArrayLitExpr*>(&expr)) {
            for (const auto& element : e->elements) scanExpr(*element, active);
            return;
        }
        if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
            scanExpr(*e->operand, active);
            return;
        }
        if (auto* e = dynamic_cast<const AddressOfExpr*>(&expr)) {
            scanExpr(*e->operand, active);
            return;
        }
        if (auto* e = dynamic_cast<const DerefExpr*>(&expr)) {
            handleDeref(*e, active);
            scanExpr(*e->operand, active);
            return;
        }
        if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
            scanExpr(*e->left, active);
            scanExpr(*e->right, active);
            if ((e->op == BinaryOp::Div || e->op == BinaryOp::Mod) &&
                containsParam(*e->right, active)) {
                PreconditionRequirement item;
                item.kind = PreconditionKind::NonZero;
                item.text = exprText(*e->right) + " != 0";
                item.expression = e->right.get();
                item.expressionLine = e->right->line;
                item.expressionCol = e->right->col;
                item.entryCheckable = isPureEntryExpr(*e->right, active);
                add(item);
            }
            return;
        }
        if (auto* e = dynamic_cast<const IndexExpr*>(&expr)) {
            scanExpr(*e->target, active);
            scanExpr(*e->index, active);
            handleIndex(*e, active);
            return;
        }
        if (auto* e = dynamic_cast<const MemberExpr*>(&expr)) {
            scanExpr(*e->object, active);
            return;
        }
        if (auto* e = dynamic_cast<const CallExpr*>(&expr)) {
            if (e->calleeExpr) scanExpr(*e->calleeExpr, active);
            for (const auto& arg : e->args) scanExpr(*arg, active);
            return;
        }
    }

    void handleDeref(const DerefExpr& expr, const std::set<std::string>& active) {
        if (auto* var = activeParamVar(*expr.operand, active)) {
            PreconditionRequirement item;
            item.kind = PreconditionKind::NonNull;
            item.text = var->name + " != null";
            item.parameter = var->name;
            item.entryCheckable = true;
            add(item);
        }
    }

    void handleIndex(const IndexExpr& expr, const std::set<std::string>& active) {
        if (!containsParam(*expr.index, active)) return;
        const std::string indexText = exprText(*expr.index);
        PreconditionRequirement item;
        item.kind = PreconditionKind::IndexBounds;
        item.expression = expr.index.get();
        item.expressionLine = expr.index->line;
        item.expressionCol = expr.index->col;
        std::string upper;
        if (auto* base = dynamic_cast<const VarExpr*>(expr.target.get())) {
            if (active.count(base->name) != 0 || knownArrays_.count(base->name) != 0) {
                upper = "len(" + base->name + ")";
                item.upperKind = PreconditionUpperKind::Variable;
                item.upperName = base->name;
            }
        } else if (auto* literal = dynamic_cast<const ArrayLitExpr*>(expr.target.get())) {
            upper = std::to_string(literal->elements.size());
            item.upperKind = PreconditionUpperKind::Literal;
            item.upperLength = literal->elements.size();
        }
        item.text = "0 <= " + indexText;
        if (!upper.empty()) {
            item.text += " < " + upper;
        } else {
            item.text += " (upper bound unknown)";
        }
        item.entryCheckable = isPureEntryExpr(*expr.index, active);
        if (item.upperKind == PreconditionUpperKind::Variable) {
            item.entryCheckable =
                item.entryCheckable && active.count(item.upperName) != 0;
        }
        add(item);
    }

    void addLoopLowerBound(const VarExpr& var) {
        PreconditionRequirement item;
        item.kind = PreconditionKind::LoopLowerBound;
        item.text = var.name + " >= 0";
        item.parameter = var.name;
        item.entryCheckable = true;
        add(item);
    }

    void scanLoopCondition(const Expr& expr, const std::set<std::string>& active) {
        auto* binary = dynamic_cast<const BinaryExpr*>(&expr);
        if (binary == nullptr) return;
        if (binary->op == BinaryOp::And) {
            scanLoopCondition(*binary->left, active);
            scanLoopCondition(*binary->right, active);
            return;
        }
        if (binary->op == BinaryOp::Or) return;

        const VarExpr* leftParam = activeParamVar(*binary->left, active);
        const VarExpr* rightParam = activeParamVar(*binary->right, active);

        if (binary->op == BinaryOp::Lt || binary->op == BinaryOp::Le) {
            if (leftParam != nullptr) {
                addLoopLowerBound(*leftParam);
            } else if (rightParam != nullptr) {
                addLoopLowerBound(*rightParam);
            }
            return;
        }
        if (binary->op == BinaryOp::Gt || binary->op == BinaryOp::Ge) {
            if (rightParam != nullptr) {
                addLoopLowerBound(*rightParam);
            } else if (leftParam != nullptr) {
                addLoopLowerBound(*leftParam);
            }
        }
    }
};

}

std::vector<FunctionPreconditions> PreconditionAnalyzer::collect(const Program& program) const {
    std::vector<FunctionPreconditions> reports;
    for (const auto& stmt : program.statements) {
        if (auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get())) {
            if (fn->trustedStdlib) continue;
            FunctionCollector collector(*fn);
            reports.push_back(collector.run());
        }
    }
    return reports;
}

std::string PreconditionAnalyzer::analyze(const Program& program) const {
    const std::vector<FunctionPreconditions> reports = collect(program);
    std::string out;
    for (const auto& report : reports) {
        out += "function " + report.functionName + "(";
        for (size_t i = 0; i < report.parameters.size(); ++i) {
            if (i) out += ", ";
            out += report.parameters[i];
        }
        out += "):\n";
        if (report.requirements.empty()) {
            out += "  (no preconditions)\n";
        } else {
            for (const auto& requirement : report.requirements) {
                out += "  requires " + requirement.text + "\n";
                if (!requirement.entryCheckable) {
                    out += "  note: entry check deferred to operation guard for '" +
                           requirement.text + "'\n";
                }
            }
        }
    }
    return out;
}

}
