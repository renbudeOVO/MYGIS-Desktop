#pragma once
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QFrame>
#include <QBoxLayout>
#include <QComboBox>

namespace mygis {
void theme();
QIcon icon(const QString& name,const QString& color="#334d57");
QLabel* text(const QString& title,const char* role="",bool wrap=false);
QLabel* glyph(const QString& name,const QString& color="#08796e",int size=18);
QPushButton* button(const QString& title,const QString& glyphName={},const char* role="");
QToolButton* tool(const QString& name,const QString& title,const QString& tip={},const char* role="tool");
QFrame* divider(bool vertical=false);
QHBoxLayout* row(QWidget* host=nullptr,int margin=0,int gap=6);
QVBoxLayout* column(QWidget* host=nullptr,int margin=0,int gap=8);
QWidget* panel(const char* role="panel");
void choose(QComboBox* box,const QVariant& data);
void warn(QWidget* parent,const QString& message,const QString& title="操作未完成");
bool confirm(QWidget* parent,const QString& title,const QString& message,const QString& yes="继续");
QString suggestFile(const QString& stem,const QString& extension,const QString& folder={});
QString newFile(QWidget* host,const QString& caption,const QString& suggestion,const QString& filters);
}
