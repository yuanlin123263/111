#include "AppManager.h"

AppManager& AppManager::instance() {
    static AppManager inst;
    return inst;
}
