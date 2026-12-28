#pragma once
#include <QString>
#include <functional>
class QWidget;
namespace mygis {
void runTask(QWidget* parent,const QString& title,const std::function<void()>& work);
bool tryTask(QWidget* parent,const QString& title,const std::function<void()>& work);
bool guard(QWidget* parent,const std::function<void()>& action);
}
