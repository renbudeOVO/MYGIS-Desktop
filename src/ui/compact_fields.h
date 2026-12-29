#pragma once
#include <QDoubleSpinBox>
#include <QSpinBox>

namespace mygis {
// On fallback fonts even a short numeric input may reserve space for every
// digit in its maximum. Let the editor scroll unusually long numbers while
// still reserving a proper cell in form and grid layouts.
template<class SpinBox>
class CompactField final:public SpinBox{
public:
    CompactField(){this->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);}
    QSize minimumSizeHint()const override{
        auto size=SpinBox::minimumSizeHint();
        size.setWidth(qMin(size.width(),qMax(72,this->minimumWidth())));
        return size;
    }
};
using CompactDouble=CompactField<QDoubleSpinBox>;
using CompactInt=CompactField<QSpinBox>;
}
