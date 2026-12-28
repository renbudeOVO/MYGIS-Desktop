#pragma once
#include <QString>
#include <vector>
namespace mygis {
// Whitelisted arithmetic only. Compiled once per job and evaluated once per pixel.
// No scripting engine, external commands, variable lookup or access to data sources.
class Formula {
public:
    explicit Formula(QString source);
    double evaluate(double a,double b) const noexcept;
    bool needsB() const { return usesB; }
private:
    enum Op { A,B,Constant,Add,Sub,Mul,Div,Pow,Neg,Less,Greater,Le,Ge,Eq,Ne,Abs,Sqrt,Log,Exp,Min,Max,If };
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

