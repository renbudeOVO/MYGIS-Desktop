#include "ui/jobs.h"
#include "core/context.h"
#include "ui/widgets.h"
#include <QDialog>
#include <QProgressBar>
#include <QFutureWatcher>
#include <QSemaphore>
#include <QElapsedTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <exception>

namespace mygis {
namespace {
class ProgressDialog final : public QDialog {
    Task& task;
    QLabel* status;
    QProgressBar* progress;
    QPushButton* stop;
public:
    ProgressDialog(QWidget* parent,Task& t,const QString& title):QDialog(parent),task(t) {
        setWindowTitle("MYGIS");setMinimumWidth(390);setWindowModality(Qt::ApplicationModal);
        auto* l=column(this,22,15);
        l->addWidget(text(title,"heading"));
        status=text("正在准备数据…","muted",true);
        l->addWidget(status);
        progress=new QProgressBar;progress->setTextVisible(false);
        progress->setRange(0,0);l->addWidget(progress);
        stop=button("取消操作");l->addWidget(stop,0,Qt::AlignRight);
        connect(stop,&QPushButton::clicked,this,&ProgressDialog::reject);
    }
    void report(double value,const QString& label) {
        if(task.stop) return;
        if(value>=0) {
            progress->setRange(0,1000);
            progress->setValue(int(std::clamp(value,0.,1.)*1000));
        }
        if (!label.isEmpty()) status->setText(label);
    }
    void reject() override {
        task.stop=true;stop->setEnabled(false);
        status->setText("正在结束当前步骤并清理临时文件…");
    }
};
}
void runTask(QWidget* parent,const QString& title,const std::function<void()>& work) {
    Task task;
    ProgressDialog dialog(parent,task,title);
    QElapsedTimer clock;clock.start();
    std::exception_ptr error;
    QSemaphore completed;
    task.notify=[&](double value,const QString& label) {
        if (clock.elapsed()<60 && value!=1.) return;
        clock.restart();
        QMetaObject::invokeMethod(&dialog,[&dialog,value,label]{dialog.report(value,label);},Qt::QueuedConnection);
    };
    auto job=QtConcurrent::run([&] {
        TaskScope scope(&task);
        try {work();} catch(...) {error=std::current_exception();}
        completed.release();
    });
    if(!completed.tryAcquire(1,80)) {
        QFutureWatcher<void> watcher;
        QObject::connect(&watcher,&QFutureWatcher<void>::finished,&dialog,&QDialog::accept);
        watcher.setFuture(job);
        dialog.exec();
    }
    job.waitForFinished();
    if (error) std::rethrow_exception(error);
}
bool guard(QWidget* parent,const std::function<void()>& action) {
    try {action();return true;}
    catch(const Cancelled&) {return false;}
    catch(const std::exception& ex) {warn(parent,QString::fromUtf8(ex.what()));return false;}
}
bool tryTask(QWidget* parent,const QString& title,const std::function<void()>& work) {
    return guard(parent,[&]{runTask(parent,title,work);});
}
}
