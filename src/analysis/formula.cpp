#include "analysis/formula.h"
#include "core/context.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <QRegularExpression>

namespace mygis {
Formula::Formula(QString source, Mode scope) : mode(scope),input(source.trimmed()) {
    if (input.size()>256) error("公式最多 256 个字符。");
    bool quoted=false;
    for(int i=0;i<input.size();++i) {
        auto ch=input.at(i);
        if(quoted&&ch==']'&&i+1<input.size()&&input.at(i+1)==']'){++i;continue;}
        if(ch=='[')quoted=true;
        if(ch==']')quoted=false;
        if(quoted)continue;
        int im=int(QString("（），×÷").indexOf(ch));
        input[i]=im==-1?ch.toLower():QString("(),*/").at(im);
    }
    expression();
    accept("");
    if (at!=input.size()) error("无法识别的文本。请检查乘号和括号。");
    int stack=0;
    for(const auto& p:program) {
        if (p.code==A||p.code==B||p.code==Variable||p.code==Constant) ++stack;
        else if (p.code==If) stack-=2;
        else if (p.code!=Neg && p.code!=Abs && p.code!=Sqrt && p.code!=Log && p.code!=Exp && p.code!=Round && p.code!=Floor && p.code!=Ceil && p.code!=IsNull) --stack;
        if (stack<1 || stack>64) error("公式嵌套过深或表达式不完整。");
    }
    if (stack!=1) error("公式不完整。");
}

[[noreturn]] void Formula::error(const QString& text) const {
    problem(QString("公式第 %1 个字符附近有误。%2").arg(at+1).arg(text));
}
bool Formula::accept(const QString& token) {
    while (at<input.size() && input[at].isSpace()) ++at;
    if (!QStringView(input).mid(at).startsWith(token)) return false;
    at+=int(token.size());
    return true;
}
void Formula::require(const QString& token) {
    if(!accept(token)) error("这里需要 "+token+"。");
}
void Formula::atom() {
    if (accept("(")) {expression();require(")");return;}
    if (accept("+")) {expression(4);return;}
    if (accept("-")) {expression(4);program.push_back({Neg});return;}
    if (at>=input.size()) error(mode==Mode::Raster?"请提供数字或波段 A、B。":"请提供数字或字段。");
    if(mode==Mode::Attributes && (input.at(at)=='['||input.at(at)=='$')) {
        QString token;
        if(input.at(at)=='[') {
            ++at;
            QString name;
            bool closed=false;
            while(at<input.size()) {
                auto ch=input.at(at++);
                if(ch==']') {
                    if(at==input.size()||input.at(at)!=']'){closed=true;break;}
                    ++at;
                }
                name+=ch;
            }
            if(!closed||name.isEmpty())error("请用 [字段名] 指定字段。");
            token="["+name;
        } else {
            int begin=at++;
            while(at<input.size()&&input.at(at).isLetter())++at;
            token=input.mid(begin,at-begin);
            if(token!="$length"&&token!="$area"&&token!="$x"&&token!="$y")
                error("几何变量支持 $length、$area、$x 和 $y。");
        }
        if(!names.contains(token))names<<token;
        program.push_back({Variable,double(names.indexOf(token))});return;
    }
    if (input.at(at).isDigit() || input.at(at)=='.') {
        static const QRegularExpression pattern(R"((?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?)");
        auto match=pattern.match(input,at,QRegularExpression::NormalMatch,QRegularExpression::AnchorAtOffsetMatchOption);
        bool ok=false;
        double v=match.captured().toDouble(&ok);
        if (!ok || !std::isfinite(v)) error("请检查数值格式。");
        at+=int(match.capturedLength());program.push_back({Constant,v});return;
    }
    int start=at;
    while (at<input.size() && input.at(at).isLetter()) ++at;
    const QString name=input.mid(start,at-start);
    if (mode==Mode::Raster && name=="a") {program.push_back({A});return;}
    if (mode==Mode::Raster && name=="b") {program.push_back({B});usesB=true;return;}
    const struct Fn{const char* name;int n;Op op;} functions[]={
        {"abs",1,Abs},{"sqrt",1,Sqrt},{"log",1,Log},{"exp",1,Exp},{"min",2,Min},{"max",2,Max},{"if",3,If},
        {"round",1,Round},{"floor",1,Floor},{"ceil",1,Ceil},{"coalesce",2,Coalesce},{"isnull",1,IsNull}
    };
    for(const auto& f:functions) if (name==f.name && (mode==Mode::Attributes || (f.op!=Coalesce&&f.op!=IsNull))) {
        require("(");
        for(int i=0;i<f.n;++i) { if (i) require(",");expression(); }
        require(")");program.push_back({f.op});return;
    }
    error(mode==Mode::Attributes?"无法识别函数或字段，请用 [字段名] 插入字段。":"请检查表达式，仅支持 A、B、数字、算术、比较和内置函数。");
}
void Formula::expression(int minPrec) {
    atom();
    const struct Binary{const char* text;int prec;Op op;} ops[]={
        {"<=",1,Le},{">=",1,Ge},{"==",1,Eq},{"!=",1,Ne},{"<",1,Less},{">",1,Greater},
        {"+",2,Add},{"-",2,Sub},{"*",3,Mul},{"/",3,Div},{"^",4,Pow}
    };
    while(true) {
        bool found=false;
        for(const auto& op:ops) {
            if (op.prec<minPrec || !accept(op.text)) continue;
            expression(op.prec+(op.op==Pow?0:1));
            program.push_back({op.op});
            found=true;
            break;
        }
        if(!found) return;
    }
}

double Formula::evaluate(double a,double b) const noexcept {
    const double inputs[]{a,b};
    return evaluate(inputs);
}
double Formula::evaluate(std::span<const double> values) const noexcept {
    const double nan=std::numeric_limits<double>::quiet_NaN();
    if((mode==Mode::Raster&&values.size()!=2)||(mode==Mode::Attributes&&values.size()!=size_t(names.size())))return nan;
    double s[64];int n=0;
    for(auto p:program) {
        if (p.code==A) {s[n++]=values[0];continue;}
        if (p.code==B) {s[n++]=values[1];continue;}
        if(p.code==Variable){s[n++]=values[static_cast<size_t>(p.number)];continue;}
        if (p.code==Constant) {s[n++]=p.number;continue;}
        if (p.code==If) {
            n-=2;
            s[n-1]=std::isfinite(s[n-1])?(s[n-1]!=0?s[n]:s[n+1]):nan;
            continue;
        }
        double& top=s[n-1];
        switch(p.code) {
        case Neg:top=-top;continue;
        case Abs:top=std::abs(top);continue;
        case Sqrt:top=top>=0?std::sqrt(top):nan;continue;
        case Log:top=top>0?std::log(top):nan;continue;
        case Exp:top=std::exp(top);continue;
        case Round:top=std::round(top);continue;
        case Floor:top=std::floor(top);continue;
        case Ceil:top=std::ceil(top);continue;
        case IsNull:top=!std::isfinite(top);continue;
        default:break;
        }
        const double y=s[--n];
        double& x=s[n-1];
        if(p.code==Coalesce){if(!std::isfinite(x))x=y;continue;}
        if (!std::isfinite(x) || !std::isfinite(y)) {x=nan;continue;}
        switch(p.code) {
        case Add:x+=y;break;
        case Sub:x-=y;break;
        case Mul:x*=y;break;
        case Div:x=y==0?nan:x/y;break;
        case Pow:x=std::pow(x,y);break;
        case Less:x=x<y;break;
        case Greater:x=x>y;break;
        case Le:x=x<=y;break;
        case Ge:x=x>=y;break;
        case Eq:x=x==y;break;
        case Ne:x=x!=y;break;
        case Min:x=std::min(x,y);break;
        case Max:x=std::max(x,y);break;
        default: return nan;
        }
    }
    return std::isfinite(s[0])?s[0]:nan;
}
}
