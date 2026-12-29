#include "ast.hpp"

#include <sstream>

namespace raha {

namespace {
std::string pad(int n) { return std::string(static_cast<size_t>(n) * 2, ' '); }
std::string loc(int line) { return " (line " + std::to_string(line) + ")"; }
std::string boolStr(bool v) { return v ? "true" : "false"; }
std::string quoteString(const std::string& value) {
    std::string out = "\"";
    static const char* hex = "0123456789abcdef";
    for (unsigned char c : value) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20 || c == 0x7f) {
                    out += "\\x";
                    out.push_back(hex[(c >> 4) & 0x0f]);
                    out.push_back(hex[c & 0x0f]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
    return out;
}
}

const char* binaryOpName(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::Mod: return "%";
        case BinaryOp::Eq: return "==";
        case BinaryOp::Ne: return "!=";
        case BinaryOp::Lt: return "<";
        case BinaryOp::Gt: return ">";
        case BinaryOp::Le: return "<=";
        case BinaryOp::Ge: return ">=";
        case BinaryOp::And: return "and";
        case BinaryOp::Or: return "or";
    }
    return "?";
}

const char* unaryOpName(UnaryOp op) {
    switch (op) {
        case UnaryOp::Neg: return "-";
        case UnaryOp::Not: return "not";
    }
    return "?";
}

Expr::~Expr() = default;
Stmt::~Stmt() = default;

std::string IntLitExpr::dump(int indent) const {
    return pad(indent) + "Int " + std::to_string(value) + loc(line) + "\n";
}
std::string FloatLitExpr::dump(int indent) const {
    std::ostringstream os;
    os << pad(indent) << "Float " << value << loc(line) << "\n";
    return os.str();
}
std::string BoolLitExpr::dump(int indent) const {
    return pad(indent) + "Bool " + boolStr(value) + loc(line) + "\n";
}
std::string StringLitExpr::dump(int indent) const {
    return pad(indent) + "String " + quoteString(value) + loc(line) + "\n";
}
std::string VarExpr::dump(int indent) const {
    return pad(indent) + "Var " + name + loc(line) + "\n";
}
std::string ArrayLitExpr::dump(int indent) const {
    std::string s = pad(indent) + "ArrayLit" + loc(line) + "\n";
    for (const auto& e : elements) s += e->dump(indent + 1);
    return s;
}
std::string UnaryExpr::dump(int indent) const {
    std::string s = pad(indent) + "Unary \"" + unaryOpName(op) + "\"" + loc(line) + "\n";
    s += operand->dump(indent + 1);
    return s;
}
std::string AddressOfExpr::dump(int indent) const {
    std::string s = pad(indent) + "AddressOf" + loc(line) + "\n";
    s += operand->dump(indent + 1);
    return s;
}
std::string DerefExpr::dump(int indent) const {
    std::string s = pad(indent) + "Deref" + loc(line) + "\n";
    s += operand->dump(indent + 1);
    return s;
}
std::string BinaryExpr::dump(int indent) const {
    std::string s = pad(indent) + "Binary \"" + binaryOpName(op) + "\"" + loc(line) + "\n";
    s += left->dump(indent + 1);
    s += right->dump(indent + 1);
    return s;
}
std::string IndexExpr::dump(int indent) const {
    std::string s = pad(indent) + "Index" + loc(line) + "\n";
    s += target->dump(indent + 1);
    s += index->dump(indent + 1);
    return s;
}
std::string MemberExpr::dump(int indent) const {
    std::string s = pad(indent) + "Member \"" + name + "\"" + loc(line) + "\n";
    s += object->dump(indent + 1);
    return s;
}

std::string CallExpr::dump(int indent) const {
    std::string s = pad(indent) + "Call " + (callee.empty() ? "<expr>" : callee) + loc(line) + "\n";
    if (calleeExpr) s += calleeExpr->dump(indent + 1);
    for (const auto& a : args) s += a->dump(indent + 1);
    return s;
}

std::string Block::dump(int indent) const {
    std::string s = pad(indent) + "Block [" +
                    (style == BlockStyle::Brace ? "brace" : "indent") + "]" + loc(line) + "\n";
    for (const auto& st : statements) s += st->dump(indent + 1);
    return s;
}

std::string AssignStmt::dump(int indent) const {
    std::string label;
    switch (kind) {
        case AssignKind::Assign: label = "Assign \"=\""; break;
        case AssignKind::AddAssign: label = "AddAssign \"+=\""; break;
        case AssignKind::Declare: label = "Declare \":=\""; break;
        case AssignKind::SharedAssign: label = "SharedAssign \"=\""; break;
        case AssignKind::SharedDeclare: label = "SharedDeclare \":=\""; break;
        case AssignKind::SharedUninitialized: label = "SharedUninitialized"; break;
    }
    std::string s = pad(indent) + label;
    if (auto* var = dynamic_cast<VarExpr*>(target.get())) {
        s += " " + var->name + loc(line) + "\n";
    } else {
        s += loc(line) + "\n";
        s += "target:\n";
        s += target->dump(indent + 1);
    }
    if (value) s += value->dump(indent + 1);
    return s;
}

std::string TypedDeclStmt::dump(int indent) const {
    std::string typeText;
    if (type == DeclaredTypeKind::Ptr && pointerDepth > 0) {
        for (int i = 0; i < pointerDepth; ++i) {
            if (i) typeText += " ";
            typeText += "ptr";
        }
    } else {
        typeText = declaredTypeName(type);
    }
    std::string s = pad(indent) + "TypedDecl " + (fixed ? "[fixed] " : "") +
                    typeText + " " + name + loc(line) + "\n";
    s += init->dump(indent + 1);
    return s;
}

std::string IfStmt::dump(int indent) const {
    std::string s = pad(indent) + "If" + loc(line) + "\n";
    s += "cond:\n" + cond->dump(indent + 1);
    s += "then:\n" + thenBlock->dump(indent + 1);
    if (elseBranch) {
        s += "else:\n" + elseBranch->dump(indent + 1);
    }
    return s;
}

std::string WhileStmt::dump(int indent) const {
    std::string s = pad(indent) + "While" + loc(line) + "\n";
    s += "cond:\n" + cond->dump(indent + 1);
    s += "body:\n" + body->dump(indent + 1);
    return s;
}

std::string ForCStmt::dump(int indent) const {
    std::string s = pad(indent) + "ForC " + var + " ; " + updateVar + loc(line) + "\n";
    s += "init:\n" + init->dump(indent + 1);
    s += "cond:\n" + cond->dump(indent + 1);
    s += "update:\n" + update->dump(indent + 1);
    s += "body:\n" + body->dump(indent + 1);
    return s;
}

std::string ForInStmt::dump(int indent) const {
    std::string s = pad(indent) + (isRange() ? "ForIn [range] " : "ForIn [index] ") + var +
                    loc(line) + "\n";
    s += "iterable:\n" + collection->dump(indent + 1);
    if (rangeEnd) s += "end:\n" + rangeEnd->dump(indent + 1);
    s += "body:\n" + body->dump(indent + 1);
    return s;
}

std::string ForOfStmt::dump(int indent) const {
    std::string s = pad(indent) + (viaForeach ? "Foreach " : "ForOf ") + var + loc(line) + "\n";
    s += "iterable:\n" + collection->dump(indent + 1);
    s += "body:\n" + body->dump(indent + 1);
    return s;
}

std::string FuncDeclStmt::dump(int indent) const {
    std::string s = pad(indent) + "Function " + name + "(";
    for (size_t i = 0; i < params.size(); ++i) {
        if (i) s += ", ";
        const Param& p = params[i];
        if (p.hasType) {
            if (p.fixed) s += "fixed ";
            if (p.type == DeclaredTypeKind::Ptr && p.pointerDepth > 0) {
                for (int j = 0; j < p.pointerDepth; ++j) {
                    if (j) s += " ";
                    s += "ptr";
                }
            } else {
                s += declaredTypeName(p.type);
            }
            s += " ";
        }
        s += p.name;
    }
    s += ")" + loc(line) + "\n";
    s += body->dump(indent + 1);
    return s;
}

std::string ReturnStmt::dump(int indent) const {
    std::string s = pad(indent) + "Return" + loc(line) + "\n";
    if (value) s += value->dump(indent + 1);
    return s;
}

std::string ExprStmt::dump(int indent) const {
    return pad(indent) + "ExprStmt" + loc(line) + "\n" + expr->dump(indent + 1);
}

std::string LabelStmt::dump(int indent) const {
    return pad(indent) + "Label \"" + name + "\"" + loc(line) + "\n";
}

std::string GotoStmt::dump(int indent) const {
    return pad(indent) + "Goto \"" + name + "\"" + loc(line) + "\n";
}

std::string StartPointDecl::dump(int indent) const {
    return pad(indent) + "StartPoint \"" + name + "\"" + loc(line) + "\n";
}

std::string AutofreeDeclStmt::dump(int indent) const {
    std::string s = pad(indent) + "Autofree " + name + loc(line) + "\n";
    if (init) s += init->dump(indent + 1);
    return s;
}

std::string AccessibleMemoryDecl::dump(int indent) const {
    return pad(indent) + "AccessibleMemory " + boolStr(value) + loc(line) + "\n";
}

std::string SysAccessDecl::dump(int indent) const {
    return pad(indent) + "SysAccess " + boolStr(value) + loc(line) + "\n";
}

std::string ImportStmt::dump(int indent) const {
    std::string s = pad(indent) + (isPath ? "ImportPath \"" : "ImportModule ") + target + "\"";
    if (!alias.empty()) s += " as " + alias;
    s += loc(line) + "\n";
    return s;
}

std::string Program::dump() const {
    std::string s = "Program\n";
    for (const auto& st : statements) s += st->dump(1);
    return s;
}

std::string Program::startPointName() const {
    for (const auto& st : statements) {
        if (auto* sp = dynamic_cast<const StartPointDecl*>(st.get())) return sp->name;
    }
    return {};
}

}
