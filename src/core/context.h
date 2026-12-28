#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <stdexcept>
#include <QString>

namespace mygis {
class Cancelled final : public std::runtime_error {
public:
    Cancelled() : std::runtime_error("操作已取消。") {}
};
struct Task {
    std::atomic_bool stop{false};
    std::function<void(double,const QString&)> notify;
};
using TaskPtr = std::shared_ptr<Task>;
class TaskScope {
    Task* previous;
public:
    explicit TaskScope(Task* t);
    ~TaskScope();
    TaskScope(const TaskScope&) = delete;
    TaskScope& operator=(const TaskScope&) = delete;
};
bool stopped();
void progress(double value = -1, const QString& detail = {});
int reportGdal(double ratio, const char*, void*);

[[noreturn]] void problem(const QString& message, bool gdal = false);
void initializeGis(const QString& runtimeDir = {});
QString gdalVersion();
}

