#include "core/output.h"
#include "core/context.h"
#include <QFile>
#include <QFileInfo>

namespace mygis {
NewDataset::NewDataset(const QString& target)
    : destination(QFileInfo(target).absoluteDir()), filename(QFileInfo(target).fileName()),
      temporary(destination.filePath(".mygis-XXXXXX")) {
    if (filename.isEmpty() || filename == "." || filename == ".." || filename.contains(':'))
        problem("请指定有效的输出文件名。");
    if (QFileInfo::exists(target)) problem("为保护原数据，不能覆盖已有文件。请选择新名称。\n" + target);
    if (!temporary.isValid()) problem("无法创建临时目录。请检查输出目录和写入权限。");
}
QString NewDataset::path() const { return temporary.filePath(filename); }
QString NewDataset::folder() const { return temporary.path(); }
QStringList NewDataset::commit() {
    progress();
    QDir stage(temporary.path());
    if (!QFileInfo(path()).isFile() || !QFileInfo(path()).size())
        problem("目标数据未写入，请检查磁盘空间和输出格式。");
    const auto names = stage.entryList(QDir::Files | QDir::Hidden | QDir::NoSymLinks);
    for (const auto& n : names)
        if (destination.exists(n)) problem("目标目录中有同名配套文件，已保留原文件。请换一个名称。\n"+n);
    QStringList output;
    // Publish the main file last so an incomplete dataset is never offered for loading.
    auto order = names;
    order.removeAll(filename);
    order.append(filename);
    for (const auto& n : order) {
        const auto target = destination.absoluteFilePath(n);
        if (!QFile::rename(stage.filePath(n), target)) {
            for (const auto& created : output)
                QFile::rename(created,stage.filePath(QFileInfo(created).fileName()));
            problem("无法完成导出，请确认目录可写并检查文件是否被占用。\n"+n);
        }
        output.append(target);
    }
    return output;
}
}

