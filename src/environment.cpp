#include "environment.hpp"

namespace raha {

Environment::Environment(ScopeKind k, std::shared_ptr<Environment> p)
    : kind(k), parent(std::move(p)) {}

Symbol* Environment::find(const std::string& name) {
    for (Environment* env = this; env != nullptr; env = env->parent.get()) {
        auto it = env->symbols.find(name);
        if (it != env->symbols.end()) return &it->second;
    }
    return nullptr;
}

const Symbol* Environment::find(const std::string& name) const {
    for (const Environment* env = this; env != nullptr; env = env->parent.get()) {
        auto it = env->symbols.find(name);
        if (it != env->symbols.end()) return &it->second;
    }
    return nullptr;
}

Symbol* Environment::findLocal(const std::string& name) {
    auto it = symbols.find(name);
    if (it == symbols.end()) return nullptr;
    return &it->second;
}

Environment* Environment::sharedTarget() {
    Environment* env = this;
    while (env->kind == ScopeKind::Block && env->parent) env = env->parent.get();
    return env;
}

}
