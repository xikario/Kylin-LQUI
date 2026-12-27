#pragma once
#include <QObject>
#include <QVariant>
#include <QWidget>
#include <dlfcn.h>

namespace LquiTaskButtonAbi {

inline void *resolveNativeSymbol(QObject *object, const char *name) {
    if (void *symbol = dlsym(RTLD_DEFAULT, name)) return symbol;
    Dl_info info{};
    if (!object || !dladdr(object->metaObject(), &info) || !info.dli_fname) return nullptr;
    void *module = dlopen(info.dli_fname, RTLD_LAZY | RTLD_NOLOAD);
    if (!module) return nullptr;
    void *symbol = dlsym(module, name);
    dlclose(module);
    return symbol;
}

// Kylin V10 returns QVariant by value. Kylin V11 returns const QVariant& via
// WindowProxy::getId(). Both share the exact mangled symbol name, so detect
// the host ABI before calling _ZNK14UKUITaskButton8windowIdEv.
inline qulonglong windowId(const QWidget *button, bool *ok = nullptr) {
    if (ok) *ok = false;
    if (!button) return 0;
    void *symbol = resolveNativeSymbol(const_cast<QWidget *>(button), "_ZNK14UKUITaskButton8windowIdEv");
    if (!symbol) return 0;
    static int abi = 0;
    if (!abi) {
        abi = 1;
        Dl_info info{};
        if (dladdr(symbol, &info) && info.dli_fname) {
            void *module = dlopen(info.dli_fname, RTLD_LAZY | RTLD_NOLOAD);
            if (!module) module = dlopen(info.dli_fname, RTLD_LAZY | RTLD_LOCAL);
            if (module) {
                if (dlsym(module, "_ZNK11WindowProxy5getIdEv")) abi = 2;
                dlclose(module);
            }
        }
        if (abi == 1 && dlsym(RTLD_DEFAULT, "_ZNK11WindowProxy5getIdEv")) abi = 2;
    }
    if (abi == 2) {
        const auto *id = reinterpret_cast<const QVariant *(*)(const QWidget *)>(symbol)(button);
        return id ? id->toULongLong(ok) : 0;
    }
    return reinterpret_cast<QVariant (*)(const QWidget *)>(symbol)(button).toULongLong(ok);
}

} // namespace LquiTaskButtonAbi
