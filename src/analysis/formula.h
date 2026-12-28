#pragma once
#include <QString>
#include <QStringList>
#include <span>
#include <vector>
namespace mygis {
// Whitelisted arithmetic only. Compiled once per job and evaluated once per pixel.
// No scripting engine, external commands, variable lookup or access to data sources.
class Formula {
public:
    enum class Mode { Raster, Attributes };
    explicit Formula(QString source, Mode mode=Mode::Raster);
    const QStringList& fields() const { return names; }
    double evaluate(std::span<const double> values) const noexcept;
    double evaluate(double a,double b) const noexcept;
    bool needsB() const { return usesB; }
private:
    Mode mode;
    QStringList names;
    enum Op { A,B,Variable,Constant,Add,Sub,Mul,Div,Pow,Neg,Less,Greater,Le,Ge,Eq,Ne,Abs,Sqrt,Log,Exp,Round,Floor,Ceil,Min,Max,If,Coalesce,IsNull };
    struct Instr { Op code; double number=0; };
    std::vector<Instr> program;
    bool usesB=false;
    QString input;
    int at=0;
    void expression(int precedence=0);
    void atom();
    bool accept(const QString& token);
    void require(const QString& token);
    [[noreturn]] void error(const QString& text) const;
};
}
