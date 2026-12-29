#include "map/label_edit.h"
#include "core/geo.h"
#include <QDataStream>
#include <QIODevice>
#include <algorithm>
#include <QCryptographicHash>

namespace mygis {
QString labelRevision(const Layer& layer,int row){
    if(row<0||row>=layer.data.features.size())return {};
    const auto& f=layer.data.features.at(row);
    const auto field=layer.symbol.labelField;
    if(!present(f.geom)||field<0||field>=f.values.size())return {};
    // Some providers recycle FIDs. Bind the saved override to the label
    // value, field, location and source identity as well as to its row.
    const auto bounds=boundsOf(f.geom);
    QByteArray data;QDataStream out(&data,QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out<<f.fid<<qint32(field)<<layer.data.fields.value(field).name<<f.values.at(field).toString()
       <<bounds.MinX<<bounds.MaxX<<bounds.MinY<<bounds.MaxY<<qint32(f.geom->getGeometryType());
    return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex());
}
QJsonObject labelEditsJson(const LabelEdits& changes){
    QJsonObject result;
    for(auto it=changes.cbegin();it!=changes.cend();++it){
        const auto& a=it.value();
        result.insert(it.key(),QJsonObject{{"for",a.revision},{"text",a.text},{"leader",a.leader},
            {"x",a.offset.x()},{"y",a.offset.y()},{"placed",a.placed},{"hidden",a.hidden},
            {"size",a.size},{"angle",a.angle},{"ink",a.ink.isValid()?a.ink.name(QColor::HexArgb):QString{}}});
    }
    return result;
}
LabelEdits loadLabelEdits(const QJsonObject& input){
    LabelEdits result;
    for(auto it=input.constBegin();it!=input.constEnd()&&result.size()<60000;++it){
        if(it.key().size()>80||!it.value().isObject())continue;
        const auto o=it.value().toObject();LabelEdit a;
        a.revision=o["for"].toString();if(a.revision.size()!=64)continue;
        a.text=o["text"].toString().simplified().left(200);
        a.placed=o["placed"].toBool();a.hidden=o["hidden"].toBool();
        a.leader=o["leader"].toBool(true);a.ink=QColor(o["ink"].toString());
        a.offset={std::clamp(o["x"].toDouble(),-1500.,1500.),std::clamp(o["y"].toDouble(),-1500.,1500.)};
        a.size=std::clamp(o["size"].toDouble(),0.,94.);
        a.angle=std::clamp(o["angle"].toDouble(),-180.,180.);
        result.insert(it.key(),a);
    }
    return result;
}
} // namespace mygis
